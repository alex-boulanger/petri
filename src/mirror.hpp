#pragma once

// Live screen mirror (`make mirror`). Spore listens on 127.0.0.1:19877 (reached
// from the Mac through `adb forward`). While a viewer is connected, the UI
// thread reads back a frame at most every 40 ms, encodes the rows that changed
// as RGB runs, and hands it to a sender thread. The timing thread is never
// involved, and nothing is captured while no viewer is connected.
//
// Wire format, little-endian, per frame:
//   "SPR1", u16 width, u16 height,
//   then changed rows: u16 row, u16 runs, runs x (u16 length, u8 r, u8 g, u8 b),
//   then u16 0xFFFF.
// The first frame after a connection sends every row.

#include <SDL.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace spore {

constexpr uint16_t kMirrorPort = 19877;

class Mirror {
public:
    Mirror() = default;
    ~Mirror() { stop(); }
    void start(uint16_t port = kMirrorPort);
    void stop();
    // Call after drawing, before SDL_RenderPresent.
    void capture(SDL_Renderer* r);

private:
    void run();
    void encode(const uint32_t* px, int w, int h, int pitch_px);

    uint16_t port_ = kMirrorPort;
    std::thread thread_;
    std::atomic<bool> stop_{false}, connected_{false}, fresh_{false};
    std::mutex m_;
    std::condition_variable cv_;
    bool busy_ = false;          // sender owns out_
    std::vector<uint8_t> out_;   // encoded frame being sent
    std::vector<uint32_t> prev_; // last frame sent, for row diffs
    std::vector<uint32_t> pixels_;
    int prev_w_ = 0, prev_h_ = 0;
    int64_t last_ns_ = 0;
};

} // namespace spore
