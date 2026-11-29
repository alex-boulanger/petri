#include "midi.hpp"
#include "worker.hpp"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

namespace {
constexpr int W = 512;
constexpr int H = 384;

// Tiny built-in 5x7 glyphs. No font asset or rendering dependency.
const char* glyph(char c) {
    switch (c) {
    case 'A': return "01110100011000111111100011000110001";
    case 'B': return "11110100011000111110100011000111110";
    case 'C': return "01111100001000010000100001000001111";
    case 'D': return "11110100011000110001100011000111110";
    case 'E': return "11111100001000011110100001000011111";
    case 'F': return "11111100001000011110100001000010000";
    case 'G': return "01111100001000010111100011000101111";
    case 'H': return "10001100011000111111100011000110001";
    case 'I': return "11111001000010000100001000010011111";
    case 'J': return "00111000100001000010100101001001100";
    case 'K': return "10001100101010011000101001001010001";
    case 'L': return "10000100001000010000100001000011111";
    case 'M': return "10001110111010110101100011000110001";
    case 'N': return "10001110011010110011100011000110001";
    case 'O': return "01110100011000110001100011000101110";
    case 'P': return "11110100011000111110100001000010000";
    case 'Q': return "01110100011000110001101011001001101";
    case 'R': return "11110100011000111110101001001010001";
    case 'S': return "01111100001000001110000010000111110";
    case 'T': return "11111001000010000100001000010000100";
    case 'U': return "10001100011000110001100011000101110";
    case 'V': return "10001100011000110001100010101000100";
    case 'W': return "10001100011000110101101011101110001";
    case 'X': return "10001100010101000100010101000110001";
    case 'Y': return "10001100010101000100001000010000100";
    case 'Z': return "11111000010001000100010001000011111";
    case '0': return "01110100011001110101110011000101110";
    case '1': return "00100011000010000100001000010001110";
    case '2': return "01110100010000100010001000100011111";
    case '3': return "11110000010000101110000010000111110";
    case '4': return "00010001100101010010111110001000010";
    case '5': return "11111100001000011110000010000111110";
    case '6': return "01111100001000011110100011000101110";
    case '7': return "11111000010001000100010000100001000";
    case '8': return "01110100011000101110100011000101110";
    case '9': return "01110100011000101111000010000111110";
    case ':': return "00000001000010000000001000010000000";
    case '/': return "00001000010001000100010001000000000";
    case '-': return "00000000000000011111000000000000000";
    case '.': return "00000000000000000000000000010000100";
    case '=': return "00000000001111100000111110000000000";
    case '%': return "11001110100010001000101100011000000";
    case '#': return "01010111110101001010111110101000000";
    case '>': return "10000010000010000010001000100010000";
    case '+': return "00000001000010011111001000010000000";
    default: return "00000000000000000000000000000000000";
    }
}

void print(SDL_Renderer* renderer, int x, int y, const std::string& s, int scale = 2) {
    for (char c : s) {
        const char* pixels = glyph(c);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if (pixels[row * 5 + col] == '1') {
                    SDL_Rect p{x + col * scale, y + row * scale, scale, scale};
                    SDL_RenderFillRect(renderer, &p);
                }
            }
        }
        x += 6 * scale;
    }
}

void color(SDL_Renderer* r, int red, int green, int blue) {
    SDL_SetRenderDrawColor(r, red, green, blue, 255);
}

void outline(SDL_Renderer* r, int x, int y, int w, int h) {
    SDL_Rect rect{x, y, w, h};
    SDL_RenderDrawRect(r, &rect);
}

void fill(SDL_Renderer* r, int x, int y, int w, int h) {
    SDL_Rect rect{x, y, w, h};
    SDL_RenderFillRect(r, &rect);
}

const char* note_name(int pitch) {
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return names[(pitch % 12 + 12) % 12];
}

std::string param_value(const seq::State& s, int selected) {
    const auto& p = s.params;
    switch (selected) {
    case 0: return std::to_string(p.tempo);
    case 1: return s.pending_length ? std::to_string(p.length) + ">" + std::to_string(s.pending_length) : std::to_string(p.length);
    case 2: return std::to_string(p.density) + "%";
    case 3: return std::to_string(p.mutation) + "%";
    case 4: return std::to_string(p.gate) + "%";
    case 5: return note_name(p.root);
    case 6: return std::array<const char*, 4>{"MIN", "MAJ", "DOR", "PENT"}[p.scale];
    case 7: return std::to_string(p.octave);
    default: return std::to_string(p.channel);
    }
}

