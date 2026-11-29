#include "mirror.hpp"

#include <arpa/inet.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace spore {
namespace {

int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void put16(std::vector<uint8_t>& b, unsigned v) {
    b.push_back(static_cast<uint8_t>(v));
    b.push_back(static_cast<uint8_t>(v >> 8));
}

bool send_all(int fd, const uint8_t* p, size_t n) {
    while (n) {
#ifdef MSG_NOSIGNAL
        const ssize_t k = send(fd, p, n, MSG_NOSIGNAL);
#else
        const ssize_t k = send(fd, p, n, 0);
#endif
        if (k <= 0) return false;
        p += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}

} // namespace

void Mirror::start(uint16_t port) {
    port_ = port;
    stop_ = false;
    thread_ = std::thread([this] { run(); });
}

void Mirror::stop() {
    if (!thread_.joinable()) return;
    stop_ = true;
    cv_.notify_all();
    thread_.join();
}

void Mirror::capture(SDL_Renderer* r) {
    if (!connected_) return;
    const int64_t now = now_ns();
    if (now - last_ns_ < 40'000'000) return; // at most 25 fps
    {
        std::lock_guard<std::mutex> lock(m_);
        if (busy_) return; // viewer is still receiving the previous frame: skip this one
    }
    last_ns_ = now;
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(r, &w, &h);
    if (w <= 0 || h <= 0 || w > 0xFFFE || h > 0xFFFE) return;
    pixels_.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
    if (SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels_.data(), w * 4) != 0) return;
    encode(pixels_.data(), w, h, w);
}

void Mirror::encode(const uint32_t* px, int w, int h, int pitch_px) {
    std::lock_guard<std::mutex> lock(m_);
    const bool full = fresh_.exchange(false) || w != prev_w_ || h != prev_h_;
    if (full) {
        prev_.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
        prev_w_ = w;
        prev_h_ = h;
    }
    out_.clear();
    out_.insert(out_.end(), {'S', 'P', 'R', '1'});
    put16(out_, static_cast<unsigned>(w));
    put16(out_, static_cast<unsigned>(h));
    for (int y = 0; y < h; ++y) {
        const uint32_t* row = px + static_cast<size_t>(y) * static_cast<size_t>(pitch_px);
        uint32_t* old = prev_.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
        if (!full && std::memcmp(row, old, static_cast<size_t>(w) * 4) == 0) continue;
        std::memcpy(old, row, static_cast<size_t>(w) * 4);
        put16(out_, static_cast<unsigned>(y));
        const size_t runs_at = out_.size();
        put16(out_, 0);
        unsigned runs = 0;
        for (int x = 0; x < w;) {
            const uint32_t c = row[x];
            int n = 1;
            while (x + n < w && row[x + n] == c && n < 0xFFFF) ++n;
            put16(out_, static_cast<unsigned>(n));
            out_.push_back(static_cast<uint8_t>(c >> 16));
            out_.push_back(static_cast<uint8_t>(c >> 8));
            out_.push_back(static_cast<uint8_t>(c));
            ++runs;
            x += n;
        }
        out_[runs_at] = static_cast<uint8_t>(runs);
        out_[runs_at + 1] = static_cast<uint8_t>(runs >> 8);
    }
    put16(out_, 0xFFFF);
    busy_ = true;
    cv_.notify_all();
}

void Mirror::run() {
    const int server = socket(AF_INET, SOCK_STREAM, 0);
    if (server < 0) {
        std::perror("mirror socket");
        return;
    }
    const int one = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(server, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 || listen(server, 1) < 0) {
        std::perror("mirror listen");
        close(server);
        return;
    }
    std::printf("screen mirror listening on 127.0.0.1:%u\n", port_);
    std::fflush(stdout);
    while (!stop_) {
        pollfd p{server, POLLIN, 0};
        if (poll(&p, 1, 200) <= 0) continue;
        const int client = accept(server, nullptr, nullptr);
        if (client < 0) continue;
#ifdef SO_NOSIGPIPE
        setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
        std::printf("screen mirror: viewer connected\n");
        std::fflush(stdout);
        fresh_ = true;
        connected_ = true;
        while (!stop_) {
            std::unique_lock<std::mutex> lock(m_);
            cv_.wait_for(lock, std::chrono::milliseconds(200), [this] { return busy_ || stop_.load(); });
            if (!busy_) {
                // Idle: notice a viewer that went away.
                pollfd q{client, POLLIN, 0};
                char c;
                if (poll(&q, 1, 0) > 0 && recv(client, &c, 1, MSG_PEEK) <= 0) break;
                continue;
            }
            // While busy_ is set, capture() never touches out_, so send it unlocked.
            lock.unlock();
            const bool ok = send_all(client, out_.data(), out_.size());
            lock.lock();
            busy_ = false;
            if (!ok) break;
        }
        connected_ = false;
        {
            std::lock_guard<std::mutex> lock(m_);
            busy_ = false;
        }
        close(client);
        std::printf("screen mirror: viewer disconnected\n");
        std::fflush(stdout);
    }
    close(server);
}

} // namespace spore
