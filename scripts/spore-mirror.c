// Mac viewer for Spore's live screen mirror (`make mirror`). Connects to
// 127.0.0.1:19877 (forwarded to the Brick by adb), decodes the row-diff RGB
// run frames described in src/mirror.hpp and shows them in a window.
// Reconnects automatically; Esc or closing the window quits.

#include <SDL.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int connect_mirror(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr*)&a, sizeof(a)) < 0) {
        close(fd);
        return -1;
    }
    // A forwarded adb port accepts and then closes at once if Spore isn't
    // listening; the read loop notices that and we retry.
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    return fd;
}

static unsigned rd16(const uint8_t* p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }

// Parses one frame at buf[0..n). Returns bytes consumed, 0 if incomplete, -1 if corrupt.
static long parse_frame(const uint8_t* buf, size_t n, uint32_t** px, int* w, int* h) {
    if (n < 8) return 0;
    if (memcmp(buf, "SPR1", 4) != 0) return -1;
    const int fw = (int)rd16(buf + 4), fh = (int)rd16(buf + 6);
    if (fw <= 0 || fh <= 0) return -1;
    size_t p = 8;
    // First pass: check the frame is complete before touching pixels.
    for (;;) {
        if (p + 2 > n) return 0;
        const unsigned row = rd16(buf + p);
        p += 2;
        if (row == 0xFFFF) break;
        if ((int)row >= fh || p + 2 > n) return row >= (unsigned)fh ? -1 : 0;
        const unsigned runs = rd16(buf + p);
        p += 2;
        if (p + (size_t)runs * 5 > n) return 0;
        p += (size_t)runs * 5;
    }
    const size_t end = p;
    if (fw != *w || fh != *h) {
        free(*px);
        *px = calloc((size_t)fw * (size_t)fh, 4);
        if (!*px) return -1;
        *w = fw;
        *h = fh;
    }
    p = 8;
    for (;;) {
        const unsigned row = rd16(buf + p);
        p += 2;
        if (row == 0xFFFF) break;
        const unsigned runs = rd16(buf + p);
        p += 2;
        uint32_t* dst = *px + (size_t)row * (size_t)fw;
        int x = 0;
        for (unsigned k = 0; k < runs; ++k, p += 5) {
            int len = (int)rd16(buf + p);
            const uint32_t c = 0xFF000000u | ((uint32_t)buf[p + 2] << 16) | ((uint32_t)buf[p + 3] << 8) | buf[p + 4];
            if (len > fw - x) len = fw - x;
            for (int i = 0; i < len; ++i) dst[x + i] = c;
            x += len;
        }
    }
    return (long)end;
}

int main(int argc, char** argv) {
    const int port = argc > 1 ? atoi(argv[1]) : 19877;
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        fprintf(stderr, "SDL init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Window* win = SDL_CreateWindow("Spore mirror: waiting for Spore", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       1024, 768, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer* ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (!ren) {
        fprintf(stderr, "SDL window: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Texture* tex = NULL;
    uint32_t* px = NULL;
    int w = 0, h = 0, tw = 0, th = 0;
    size_t cap = 1 << 22, len = 0;
    uint8_t* buf = malloc(cap);
    int fd = -1, frames = 0;
    Uint32 next_try = 0, fps_at = SDL_GetTicks();
    int running = 1, dirty = 0;
    printf("Spore mirror: connecting to 127.0.0.1:%d (Ctrl-C or Esc to quit)\n", port);
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e))
            if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) running = 0;
        if (fd < 0 && SDL_GetTicks() >= next_try) {
            fd = connect_mirror(port);
            next_try = SDL_GetTicks() + 1000;
            len = 0;
        }
        if (fd >= 0) {
            struct pollfd p = {fd, POLLIN, 0};
            while (poll(&p, 1, 0) > 0) {
                if (len == cap) {
                    cap *= 2;
                    buf = realloc(buf, cap);
                }
                const ssize_t k = recv(fd, buf + len, cap - len, 0);
                if (k == 0 || (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                    close(fd);
                    fd = -1;
                    SDL_SetWindowTitle(win, "Spore mirror: waiting for Spore");
                    break;
                }
                if (k < 0) break;
                len += (size_t)k;
            }
            for (;;) {
                const long used = parse_frame(buf, len, &px, &w, &h);
                if (used < 0) { // corrupt stream: reconnect for a fresh full frame
                    if (fd >= 0) close(fd);
                    fd = -1;
                    len = 0;
                    break;
                }
                if (used == 0) break;
                memmove(buf, buf + used, len - (size_t)used);
                len -= (size_t)used;
                dirty = 1;
                ++frames;
            }
        }
        if (dirty && px) {
            if (!tex || tw != w || th != h) {
                if (tex) SDL_DestroyTexture(tex);
                tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
                tw = w;
                th = h;
                SDL_RenderSetLogicalSize(ren, w, h);
            }
            SDL_UpdateTexture(tex, NULL, px, w * 4);
            dirty = 0;
        }
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if (tex) SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
        if (SDL_GetTicks() - fps_at >= 1000) {
            if (fd >= 0) {
                char title[96];
                snprintf(title, sizeof(title), "Spore mirror: %dx%d, %d fps", w, h, frames);
                SDL_SetWindowTitle(win, title);
            }
            frames = 0;
            fps_at = SDL_GetTicks();
        }
        if (fd < 0) SDL_Delay(30);
    }
    if (fd >= 0) close(fd);
    free(buf);
    free(px);
    SDL_Quit();
    return 0;
}