void draw(SDL_Renderer* r, const Snapshot& snap, int selected, const char* screenshot) {
    const auto& s = snap.sequence;
    color(r, 0x11, 0x13, 0x10);
    SDL_RenderClear(r);
    color(r, 0xd4, 0xed, 0xac);
    print(r, 16, 12, "GEN-BRICK_ MUTATION", 2);
    print(r, 16, 38, s.playing ? "PLAY" : "STOP", 2);
    print(r, 85, 38, std::to_string(s.params.tempo) + " BPM", 2);
    const char* connection = snap.output_kind == 2 ? "MAC MIDI" : snap.output_kind == 1 ? "USB MIDI" :
                             snap.output_kind == 3 ? "MOCK MIDI" : "NO MIDI";
    color(r, snap.output_kind ? 0xd4 : 0xff, snap.output_kind ? 0xed : 0xb4, snap.output_kind ? 0xac : 0x54);
    print(r, 286, 16, connection, 2);
    color(r, 0x75, 0x83, 0x69);
    print(r, 286, 41, "CYCLE " + std::to_string(s.cycle), 1);
    print(r, 390, 41, s.locked ? "LOCK ON" : "LOCK OFF", 1);
    if (snap.output_kind == 1) print(r, 286, 54, snap.output_name.substr(0, 30), 1);

    const int rows = seq::scale_size(s.params.scale);
    for (int row = 0; row < rows; ++row) {
        const int degree = rows - 1 - row;
        const int y = 70 + row * 16;
        color(r, 0x75, 0x83, 0x69);
        print(r, 24, y + 2, note_name(s.params.root + seq::scale_interval(s.params.scale, degree)), 1);
        for (int step = 0; step < 16; ++step) {
            const int x = 80 + step * 24;
            color(r, step < s.params.length ? 0x28 : 0x1c, step < s.params.length ? 0x2d : 0x20,
                  step < s.params.length ? 0x24 : 0x19);
            fill(r, x, y, 20, 13);
            if (step >= s.params.length) continue;
            const bool note = s.pattern[step] >= 0 && s.pattern[step] % rows == degree;
            const bool rest = s.pattern[step] < 0 && degree == 0;
            if (note || rest) {
                color(r, s.changed[step] ? 0xff : 0xd4, s.changed[step] ? 0xb4 : 0xed,
                      s.changed[step] ? 0x54 : 0xac);
                fill(r, x + (rest ? 9 : 6), y + (rest ? 6 : 3), rest ? 2 : 8, rest ? 2 : 7);
            }
        }
    }
    if (s.playhead >= 0 && s.playhead < 16) {
        color(r, 0xff, 0xb4, 0x54);
        outline(r, 78 + s.playhead * 24, 68, 24, rows * 16 + 2);
    }
    color(r, 0x75, 0x83, 0x69);
    for (int step = 0; step < 16; ++step) {
        char number[4];
        std::snprintf(number, sizeof(number), "%02d", step + 1);
        print(r, 83 + step * 24, 187, number, 1);
    }

    static const char* labels[] = {"TEMPO", "LENGTH", "DENSITY", "MUTATE", "GATE", "ROOT",
                                   "SCALE", "OCTAVE", "MIDI CH"};
    for (int i = 0; i < 9; ++i) {
        const int x = 17 + (i % 3) * 160;
        const int y = 212 + (i / 3) * 37;
        color(r, 0x28, 0x2d, 0x24);
        fill(r, x, y, 151, 33);
        color(r, i == selected ? 0xff : 0x75, i == selected ? 0xb4 : 0x83,
              i == selected ? 0x54 : 0x69);
        if (i == selected) outline(r, x, y, 151, 33);
        print(r, x + 6, y + 4, labels[i], 1);
        color(r, 0xd4, 0xed, 0xac);
        print(r, x + 6, y + 16, param_value(s, i), 2);
    }
    color(r, 0x75, 0x83, 0x69);
    print(r, 18, 329, s.pending_gen ? "GEN QUEUED" : "X:GEN", 1);
    print(r, 132, 329, "Y:LOCK  B:PANIC  START:PLAY", 1);
    print(r, 18, 350, "D-PAD:SELECT  L/R:EDIT  MENU:EXIT", 1);
    if (screenshot) {
        int width = 0, height = 0;
        SDL_GetRendererOutputSize(r, &width, &height);
        SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
        if (surface) {
            if (SDL_RenderReadPixels(r, nullptr, surface->format->format, surface->pixels, surface->pitch) == 0)
                SDL_SaveBMP(surface, screenshot);
            SDL_FreeSurface(surface);
        }
    }
    SDL_RenderPresent(r);
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--midi-list") == 0) return midi_list();
    if (argc == 2 && std::strcmp(argv[1], "--midi-test") == 0) return midi_test();
    if (argc != 1) { std::fprintf(stderr, "usage: gen-brick [--midi-list|--midi-test]\n"); return 2; }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) < 0) {
        std::fprintf(stderr, "SDL init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("GEN-BRICK", SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED, W * 2, H * 2,
#ifdef GEN_BRICK_TARGET
        SDL_WINDOW_FULLSCREEN_DESKTOP
#else
        SDL_WINDOW_SHOWN
#endif
    );
    if (!window) { std::fprintf(stderr, "SDL window: %s\n", SDL_GetError()); SDL_Quit(); return 1; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) { std::fprintf(stderr, "SDL renderer: %s\n", SDL_GetError()); SDL_DestroyWindow(window); SDL_Quit(); return 1; }
    SDL_RenderSetLogicalSize(renderer, W, H);
    SDL_Joystick* joystick = SDL_NumJoysticks() > 0 ? SDL_JoystickOpen(0) : nullptr;
    int window_w = 0, window_h = 0, output_w = 0, output_h = 0;
    SDL_GetWindowSize(window, &window_w, &window_h);
    SDL_GetRendererOutputSize(renderer, &output_w, &output_h);
    std::printf("SDL video=%s window=%dx%d output=%dx%d joysticks=%d\n",
        SDL_GetCurrentVideoDriver(), window_w, window_h, output_w, output_h, SDL_NumJoysticks());
    if (SDL_NumJoysticks() > 0 && !joystick) std::fprintf(stderr, "SDL joystick: %s\n", SDL_GetError());
    std::fflush(stdout);
    const auto seed = static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()) ^ std::random_device{}();
    Worker worker(seed);
    const char* screenshot = std::getenv("GEN_BRICK_SCREENSHOT");
    if (screenshot) SDL_Delay(120);
    int selected = 0;
    struct Repeat { bool held = false; uint64_t next = 0; } repeat[2];
    auto edit = [&](int side) {
        worker.send({Action::Edit, static_cast<seq::Param>(selected), side ? 1 : -1});
        repeat[side].held = true;
        repeat[side].next = SDL_GetTicks64() + 350;
    };
    auto move = [&](int dx, int dy) {
        const int row = std::clamp(selected / 3 + dy, 0, 2);
        const int col = std::clamp(selected % 3 + dx, 0, 2);
        selected = row * 3 + col;
    };
    bool running = true;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = false;
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                switch (e.key.keysym.sym) {
                case SDLK_ESCAPE: case SDLK_MENU: running = false; break;
                case SDLK_RETURN: case SDLK_SPACE: worker.send({Action::Play}); break;
                case SDLK_x: worker.send({Action::Generate}); break;
                case SDLK_y: worker.send({Action::Lock}); break;
                case SDLK_b: worker.send({Action::Panic}); break;
                case SDLK_UP: move(0, -1); break;
                case SDLK_DOWN: move(0, 1); break;
                case SDLK_LEFT: move(-1, 0); break;
                case SDLK_RIGHT: move(1, 0); break;
                case SDLK_LEFTBRACKET: case SDLK_MINUS: edit(0); break;
                case SDLK_RIGHTBRACKET: case SDLK_EQUALS: edit(1); break;
                default: break;
                }
            }
            if (e.type == SDL_KEYUP) {
                if (e.key.keysym.sym == SDLK_LEFTBRACKET || e.key.keysym.sym == SDLK_MINUS) repeat[0].held = false;
                if (e.key.keysym.sym == SDLK_RIGHTBRACKET || e.key.keysym.sym == SDLK_EQUALS) repeat[1].held = false;
            }
            if (e.type == SDL_JOYBUTTONDOWN) {
                switch (e.jbutton.button) {
                case 8: running = false; break; // MENU
                case 7: worker.send({Action::Play}); break;
                case 3: worker.send({Action::Generate}); break;
                case 2: worker.send({Action::Lock}); break;
                case 0: worker.send({Action::Panic}); break;
                case 4: edit(0); break;
                case 5: edit(1); break;
                default: break;
                }
            }
            if (e.type == SDL_JOYBUTTONUP) {
                if (e.jbutton.button == 4) repeat[0].held = false;
                if (e.jbutton.button == 5) repeat[1].held = false;
            }
            if (e.type == SDL_JOYHATMOTION) {
                if (e.jhat.value & SDL_HAT_UP) move(0, -1);
                else if (e.jhat.value & SDL_HAT_DOWN) move(0, 1);
                else if (e.jhat.value & SDL_HAT_LEFT) move(-1, 0);
                else if (e.jhat.value & SDL_HAT_RIGHT) move(1, 0);
            }
            if (e.type == SDL_JOYDEVICEADDED && !joystick) joystick = SDL_JoystickOpen(e.jdevice.which);
            if (e.type == SDL_JOYDEVICEREMOVED && joystick &&
                SDL_JoystickInstanceID(joystick) == e.jdevice.which) {
                SDL_JoystickClose(joystick);
                joystick = nullptr;
            }
        }
        const uint64_t now = SDL_GetTicks64();
        for (int side = 0; side < 2; ++side) {
            if (repeat[side].held && now >= repeat[side].next) {
                worker.send({Action::Edit, static_cast<seq::Param>(selected), side ? 1 : -1});
                repeat[side].next = now + 100;
            }
        }
        draw(renderer, worker.snapshot(), selected, screenshot);
        if (screenshot) running = false;
        SDL_Delay(16);
    }
    worker.stop();
    if (joystick) SDL_JoystickClose(joystick);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
