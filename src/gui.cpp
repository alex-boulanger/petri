// On-device gamepad screen (ADR 0001 rev 2). Native 1024x768: the 16x12 grid
// fills the panel with 64 px cells; everything else is a popup beside the
// cursor, a dialog, a toast or the info strip. A pulse fills its cell with its
// value, fading softly, and leaves a dithered trail. The engine runs on its own timing thread;
// rendering only reads a copy of the state.

#include "gui.hpp"

#include "font.hpp"
#include "mirror.hpp"
#include "player.hpp"
#include "version.hpp"
#include "world_io.hpp"

#include <SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace spore {
namespace {

constexpr int kW = 1024, kH = 768, kCell = 64, kBeat = 4;
constexpr int kBody = 4, kTitle = 6; // font scales (ADR §5)
constexpr int kRow = 64;
constexpr int64_t kMs = 1'000'000;

volatile std::sig_atomic_t g_quit = 0;
void on_signal(int) { g_quit = 1; }

int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// ---- Palettes: 9 slots used as (background, foreground) pairs (ADR §7) ----
struct Rgb {
    uint8_t r, g, b;
};
struct Palette {
    const char* name;
    Rgb background, f_high, f_med, f_low, f_inv, b_high, b_med, b_low, b_inv;
};
constexpr Rgb hex(uint32_t v) { return {static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)}; }
const Palette kPalettes[] = {
    // light: vermilion pulses, cobalt accent
    {"PAPER", hex(0xF2EDE1), hex(0x141414), hex(0xC02F17), hex(0xB3A992), hex(0xF2EDE1),
     hex(0x141414), hex(0xDCD5C6), hex(0xFBF8F1), hex(0x1C4FD6)},
    // light, daylight contrast: emerald pulses, magenta accent
    {"SUN", hex(0xFFFFFF), hex(0x000000), hex(0x007F5A), hex(0xA9A9A9), hex(0xFFFFFF),
     hex(0x000000), hex(0xE2E2E2), hex(0xF4F4F4), hex(0xD10F78)},
    // dark: mint pulses, orange accent
    {"NIGHT", hex(0x0F1115), hex(0xF2F2EC), hex(0x3FE0B5), hex(0x40464F), hex(0x0F1115),
     hex(0xF2F2EC), hex(0x2A2E36), hex(0x1A1D23), hex(0xFF8B3D)},
    // dark indigo: pink pulses, acid-lime accent
    {"VOLT", hex(0x15122A), hex(0xEEEAFF), hex(0xFF5CA8), hex(0x48416E), hex(0x15122A),
     hex(0xEEEAFF), hex(0x2E2950), hex(0x1F1B3A), hex(0xD4FF3B)},
};
constexpr int kPaletteCount = sizeof(kPalettes) / sizeof(kPalettes[0]);

// ---- Icons: pixel art on the same 4 px grid as the font and the dither ----
// Operators are 12x12 (48 px, centered in the 64 px cell), drawn with one
// 2-pixel stroke weight. Symbols stay upright; TURN, FORK and GATE are drawn
// facing N or E and rotated, FORK and GATE also mirrored for an L branch.
constexpr int kIcon = 12;

// Aim-mode arrow, 8x8 at x4: the TURN arrow at a smaller size.
const char* kArrow = "...XX..." "..XXXX.." ".XXXXXX." "XXXXXXXX" "...XX..." "...XX..." "...XX..." "...XX...";

const char* kIconTurn = // facing N
    ".....XX....."
    "....XXXX...."
    "...XXXXXX..."
    "..XXXXXXXX.."
    ".XXXXXXXXXX."
    ".....XX....."
    ".....XX....."
    ".....XX....."
    ".....XX....."
    ".....XX....."
    ".....XX....."
    ".....XX.....";
const char* kIconFork = // data heading E, branch R (to the S)
    "............"
    "........X..."
    "........XX.."
    "........XXX."
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX"
    "...XX...XXX."
    "...XX...XX.."
    "...XX...X..."
    ".XXXXXX....."
    "..XXXX......"
    "...XX.......";
const char* kIconGate = // data heading E, branch R (to the S): a switch lever
    "............"
    "........X..."
    "........XX.."
    "........XXX."
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX"
    "....XX..XXX."
    ".....XX.XX.."
    "......XXX..."
    ".......XX..."
    "..XXXXXX...."
    "...XXXXX....";
const char* kIconSource =
    "....XXXX...."
    "..XXXXXXXX.."
    ".XXX....XXX."
    ".XX......XX."
    "XX...XX...XX"
    "XX..XXXX..XX"
    "XX..XXXX..XX"
    "XX...XX...XX"
    ".XX......XX."
    ".XXX....XXX."
    "..XXXXXXXX.."
    "....XXXX....";
const char* kIconAdd =
    "............"
    ".....XX....."
    ".....XX....."
    ".....XX....."
    ".....XX....."
    ".XXXXXXXXXX."
    ".XXXXXXXXXX."
    ".....XX....."
    ".....XX....."
    ".....XX....."
    ".....XX....."
    "............";
const char* kIconMult =
    "............"
    ".XX......XX."
    ".XXX....XXX."
    "..XXX..XXX.."
    "...XXXXXX..."
    "....XXXX...."
    "....XXXX...."
    "...XXXXXX..."
    "..XXX..XXX.."
    ".XXX....XXX."
    ".XX......XX."
    "............";
const char* kIconMod =
    ".XX......XX."
    "XXXX....XXX."
    "XXXX...XXX.."
    ".XX...XXX..."
    ".....XXX...."
    "....XXX....."
    "...XXX......"
    "..XXX...XX.."
    ".XXX...XXXX."
    "XXX....XXXX."
    "XX......XX.."
    "............";
const char* kIconCount =
    "..XX....XX.."
    "..XX....XX.."
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX"
    "..XX....XX.."
    "..XX....XX.."
    "..XX....XX.."
    "..XX....XX.."
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX"
    "..XX....XX.."
    "..XX....XX..";
const char* kIconEvery = // three hits held back, the fourth goes through
    "..........XX"
    "..........XX"
    "..........XX"
    "..........XX"
    "..........XX"
    "..........XX"
    "..........XX"
    "..........XX"
    "..........XX"
    "..........XX"
    ".XX.XX.XX.XX"
    ".XX.XX.XX.XX";
const char* kIconRandom =
    ".XXXXXXXXXX."
    "XXXXXXXXXXXX"
    "XX..XXXXXXXX"
    "XX..XXXXXXXX"
    "XXXXXXXXXXXX"
    "XXXXX..XXXXX"
    "XXXXX..XXXXX"
    "XXXXXXXXXXXX"
    "XXXXXXXX..XX"
    "XXXXXXXX..XX"
    "XXXXXXXXXXXX"
    ".XXXXXXXXXX.";
const char* kIconOutput = // eighth note
    "......XX...."
    "......XXX..."
    "......XXXX.."
    "......XX.XX."
    "......XX..XX"
    "......XX...X"
    "......XX...."
    "......XX...."
    "..XXXXXX...."
    ".XXXXXXX...."
    ".XXXXXXX...."
    "..XXXXX.....";
const char* kIconOutputKeep = // the note lands on a floor and stays
    "......XX...."
    "......XXX..."
    "......XXXX.."
    "......XX.XX."
    "......XX..XX"
    "......XX...."
    "..XXXXXX...."
    ".XXXXXXX...."
    ".XXXXXXX...."
    "..XXXXX....."
    "............"
    "XXXXXXXXXXXX";
const char* kIconChance =
    "...XXXXXX..."
    "..XXXXXXXX.."
    ".XXX....XXX."
    ".XX......XX."
    "........XXX."
    "......XXXX.."
    ".....XXXX..."
    ".....XX....."
    ".....XX....."
    "............"
    ".....XX....."
    ".....XX.....";
const char* kIconDelay = // hourglass
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX"
    ".XX......XX."
    "..XX....XX.."
    "...XX..XX..."
    "....XXXX...."
    "....XXXX...."
    "...XX..XX..."
    "..XX.XX.XX.."
    ".XXXXXXXXXX."
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX";

// Pixel (r, c) of an n x n bitmap drawn facing `from`, turned clockwise to
// face `dir`, optionally mirrored across its facing axis first.
bool icon_px(const char* bm, int n, int from, int dir, bool mirror, int r, int c) {
    int sr = r, sc = c;
    switch ((dir - from + 4) & 3) {
    case 1: sr = n - 1 - c; sc = r; break;
    case 2: sr = n - 1 - r; sc = n - 1 - c; break;
    case 3: sr = c; sc = n - 1 - r; break;
    default: break;
    }
    if (mirror) {
        if (from == N || from == S) sc = n - 1 - sc;
        else sr = n - 1 - sr;
    }
    return bm[sr * n + sc] == 'X';
}

const int kDx[4] = {0, 1, 0, -1}, kDy[4] = {-1, 0, 1, 0};

class Canvas {
public:
    explicit Canvas(SDL_Renderer* r) : r_(r) {}
    void color(Rgb c, uint8_t a = 255) { SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, a); }
    void fill(int x, int y, int w, int h) {
        SDL_Rect rc{x, y, w, h};
        SDL_RenderFillRect(r_, &rc);
    }
    void frame(int x, int y, int w, int h, int t) {
        fill(x, y, w, t);
        fill(x, y + h - t, w, t);
        fill(x, y, t, h);
        fill(x + w - t, y, t, h);
    }
    // Rectangle with 4 px corners cut, for popup tiles.
    void rounded(int x, int y, int w, int h) {
        fill(x + 4, y, w - 8, h);
        fill(x + 2, y + 2, w - 4, h - 4);
        fill(x, y + 4, w, h - 8);
    }
    static int width(const std::string& s, int scale) { return s.empty() ? 0 : static_cast<int>(s.size()) * 6 * scale - scale; }
    int text(int x, int y, const std::string& s, int scale) {
        for (char ch : s) {
            const char* px = glyph(ch);
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col)
                    if (px[row * 5 + col] == '1') fill(x + col * scale, y + row * scale, scale, scale);
            x += 6 * scale;
        }
        return x;
    }
    void text_center(int cx, int y, const std::string& s, int scale) { text(cx - width(s, scale) / 2, y, s, scale); }
    // n x n bitmap at `scale` px per pixel; see icon_px for from/dir/mirror.
    void bitmap(int x, int y, const char* bm, int n, int scale, int from = N, int dir = N, bool mirror = false) {
        for (int r = 0; r < n; ++r)
            for (int c = 0; c < n; ++c)
                if (icon_px(bm, n, from, dir, mirror, r, c)) fill(x + c * scale, y + r * scale, scale, scale);
    }
    // Operator icon centered in the 64 px box at (x, y). `variant` is the
    // L branch for FORK and GATE, KEEP for OUTPUT (see icon_variant).
    void operator_icon(int x, int y, Op op, int dir, int variant = 0) {
        x += (kCell - kIcon * 4) / 2;
        y += (kCell - kIcon * 4) / 2;
        const char* bm = nullptr;
        switch (op) {
        case Op::Turn: bitmap(x, y, kIconTurn, kIcon, 4, N, dir); return;
        case Op::Fork: bitmap(x, y, kIconFork, kIcon, 4, E, dir, variant != 0); return;
        case Op::Gate: bitmap(x, y, kIconGate, kIcon, 4, E, dir, variant != 0); return;
        case Op::Source: bm = kIconSource; break;
        case Op::Add: bm = kIconAdd; break;
        case Op::Mult: bm = kIconMult; break;
        case Op::Mod: bm = kIconMod; break;
        case Op::Count: bm = kIconCount; break;
        case Op::Every: bm = kIconEvery; break;
        case Op::Random: bm = kIconRandom; break;
        case Op::Output: bm = variant ? kIconOutputKeep : kIconOutput; break;
        case Op::Chance: bm = kIconChance; break;
        case Op::Delay: bm = kIconDelay; break;
        default: return;
        }
        bitmap(x, y, bm, kIcon, 4);
    }
    SDL_Renderer* r_;
};

int icon_variant(const Cell& c) { return c.op == Op::Fork ? c.param : c.option; }

// ---- Virtual buttons ----
enum Btn { A, B, X, Y, L1, R1, L2, R2, Start, Select, Menu, Up, Down, Left, Right, kBtnCount };
const char* kBtnName[kBtnCount] = {"A", "B", "X", "Y", "L1", "R1", "L2", "R2", "START", "SELECT", "MENU",
                                   "UP", "DOWN", "LEFT", "RIGHT"};

const char* kRoot[12] = {"C", "C#", "D", "EB", "E", "F", "F#", "G", "AB", "A", "BB", "B"};
const char* kScaleShort[kScaleCount] = {"MAJ", "MIN", "MAJ5", "MIN5"};
const char kDirName[4] = {'N', 'E', 'S', 'W'};
// Popup rows: routing and time, values, then thinning and sound.
const Op kPalette[] = {Op::Source, Op::Turn,  Op::Fork,   Op::Gate,  Op::Delay,
                       Op::Add,    Op::Mult,  Op::Mod,    Op::Count, Op::Random,
                       Op::Every,  Op::Chance, Op::Output};
constexpr int kPaletteSize = 13;
constexpr int kPaletteCols = 5, kPaletteRows = (kPaletteSize + kPaletteCols - 1) / kPaletteCols;

std::string note_name(int p) { return std::string(kRoot[p % 12]) + std::to_string(p / 12 - 1); }
// A pulse value as shown in its cell: at most 3 characters.
std::string pulse_text(int v) { return v > 999 ? "99+" : v < -99 ? "-99" : std::to_string(v); }
int value_scale(size_t chars) { return chars == 1 ? 6 : chars == 2 ? 5 : chars == 3 ? 3 : 2; }

// Copy of engine state for one frame.
struct View {
    World world;
    std::vector<Runtime> rt;
    std::vector<Pulse> pulses;
    uint64_t tick = 0;
    bool playing = false;
    std::string fault;
    bool midi_ready = false, midi_failed = false;
    uint64_t misses = 0, dropped_pulses = 0, dropped_notes = 0;
    int64_t tick_ns = 1;
};

enum class Mode { Grid, Move, Aim };
enum class Dialog { None, OpPopup, ActionPopup, Edit, MainMenu, Controls };
enum class PickFor { Place, ChangeType };

enum MenuRow { kTempo, kGate, kRoot_, kScale, kTheme, kInfo, kLoad, kPanic, kControls, kExit, kMenuRows };
enum EditRow { kMove, kValue, kOctave, kOption, kType };

const char* kControlLines[] = {
    "D-PAD     MOVE CURSOR",    "Y HOLD    VALUES + ROUTES",      "Y+D-PAD   JUMP 4 CELLS",
    "A         PLACE / EDIT / MOVE",
    "B         ERASE MENU",     "X         ROTATE",            "L1 R1     VALUE - +",
    "L2        UNDO",           "R2        AIM AND INJECT",    "RIGHT     PLAY / PAUSE",
    "CENTER    STOP",           "LEFT      MENU (INFO INSIDE)",
};

std::string world_path() {
    if (const char* p = std::getenv("SPORE_WORLD")) return p;
#ifdef SPORE_TARGET
    return "world.json"; // launch.sh runs from the Pak directory
#else
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.spore-world.json";
#endif
}

std::string config_path() {
    if (const char* p = std::getenv("SPORE_CONFIG")) return p;
#ifdef SPORE_TARGET
    return "spore.cfg"; // launch.sh runs from the Pak directory
#else
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.spore.cfg";
#endif
}

class Gui {
public:
    // restore: start from the autosaved patch if there is one, else machine `index`.
    Gui(const std::vector<Machine>& all, size_t index, bool restore, Transport& t)
        : machines_(all), index_(index), sim_(all[index].world), midi_(t), player_(sim_, midi_) {
        load_pick_ = index;
        cx_ = all[index].cx;
        cy_ = all[index].cy;
        load_config();
        std::string msg = all[index].name + "  START PLAY  MENU HELP";
        World saved;
        std::string err;
        if (restore && load_world(world_path(), saved, err)) {
            sim_ = Sim(saved);
            cursor_on_first_operator();
            msg = "LAST PATCH RESTORED  START PLAY";
        } else if (restore && !err.empty()) {
            // Keep the unreadable file aside instead of overwriting it.
            std::fprintf(stderr, "autosave unreadable (%s): kept as %s.bad\n", err.c_str(), world_path().c_str());
            std::rename(world_path().c_str(), (world_path() + ".bad").c_str());
            msg = "SAVED PATCH UNREADABLE: KEPT AS .BAD";
        }
        saved_json_ = world_to_json(sim_.world());
        toast(msg, 4000);
    }

    int run(const char* screenshot) {
        std::signal(SIGINT, on_signal);
        std::signal(SIGTERM, on_signal);
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) < 0) {
            std::fprintf(stderr, "SDL init: %s\n", SDL_GetError());
            return 1;
        }
#ifdef SPORE_TARGET
        const Uint32 flags = SDL_WINDOW_FULLSCREEN_DESKTOP;
#else
        const Uint32 flags = SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI;
#endif
        SDL_Window* window = SDL_CreateWindow("Spore", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kW, kH, flags);
        if (!window) {
            std::fprintf(stderr, "SDL window: %s\n", SDL_GetError());
            SDL_Quit();
            return 1;
        }
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
        SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, 0);
        if (!renderer) {
            std::fprintf(stderr, "SDL renderer: %s\n", SDL_GetError());
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 1;
        }
        // 1:1 on the Brick's 1024x768 panel; scales only if the output differs.
        SDL_RenderSetLogicalSize(renderer, kW, kH);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_Joystick* joy = SDL_NumJoysticks() > 0 ? SDL_JoystickOpen(0) : nullptr;
        int ow = 0, oh = 0;
        SDL_GetRendererOutputSize(renderer, &ow, &oh);
        std::printf("Spore %s\n", kVersion);
        std::printf("SDL video=%s output=%dx%d joysticks=%d %s\n", SDL_GetCurrentVideoDriver(), ow, oh,
                    SDL_NumJoysticks(), joy ? SDL_JoystickName(joy) : "");
        std::fflush(stdout);

        std::thread timing([this] { timing_loop(); });
        mirror_.start();
        script(std::getenv("SPORE_KEYS"));
        Canvas canvas(renderer);
        const char* frames_env = std::getenv("SPORE_SCREENSHOT_FRAMES");
        const int shot_at = frames_env ? std::max(1, std::atoi(frames_env)) : 3;
        int frames = 0;
        while (!g_quit && !quit_) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) event(e, joy);
            update_held();
            autosave(false);
            snapshot();
            draw(canvas);
            mirror_.capture(renderer);
            if (screenshot && ++frames == shot_at) {
                save(renderer, screenshot);
                quit_ = true;
            }
            SDL_RenderPresent(renderer);
            SDL_Delay(16);
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            player_.pause();
            midi_.panic();
        }
        autosave(true);
        stop_ = true;
        timing.join();
        mirror_.stop();
        if (joy) SDL_JoystickClose(joy);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 0;
    }

private:
    void cursor_on_first_operator() {
        const World& w = sim_.world();
        for (int i = 0; i < w.width * w.height; ++i)
            if (w.cells[static_cast<size_t>(i)].op != Op::Empty) {
                cx_ = i % w.width;
                cy_ = i / w.width;
                return;
            }
        cx_ = w.width / 2;
        cy_ = w.height / 2;
    }

    // Autosave (PRD §6): every 500 ms compare the authored world with the last
    // save; write once it has been unchanged for 1 s, and always on exit. Runs
    // on the UI thread, never the timing thread.
    void autosave(bool final_save) {
        const int64_t now = now_ns();
        if (!final_save && now < next_save_check_) return;
        next_save_check_ = now + 500 * kMs;
        World w;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            w = sim_.world();
        }
        const std::string json = world_to_json(w);
        if (json == saved_json_) return;
        if (!final_save && json != pending_json_) {
            pending_json_ = json;
            pending_since_ = now;
            return;
        }
        if (!final_save && now - pending_since_ < 1000 * kMs) return;
        std::string err;
        if (save_world(world_path(), w, err)) {
            saved_json_ = json;
        } else {
            std::fprintf(stderr, "autosave failed: %s\n", err.c_str());
            toast("AUTOSAVE FAILED: " + err);
        }
    }

    void timing_loop() {
        while (!stop_) {
            const int64_t now = now_ns();
            int64_t wake;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                wake = player_.update(now);
            }
            // Short cap so edits and play/stop are picked up promptly.
            const int64_t until = std::min(wake, now + 2 * kMs);
            std::this_thread::sleep_for(std::chrono::nanoseconds(std::max<int64_t>(0, until - now_ns())));
        }
    }

    void snapshot() {
        const int64_t now = now_ns();
        std::lock_guard<std::mutex> lock(mutex_);
        const World& w = sim_.world();
        v_.world = w;
        v_.rt.resize(w.cells.size());
        for (int y = 0; y < w.height; ++y)
            for (int x = 0; x < w.width; ++x) v_.rt[static_cast<size_t>(y * w.width + x)] = sim_.runtime(x, y);
        v_.pulses = sim_.pulses();
        const uint64_t prev = v_.tick;
        v_.tick = sim_.tick();
        v_.playing = player_.playing();
        v_.fault = player_.fault();
        v_.midi_ready = midi_.ready();
        v_.midi_failed = midi_.failed();
        v_.misses = player_.misses();
        v_.dropped_pulses = player_.dropped_pulses();
        v_.dropped_notes = player_.dropped_notes();
        v_.tick_ns = std::max<int64_t>(1, player_.tick_ns());

        const size_t n = w.cells.size();
        if (note_until_.size() != n) {
            note_until_.assign(n, 0);
            ctrl_until_.assign(n, 0);
            stamp_.assign(n, UINT64_MAX);
            trail_dir_.assign(n, E);
        }
        if (v_.tick < prev) std::fill(stamp_.begin(), stamp_.end(), UINT64_MAX); // reset or load
        if (v_.tick <= prev) return;
        // Trail stamps: the tick each cell last held a pulse.
        for (const Pulse& p : v_.pulses) {
            const size_t i = static_cast<size_t>(p.y * w.width + p.x);
            stamp_[i] = v_.tick;
            trail_dir_[i] = p.heading;
        }
        // Accent flashes for notes and control arrivals since the last frame.
        const int64_t hold = std::max<int64_t>(150 * kMs, v_.tick_ns * 9 / 10);
        for (size_t i = 0; i < n; ++i) {
            const Runtime& r = v_.rt[i];
            if (w.cells[i].op == Op::Output && r.active_tick != UINT64_MAX && r.active_tick >= prev && r.active_tick < v_.tick)
                note_until_[i] = now + std::max<int64_t>(250 * kMs, hold);
            if (r.control_tick != UINT64_MAX && r.control_tick >= prev && r.control_tick < v_.tick)
                ctrl_until_[i] = now + hold;
        }
    }

    // ---- Config (palette) ----
    static int palette_named(const char* name) {
        for (int i = 0; i < kPaletteCount; ++i) {
            const size_t n = std::strlen(kPalettes[i].name);
            bool same = true;
            for (size_t k = 0; k < n && same; ++k)
                same = name[k] && (name[k] & ~0x20) == kPalettes[i].name[k];
            if (same) return i;
        }
        return -1;
    }
    void load_config() {
        if (FILE* f = std::fopen(config_path().c_str(), "r")) {
            char line[64];
            while (std::fgets(line, sizeof(line), f))
                if (std::strncmp(line, "theme=", 6) == 0 && palette_named(line + 6) >= 0) theme_ = palette_named(line + 6);
            std::fclose(f);
        }
        if (const char* t = std::getenv("SPORE_THEME"))
            if (palette_named(t) >= 0) theme_ = palette_named(t);
    }
    void save_config() const {
        if (FILE* f = std::fopen(config_path().c_str(), "w")) {
            std::fprintf(f, "theme=%s\n", kPalettes[theme_].name);
            std::fclose(f);
        }
    }

    // ---- Input ----
    // SPORE_KEYS="B,DOWN": press and release these buttons at startup (screenshots,
    // smoke tests). "+Y"/"-Y" hold/release a button; WAIT lets the engine run 500 ms.
    void script(const char* keys) {
        if (!keys) return;
        snapshot();
        std::string s = keys;
        size_t pos = 0;
        while (pos <= s.size()) {
            const size_t end = std::min(s.find(',', pos), s.size());
            std::string k = s.substr(pos, end - pos);
            pos = end + 1;
            if (k == "WAIT") {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                snapshot();
                continue;
            }
            const char held = !k.empty() && (k[0] == '+' || k[0] == '-') ? k[0] : 0;
            if (held) k.erase(0, 1);
            for (int b = 0; b < kBtnCount; ++b) {
                if (k != kBtnName[b]) continue;
                if (held != '-') button(b, true);
                if (held != '+') button(b, false);
                snapshot();
            }
        }
    }

    void event(const SDL_Event& e, SDL_Joystick*& joy) {
        switch (e.type) {
        case SDL_QUIT: quit_ = true; break;
        case SDL_KEYDOWN:
        case SDL_KEYUP: {
            if (e.key.repeat) break;
            const int b = key_button(e.key.keysym.sym);
            if (b >= 0) button(b, e.type == SDL_KEYDOWN);
            break;
        }
        case SDL_JOYBUTTONDOWN:
        case SDL_JOYBUTTONUP: {
            const bool down = e.type == SDL_JOYBUTTONDOWN;
            const int b = joy_button(e.jbutton.button);
            if (down) {
                std::printf("input joy button %d -> %s\n", e.jbutton.button, b >= 0 ? kBtnName[b] : "unmapped");
                std::fflush(stdout);
                if (b < 0) toast("BUTTON " + std::to_string(e.jbutton.button) + " NOT MAPPED");
            }
            if (b >= 0) button(b, down);
            break;
        }
        case SDL_JOYAXISMOTION: {
            // Triggers may report as axes on some firmware: treat strong deflection as L2/R2.
            const int axis = e.jaxis.axis, value = e.jaxis.value;
            const int b = axis == 2 ? L2 : axis == 5 ? R2 : -1;
            const bool down = value > 16000;
            if (b >= 0 && down != held_[b]) {
                std::printf("input joy axis %d = %d -> %s\n", axis, value, kBtnName[b]);
                std::fflush(stdout);
                button(b, down);
            }
            break;
        }
        case SDL_JOYHATMOTION: {
            const int v = e.jhat.value;
            const bool up = v & SDL_HAT_UP, down = v & SDL_HAT_DOWN, left = v & SDL_HAT_LEFT, right = v & SDL_HAT_RIGHT;
            if (up != held_[Up]) button(Up, up);
            if (down != held_[Down]) button(Down, down);
            if (left != held_[Left]) button(Left, left);
            if (right != held_[Right]) button(Right, right);
            break;
        }
        case SDL_JOYDEVICEADDED:
            if (!joy) joy = SDL_JoystickOpen(e.jdevice.which);
            break;
        case SDL_JOYDEVICEREMOVED:
            if (joy && SDL_JoystickInstanceID(joy) == e.jdevice.which) {
                SDL_JoystickClose(joy);
                joy = nullptr;
            }
            break;
        default: break;
        }
    }

    // TrimUI Brick (verified in GEN-BRICK: B0 Y2 X3 L1 4 R1 5 START7 MENU8; A, SELECT, L2, R2 assumed).
    static int joy_button(int b) {
        switch (b) {
        case 0: return B;
        case 1: return A;
        case 2: return Y;
        case 3: return X;
        case 4: return L1;
        case 5: return R1;
        case 6: return Select;
        case 7: return Start;
        case 8: return Menu;
        case 9: return L2;
        case 10: return R2;
        default: return -1;
        }
    }

    // Desktop keyboard (README).
    static int key_button(SDL_Keycode k) {
        switch (k) {
        case SDLK_UP: return Up;
        case SDLK_DOWN: return Down;
        case SDLK_LEFT: return Left;
        case SDLK_RIGHT: return Right;
        case SDLK_a: return A;
        case SDLK_b: return B;
        case SDLK_x: return X;
        case SDLK_y: return Y;
        case SDLK_q: return L1;
        case SDLK_w: return R1;
        case SDLK_1: return L2;
        case SDLK_2: return R2;
        case SDLK_RETURN: return Start;
        case SDLK_TAB: return Select;
        case SDLK_ESCAPE: return Menu;
        default: return -1;
        }
    }

    static int dir_of(int b) { return b == Up ? N : b == Right ? E : b == Down ? S : b == Left ? W : -1; }

    void button(int b, bool down) {
        if (held_[b] == down) return;
        held_[b] = down;
        if (!down) return;
        const int64_t now = now_ns();
        since_[b] = now;
        next_repeat_[b] = now + 300 * kMs;
        if (b == L1 || b == R1) group_ = false; // a new press is a new undo step
        press(b, false);
    }

    void update_held() {
        const int64_t now = now_ns();
        for (int b : {Up, Down, Left, Right}) {
            if (!held_[b] || now < next_repeat_[b]) continue;
            next_repeat_[b] = now + (held_[Y] ? 220 : 90) * kMs;
            press(b, true);
        }
        // L1/R1: 350 ms delay, then accelerate to 5 steps after 1 s.
        for (int b : {L1, R1}) {
            if (!held_[b] || now - since_[b] < 350 * kMs || now < next_repeat_[b]) continue;
            next_repeat_[b] = now + 80 * kMs;
            const int steps = now - since_[b] > 1000 * kMs ? 5 : 1;
            press(b, true, steps);
        }
    }

    // One press (or a repeat of a held button).
    void press(int b, bool repeat, int steps = 1) {
        if (!repeat && b == Select) {
            stop_playback();
            return;
        }
        if (!repeat && b == Start) {
            play_stop();
            return;
        }
        switch (dialog_) {
        case Dialog::OpPopup: return op_popup_press(b, repeat);
        case Dialog::ActionPopup: return action_press(b, repeat);
        case Dialog::Edit: return edit_press(b, steps, repeat);
        case Dialog::MainMenu: return menu_press(b, steps, repeat);
        case Dialog::Controls:
            if (!repeat && (b == A || b == B || b == Menu)) dialog_ = Dialog::MainMenu;
            return;
        case Dialog::None: break;
        }
        const int dir = dir_of(b);
        if (mode_ == Mode::Aim) {
            if (dir >= 0 && !repeat) inject(dir);
            else if (!repeat && (b == B || b == R2)) mode_ = Mode::Grid;
            return;
        }
        if (mode_ == Mode::Move) {
            if (dir >= 0) move_cursor(dir);
            else if (repeat) return;
            else if (b == A) drop();
            else if (b == B) {
                cx_ = gx_;
                cy_ = gy_;
                mode_ = Mode::Grid;
                toast("MOVE CANCELLED");
            }
            return;
        }
        if (dir >= 0) return move_cursor(dir);
        if (repeat && b != L1 && b != R1) return;
        switch (b) {
        case A:
            if (occupied(cx_, cy_)) open_edit();
            else open_op_popup(PickFor::Place);
            break;
        case B:
            if (occupied(cx_, cy_)) dialog_ = Dialog::ActionPopup;
            break;
        case X: rotate(); break;
        case L1:
        case R1: param_step(b == L1 ? -steps : steps); break;
        case L2: undo(); break;
        case R2:
            if (!v_.playing) toast("PRESS START TO PLAY FIRST");
            else mode_ = Mode::Aim;
            break;
        case Menu:
            dialog_ = Dialog::MainMenu;
            confirm_ = -1;
            load_pick_ = index_;
            break;
        default: break; // Y is handled by drawing and cursor movement
        }
    }

    // ---- Operator popup ----
    void open_op_popup(PickFor why) {
        pick_for_ = why;
        pick_ = current_;
        if (why == PickFor::ChangeType)
            for (int i = 0; i < kPaletteSize; ++i)
                if (kPalette[i] == cell().op) pick_ = i;
        dialog_ = Dialog::OpPopup;
    }

    void op_popup_press(int b, bool repeat) {
        const int col = pick_ % kPaletteCols, row = pick_ / kPaletteCols;
        const int len = std::min(kPaletteCols, kPaletteSize - row * kPaletteCols);
        switch (b) {
        case Left: pick_ = row * kPaletteCols + (col + len - 1) % len; break;
        case Right: pick_ = row * kPaletteCols + (col + 1) % len; break;
        case Up:
        case Down: {
            const int r = (row + (b == Up ? kPaletteRows - 1 : 1)) % kPaletteRows;
            pick_ = std::min(r * kPaletteCols + col, kPaletteSize - 1);
            break;
        }
        case B:
            if (!repeat) dialog_ = pick_for_ == PickFor::ChangeType ? Dialog::Edit : Dialog::None;
            break;
        case A:
            if (repeat) break;
            dialog_ = Dialog::None;
            current_ = pick_;
            if (pick_for_ == PickFor::ChangeType) change_type(kPalette[pick_]);
            else edit_here(Edit::Place, 0, kPalette[pick_]);
            break;
        default: break;
        }
    }

    // Keeps the authored value when the new type has a parameter and it's in range.
    void change_type(Op op) {
        const Cell old = cell();
        if (op == old.op) return;
        remember(cx_, cy_);
        Edit e{Edit::Erase};
        e.x = static_cast<int16_t>(cx_);
        e.y = static_cast<int16_t>(cy_);
        submit(e);
        e.kind = Edit::Place;
        e.op = op;
        submit(e);
        const OpInfo& in = info(op);
        if (info(old.op).has_param && in.has_param && old.param >= in.min && old.param <= in.max && old.param != in.def) {
            Edit p{Edit::Param};
            p.x = e.x;
            p.y = e.y;
            p.value = old.param - in.def;
            submit(p);
        }
    }

    // ---- Erase confirmation (B, A) ----
    void action_press(int b, bool repeat) {
        if (repeat) return;
        if (b == B) {
            dialog_ = Dialog::None;
        } else if (b == A) {
            dialog_ = Dialog::None;
            const std::string name = info(cell().op).name;
            edit_here(Edit::Erase);
            toast("ERASED " + name + "   L2 UNDO");
        }
    }

    // ---- Edit dialog (A on an occupied cell) ----
    std::vector<EditRow> edit_rows() const {
        std::vector<EditRow> rows{kMove};
        if (info(cell().op).has_param) rows.push_back(kValue);
        if (cell().op == Op::Output) rows.push_back(kOctave);
        if (cell().op == Op::Output || cell().op == Op::Gate) rows.push_back(kOption);
        rows.push_back(kType);
        return rows;
    }

    void open_edit() {
        dialog_ = Dialog::Edit;
        edit_row_ = 0;
        group_ = false;
    }

    void edit_press(int b, int steps, bool repeat) {
        const auto rows = edit_rows();
        const int n = static_cast<int>(rows.size());
        edit_row_ = std::min(edit_row_, n - 1);
        const EditRow row = rows[static_cast<size_t>(edit_row_)];
        const int delta = b == Left || b == L1 ? -steps : b == Right || b == R1 ? steps : 0;
        switch (b) {
        case Up: edit_row_ = (edit_row_ + n - 1) % n; group_ = false; return;
        case Down: edit_row_ = (edit_row_ + 1) % n; group_ = false; return;
        case B:
            if (!repeat) dialog_ = Dialog::None;
            return;
        case Left:
        case Right:
        case L1:
        case R1:
            if (b == Left || b == Right) group_ = false; // each D-pad step is its own undo
            if (row == kValue) param_step(delta, false);
            else if (row == kOctave) edit_here(Edit::Octave, delta > 0 ? 1 : -1);
            else if (row == kOption && !repeat) edit_here(Edit::Option);
            return;
        case A:
            if (repeat) return;
            if (row == kMove) {
                dialog_ = Dialog::None;
                gx_ = cx_;
                gy_ = cy_;
                mode_ = Mode::Move;
            } else if (row == kOption) edit_here(Edit::Option);
            else if (row == kType) open_op_popup(PickFor::ChangeType);
            return;
        default: return;
        }
    }

    // ---- Main menu ----
    void menu_press(int b, int steps, bool repeat) {
        if (b == B || b == Menu) {
            if (!repeat) dialog_ = Dialog::None;
            return;
        }
        if (b == Up || b == Down) {
            menu_row_ = floor_mod(menu_row_ + (b == Up ? -1 : 1), kMenuRows);
            confirm_ = -1;
            return;
        }
        const int delta = b == Left || b == L1 ? -steps : b == Right || b == R1 ? steps : 0;
        const bool a = b == A && !repeat;
        std::lock_guard<std::mutex> lock(mutex_);
        const World& w = sim_.world();
        int bpm = w.bpm, gate = w.gate, root = w.root, scale = static_cast<int>(w.scale);
        switch (menu_row_) {
        case kTempo: bpm += delta; break;
        case kGate: gate += delta * 10; break;
        case kRoot_: root = floor_mod(root + delta, 12); break;
        case kScale: scale = floor_mod(scale + delta, kScaleCount); break;
        case kTheme:
            if ((delta && !repeat) || a) {
                theme_ = floor_mod(theme_ + (delta < 0 ? -1 : 1), kPaletteCount);
                save_config();
            }
            return;
        case kInfo:
            if (a) strip_ = !strip_;
            return;
        case kLoad:
            if (delta) {
                load_pick_ = static_cast<size_t>(floor_mod(static_cast<int>(load_pick_) + delta, static_cast<int>(machines_.size())));
                confirm_ = -1;
            }
            if (a && confirm(kLoad)) {
                player_.panic();
                player_.pause();
                index_ = load_pick_;
                sim_ = Sim(machines_[index_].world);
                cx_ = machines_[index_].cx;
                cy_ = machines_[index_].cy;
                undo_.clear();
                mode_ = Mode::Grid;
                dialog_ = Dialog::None;
                toast_locked(machines_[index_].name + " LOADED  START PLAY");
            }
            return;
        case kPanic:
            if (a) {
                player_.panic();
                mode_ = Mode::Grid;
                dialog_ = Dialog::None;
                toast_locked("PANIC: NOTES OFF, PULSES CLEARED");
            }
            return;
        case kControls:
            if (a) dialog_ = Dialog::Controls;
            return;
        case kExit:
            if (a && confirm(kExit)) quit_ = true;
            return;
        }
        if (delta) sim_.set_world_settings(bpm, gate, root, static_cast<Scale>(scale));
    }

    // Destructive rows need A twice.
    bool confirm(int row) {
        if (confirm_ == row) {
            confirm_ = -1;
            return true;
        }
        confirm_ = row;
        return false;
    }

    // ---- Editing ----
    const Cell& cell() const { return v_.world.at(cx_, cy_); }
    const Runtime& rt() const { return v_.rt[static_cast<size_t>(cy_ * v_.world.width + cx_)]; }
    bool occupied(int x, int y) const { return v_.world.at(x, y).op != Op::Empty; }

    // Plain step, or with Y held, jump to the next beat line (every 4 cells).
    void move_cursor(int dir) {
        const int oldx = cx_, oldy = cy_;
        const int maxx = v_.world.width - 1, maxy = v_.world.height - 1;
        if (held_[Y]) {
            auto jump = [](int v, int d) { return d > 0 ? (v / kBeat + 1) * kBeat : (v % kBeat ? v - v % kBeat : v - kBeat); };
            if (kDx[dir]) cx_ = jump(cx_, kDx[dir]);
            if (kDy[dir]) cy_ = jump(cy_, kDy[dir]);
        } else {
            cx_ += kDx[dir];
            cy_ += kDy[dir];
        }
        cx_ = std::min(maxx, std::max(0, cx_));
        cy_ = std::min(maxy, std::max(0, cy_));
        if (cx_ != oldx || cy_ != oldy)
            value_toast_ = occupied(cx_, cy_) ? now_ns() + 1200 * kMs : 0;
    }

    void play_stop() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (player_.playing()) {
            player_.pause();
            if (mode_ == Mode::Aim) mode_ = Mode::Grid;
            toast_locked("Pause");
        } else {
            player_.play(now_ns());
            toast_locked("Play");
        }
    }

    void stop_playback() {
        std::lock_guard<std::mutex> lock(mutex_);
        player_.reset();
        mode_ = Mode::Grid;
        dialog_ = Dialog::None;
        toast_locked("Stop");
    }

    // Paused edits apply now; re-read so the next press sees them.
    void submit(const Edit& e) {
        bool applied;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            applied = !player_.playing();
            const bool ok = applied ? sim_.apply_now(e) : sim_.queue(e);
            if (!ok) toast_locked("EDIT REJECTED");
        }
        if (applied) snapshot();
    }

    void remember(int x, int y, int x2 = -1, int y2 = -1) {
        undo_.clear();
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto [ux, uy] : {std::pair<int, int>{x, y}, std::pair<int, int>{x2, y2}}) {
            if (ux < 0) continue;
            Edit r{Edit::Restore};
            r.x = static_cast<int16_t>(ux);
            r.y = static_cast<int16_t>(uy);
            r.cell = sim_.world().at(ux, uy);
            undo_.push_back(r);
        }
    }

    void edit_here(Edit::Kind kind, int32_t value = 0, Op op = Op::Empty) {
        if (kind == Edit::Erase && !occupied(cx_, cy_)) return;
        if (kind == Edit::Place && occupied(cx_, cy_)) return;
        remember(cx_, cy_);
        Edit e{kind};
        e.x = static_cast<int16_t>(cx_);
        e.y = static_cast<int16_t>(cy_);
        e.value = value;
        e.op = op;
        submit(e);
    }

    void rotate() {
        if (!occupied(cx_, cy_)) return;
        if (cell().op == Op::Output) {
            toast("OUTPUT HAS NO DIRECTION");
            return;
        }
        edit_here(Edit::Rotate);
    }

    void param_step(int delta, bool show = true) {
        const Op op = cell().op;
        if (op == Op::Empty) return;
        if (!info(op).has_param) {
            toast(std::string(info(op).name) + " HAS NO VALUE");
            return;
        }
        if (!group_) remember(cx_, cy_);                // one undo per press-and-hold
        group_ = true;
        Edit e{Edit::Param};
        e.x = static_cast<int16_t>(cx_);
        e.y = static_cast<int16_t>(cy_);
        e.value = delta;
        submit(e);
        if (show) value_toast_ = now_ns() + 1200 * kMs;
    }

    void drop() {
        if (cx_ == gx_ && cy_ == gy_) {
            mode_ = Mode::Grid;
            return;
        }
        if (occupied(cx_, cy_)) {
            toast("CELL TAKEN: PICK AN EMPTY ONE");
            return;
        }
        remember(gx_, gy_, cx_, cy_);
        Edit e{Edit::Move};
        e.x = static_cast<int16_t>(gx_);
        e.y = static_cast<int16_t>(gy_);
        e.x2 = static_cast<int16_t>(cx_);
        e.y2 = static_cast<int16_t>(cy_);
        submit(e);
        mode_ = Mode::Grid;
    }

    void inject(int dir) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!player_.playing()) {
            mode_ = Mode::Grid;
            toast_locked("STOPPED: AIM ENDED");
            return;
        }
        Edit e{Edit::Inject};
        e.x = static_cast<int16_t>(cx_);
        e.y = static_cast<int16_t>(cy_);
        e.value = dir;
        sim_.queue(e);
        flash_dir_ = dir;
        flash_until_ = now_ns() + 150 * kMs;
    }

    void undo() {
        if (undo_.empty()) {
            toast("NOTHING TO UNDO");
            return;
        }
        const std::vector<Edit> edits = undo_;
        undo_.clear();
        for (const Edit& e : edits) submit(e);
        toast("UNDONE");
    }

    // ---- Toasts ----
    void toast(const std::string& s, int ms = 1500) {
        std::lock_guard<std::mutex> lock(mutex_);
        toast_locked(s, ms);
    }
    void toast_locked(const std::string& s, int ms = 1500) {
        toast_ = s;
        toast_until_ = now_ns() + ms * kMs;
        value_toast_ = 0;
    }

    // ---- Drawing ----
    const Palette& th() const { return kPalettes[theme_]; }

    void draw(Canvas& c) {
        const Palette& t = th();
        const int64_t now = now_ns();
        c.color(t.background);
        SDL_RenderClear(c.r_);
        const World& w = v_.world;
        // No grid lines: a tiny muted dot centres each empty cell, and a small
        // cross marks every 4th cell both ways (beat points, ADR §1).
        const std::vector<Route> routes = visible_routes();
        std::vector<bool> routed(w.cells.size(), false);
        for (const Route& r : routes)
            for (int i = 0; i < r.cells; ++i)
                routed[static_cast<size_t>((r.y + kDy[r.dir] * i) * w.width + r.x + kDx[r.dir] * i)] = true;
        c.color(t.f_low);
        for (int y = 0; y < w.height; ++y)
            for (int x = 0; x < w.width; ++x) {
                const size_t i = static_cast<size_t>(y * w.width + x);
                if (w.at(x, y).op != Op::Empty || recent(i) || routed[i]) continue;
                const int mx = x * kCell + kCell / 2, my = y * kCell + kCell / 2;
                if (x % kBeat == 0 && y % kBeat == 0) {
                    c.fill(mx - 7, my - 1, 14, 3);
                    c.fill(mx - 1, my - 7, 3, 14);
                } else {
                    c.fill(mx - 2, my - 2, 4, 4);
                }
            }
        draw_routes(c, routes);
        draw_pulses(c);
        for (int y = 0; y < w.height; ++y)
            for (int x = 0; x < w.width; ++x) draw_cell(c, x, y, now);
        draw_cursor(c, now);
        if (mode_ != Mode::Grid) {
            c.color(t.b_inv);
            c.frame(0, 0, kW, kH, 6);
        }
        if (strip_) draw_strip(c);
        draw_message(c, now);
        switch (dialog_) {
        case Dialog::OpPopup: draw_op_popup(c); break;
        case Dialog::ActionPopup: draw_action_popup(c); break;
        case Dialog::Edit: draw_edit(c); break;
        case Dialog::MainMenu:
        case Dialog::Controls:
            c.color(t.background, 153);
            c.fill(0, 0, kW, kH);
            if (dialog_ == Dialog::MainMenu) draw_menu(c);
            else draw_controls(c);
            break;
        case Dialog::None: break;
        }
    }

    bool empty_cell(int x, int y) const { return v_.world.in(x, y) && v_.world.at(x, y).op == Op::Empty; }

    // Cells a pulse held this tick or the previous tick (pulse or trail).
    bool recent(size_t i) const { return i < stamp_.size() && stamp_[i] != UINT64_MAX && v_.tick - stamp_[i] <= 1; }

    // A pulse fills its cell. One dithered cell fades away behind it.
    void draw_pulses(Canvas& c) {
        const Palette& t = th();
        const World& w = v_.world;
        const size_t n = w.cells.size();
        if (stamp_.size() != n) return;
        static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
        c.color(t.f_med);
        for (size_t i = 0; i < n; ++i) {
            if (stamp_[i] == UINT64_MAX || w.cells[i].op != Op::Empty) continue;
            const uint64_t age = v_.tick - stamp_[i];
            if (age > 1) continue;
            const int x = static_cast<int>(i % static_cast<size_t>(w.width)) * kCell;
            const int y = static_cast<int>(i / static_cast<size_t>(w.width)) * kCell;
            if (age == 0) {
                c.fill(x, y, kCell, kCell);
                continue;
            }
            const bool horizontal = trail_dir_[i] == E || trail_dir_[i] == W;
            const int dir = trail_dir_[i];
            for (int yy = y; yy < y + kCell; yy += 4)
                for (int xx = x; xx < x + kCell; xx += 4) {
                    const int px = (xx - x) / 4, py = (yy - y) / 4;
                    const int along = dir == E ? px : dir == W ? 15 - px : dir == S ? py : 15 - py;
                    const int across = std::abs((horizontal ? py : px) * 4 + 2 - kCell / 2);
                    const int level = (3 + along * 6 / 15) * std::max(0, 18 - across) / 18;
                    if (bayer[((yy / 4) % 4) * 4 + (xx / 4) % 4] >= level) continue;
                    c.fill(xx, yy, 4, 4);
                }
        }
        c.color(t.f_inv);
        for (const Pulse& p : v_.pulses) {
            if (!empty_cell(p.x, p.y)) continue;
            const std::string label = pulse_text(p.value);
            const int scale = value_scale(label.size());
            c.text_center(p.x * kCell + kCell / 2, p.y * kCell + kCell / 2 - 7 * scale / 2, label, scale);
        }
    }

    std::string cell_label(const Cell& cl, const Runtime& r) const {
        switch (cl.op) {
        case Op::Empty:
        case Op::Turn: return "";
        case Op::Fork: return cl.param ? "L" : "R";
        case Op::Output: return std::to_string(cl.param);
        case Op::Count: return std::to_string(r.counter);
        default: return std::to_string(r.param);
        }
    }

    void draw_cell(Canvas& c, int x, int y, int64_t now) {
        const Palette& t = th();
        const World& w = v_.world;
        const size_t i = static_cast<size_t>(y * w.width + x);
        const Cell& cl = w.cells[i];
        if (cl.op == Op::Empty) return;
        const Runtime& r = v_.rt[i];
        const int px = x * kCell, py = y * kCell;
        const bool values = held_[Y];
        // Operators never invert; a note or a consumed control turns them accent.
        const bool note = now < note_until_[i], control = now < ctrl_until_[i];
        const Rgb fg = note ? t.b_inv : t.f_high;
        c.color(control ? t.b_inv : fg);
        if (values && cl.op != Op::Turn) {
            const std::string label = cell_label(cl, r);
            const int scale = value_scale(label.size());
            c.text_center(px + kCell / 2, py + (kCell - 7 * scale) / 2, label, scale);
        } else {
            c.operator_icon(px, py, cl.op, cl.mount, icon_variant(cl));
        }
    }

    // ---- Routes: where an operator's output goes (ADR §5) ----
    // A route crosses empty cells to the first operator or the grid edge. Its
    // marks never enter an icon: dots run through empty cells only, and the
    // plug sits in the target's 8 px margin, on the side the pulse arrives.
    enum class Landing { Edge, Data, Value, Lost };
    struct Route {
        int x, y, dir; // first empty cell after the operator, heading
        int cells;     // empty cells crossed
        Landing end;
    };

    void routes_from(int x, int y, std::vector<Route>& out) const {
        const World& w = v_.world;
        const Cell& cl = w.at(x, y);
        const int m = cl.mount;
        // OUTPUT has no route of its own: a passed pulse keeps its heading.
        int dirs[2] = {cl.op == Op::Output ? -1 : m, -1};
        if (cl.op == Op::Fork || cl.op == Op::Gate) dirs[1] = branch_heading(cl);
        for (int d : dirs) {
            if (d < 0) continue;
            Route r{x + kDx[d], y + kDy[d], d, 0, Landing::Edge};
            int tx = r.x, ty = r.y;
            while (w.in(tx, ty) && w.at(tx, ty).op == Op::Empty) {
                ++r.cells;
                tx += kDx[d];
                ty += kDy[d];
            }
            if (w.in(tx, ty)) r.end = landing(w.at(tx, ty), d);
            out.push_back(r);
        }
    }

    // Mirrors Sim::step through the same port rules; SOURCE discards data.
    static Landing landing(const Cell& target, int heading) {
        const int from = opposite(heading);
        if (data_port(target, from)) return target.op == Op::Source ? Landing::Lost : Landing::Data;
        if (value_port(target, from)) return Landing::Value;
        return Landing::Lost;
    }

    // Routes shown now: the cursor's operator, or every operator while Y is held.
    std::vector<Route> visible_routes() const {
        std::vector<Route> out;
        if (mode_ != Mode::Grid || (dialog_ != Dialog::None && dialog_ != Dialog::Edit)) return out;
        const World& w = v_.world;
        if (held_[Y]) {
            for (int y = 0; y < w.height; ++y)
                for (int x = 0; x < w.width; ++x)
                    if (w.at(x, y).op != Op::Empty) routes_from(x, y, out);
        } else if (w.in(cx_, cy_) && w.at(cx_, cy_).op != Op::Empty) {
            routes_from(cx_, cy_, out);
        }
        return out;
    }

    // Rect in cell (x, y) given along the heading `dir` (from the edge the
    // route enters) and across it (from its left side), in px.
    static void route_rect(Canvas& c, int x, int y, int dir, int along, int len, int across, int width) {
        const int px = x * kCell, py = y * kCell;
        switch (dir) {
        case N: c.fill(px + across, py + kCell - along - len, width, len); break;
        case E: c.fill(px + along, py + across, len, width); break;
        case S: c.fill(px + kCell - across - width, py + along, width, len); break;
        case W: c.fill(px + kCell - along - len, py + kCell - across - width, len, width); break;
        }
    }

    void draw_routes(Canvas& c, const std::vector<Route>& routes) {
        const Palette& t = th();
        for (const Route& r : routes) {
            // Routes that feed nothing are dimmer than real connections.
            const bool feeds = r.end == Landing::Data || r.end == Landing::Value;
            c.color(feeds ? t.f_med : t.f_low);
            for (int i = 0; i < r.cells; ++i) {
                const int x = r.x + kDx[r.dir] * i, y = r.y + kDy[r.dir] * i;
                const bool last = i == r.cells - 1 && r.end != Landing::Edge;
                // 4 px dots on the grid dots' centre line, one through each cell centre.
                for (int along = 6; along < kCell; along += 8) {
                    if (last && along > 46) break; // room for the plug
                    route_rect(c, x, y, r.dir, along, 4, 30, 4);
                }
            }
            if (!feeds) continue;
            // The plug straddles the target's edge, 4 px clear of both icons:
            // solid for data, split for a value input.
            const int tx = r.x + kDx[r.dir] * r.cells, ty = r.y + kDy[r.dir] * r.cells;
            c.color(t.f_high);
            if (r.end == Landing::Data) {
                route_rect(c, tx, ty, r.dir, -4, 8, 20, 24);
            } else {
                route_rect(c, tx, ty, r.dir, -4, 8, 16, 8);
                route_rect(c, tx, ty, r.dir, -4, 8, 40, 8);
            }
        }
    }

    void draw_cursor(Canvas& c, int64_t now) {
        const Palette& t = th();
        const int px = cx_ * kCell, py = cy_ * kCell;
        if (mode_ == Mode::Move) {
            // Source stays outlined; a ghost of the operator follows the cursor.
            c.color(t.b_inv);
            c.frame(gx_ * kCell + 4, gy_ * kCell + 4, kCell - 8, kCell - 8, 3);
            if (!occupied(cx_, cy_)) {
                c.color(t.f_low);
                const Cell& picked = v_.world.at(gx_, gy_);
                c.operator_icon(px, py, picked.op, picked.mount, icon_variant(picked));
            }
        }
        c.color(t.b_inv);
        c.frame(px - 2, py - 2, kCell + 4, kCell + 4, 4);
        c.color(t.background);
        c.frame(px + 2, py + 2, kCell - 4, kCell - 4, 2);
        if (mode_ == Mode::Aim) {
            const bool flash = now < flash_until_;
            for (int d = 0; d < 4; ++d) {
                const int ax = px + 16 + kDx[d] * 52, ay = py + 16 + kDy[d] * 52;
                c.color(t.background);
                c.fill(ax - 2, ay - 2, 36, 36);
                c.color(flash && d == flash_dir_ ? t.f_high : t.b_inv);
                c.bitmap(ax, ay, kArrow, 8, 4, N, d);
            }
        }
    }

    // The info strip flips to the top when the cursor is near the bottom.
    bool overlays_top() const { return cy_ >= 8; }

    void draw_strip(Canvas& c) {
        const Palette& t = th();
        const int h = 96, y = overlays_top() ? 0 : kH - h;
        c.color(t.b_low);
        c.fill(0, y, kW, h);
        c.color(t.f_high);
        c.fill(0, overlays_top() ? y + h - 2 : y, kW, 2);
        const World& w = v_.world;
        char b[96];
        std::snprintf(b, sizeof(b), "%s %d  %s %s  %d%%", v_.playing ? "PLAY" : "STOP", w.bpm, kRoot[w.root],
                      kScaleShort[static_cast<int>(w.scale)], w.gate);
        std::string line1 = b;
        line1 += v_.midi_ready ? "  MIDI OK" : v_.midi_failed ? "  MIDI FAIL" : "  MIDI WAIT";
        if (v_.dropped_pulses || v_.dropped_notes || v_.misses)
            line1 += "  DROP " + std::to_string(v_.dropped_pulses + v_.dropped_notes + v_.misses);
        if (!v_.fault.empty()) line1 = v_.fault;
        c.color(!v_.fault.empty() || v_.midi_failed ? t.b_inv : t.f_high);
        c.text(16, y + 16, line1.substr(0, 41), kBody);
        c.color(t.f_high);
        c.text(16, y + 56, inspector().substr(0, 41), kBody);
    }

    std::string inspector() const {
        const Cell& cl = cell();
        const Runtime& r = rt();
        const OpInfo& in = info(cl.op);
        char b[96];
        std::string s = cl.op == Op::Empty ? std::string("EMPTY  A PLACES ") + info(kPalette[current_]).name : in.name;
        switch (cl.op) {
        case Op::Empty: break;
        case Op::Turn: s += std::string(" OUT ") + kDirName[cl.mount]; break;
        case Op::Fork: s += cl.param ? " LEFT" : " RIGHT"; break;
        case Op::Count: s += " " + std::to_string(r.counter) + " OF " + std::to_string(r.param); break;
        case Op::Output:
            std::snprintf(b, sizeof(b), " CH%d OCT%d %s", cl.param, cl.octave, cl.option ? "KEEP" : "PASS");
            s += b;
            break;
        default:
            s += " " + std::to_string(cl.param);
            if (r.param != cl.param) s += " NOW " + std::to_string(r.param);
        }
        if (cl.op == Op::Every) s += " HIT " + std::to_string(r.hits);
        if (cl.op == Op::Gate) s += cl.option ? " ELSE L" : " ELSE R";
        if (cl.op == Op::Delay) s += " HOLD " + std::to_string(r.held_count);
        if (cl.op != Op::Empty && cl.op != Op::Source && cl.op != Op::Turn && cl.op != Op::Output)
            s += std::string(" FROM ") + kDirName[opposite(cl.mount)];
        if (in.modulatable) s += cl.op == Op::Gate ? " SIDE VALUE" : " SIDE VALUES";
        if (r.has_input) {
            s += " IN " + std::to_string(r.last_input);
            if (cl.op == Op::Output) s += " " + note_name(pitch(r.last_input, v_.world.root, v_.world.scale, cl.octave));
        }
        return s;
    }

    std::string value_text() const {
        const Cell& cl = cell();
        const Runtime& r = rt();
        std::string name = info(cl.op).name;
        for (size_t i = 1; i < name.size(); ++i)
            if (name[i] >= 'A' && name[i] <= 'Z') name[i] += 'a' - 'A';
        switch (cl.op) {
        case Op::Turn: return name + " " + kDirName[cl.mount];
        case Op::Output: return name + " " + std::to_string(cl.param);
        case Op::Chance: return name + " " + std::to_string(r.param) + "%";
        default: return name + " " + std::to_string(r.param);
        }
    }

    void draw_message(Canvas& c, int64_t now) {
        if (dialog_ != Dialog::None) return;
        const Palette& t = th();
        std::string msg;
        int scale = kBody;
        bool alert = false;
        if (now < value_toast_ && occupied(cx_, cy_)) {
            msg = value_text();
            scale = kTitle;
        } else if (now < toast_until_) {
            msg = toast_;
            if (msg == "Play" || msg == "Pause" || msg == "Stop") scale = kTitle;
        } else if (mode_ == Mode::Move) {
            msg = "MOVE  A DROP  B CANCEL";
        } else if (mode_ == Mode::Aim) {
            msg = "AIM  D-PAD INJECT  B DONE";
        } else if (!v_.fault.empty() || v_.midi_failed) {
            // Faults stay up until resolved, in the accent pair (ADR §7).
            msg = "! " + (v_.fault.empty() ? std::string("MIDI FAILED") : v_.fault);
            alert = true;
        }
        if (msg.empty()) return;
        msg = msg.substr(0, scale == kTitle ? 26 : 40);
        const int tw = Canvas::width(msg, scale), h = 7 * scale + 32, w = tw + 48;
        const int x = (kW - w) / 2;
        const int strip = strip_ && !overlays_top() ? 96 : 0;
        const int y = kH - strip - h - 20;
        c.color(alert ? t.b_inv : t.b_high);
        c.fill(x, y, w, h);
        c.color(t.f_inv);
        c.text(x + 24, y + 16, msg, scale);
    }

    // ---- Popups and dialogs ----
    // Box beside the cursor (right, else left), vertically centred on it and
    // clamped to the screen; never covers the cursor cell.
    void popup_box(Canvas& c, int w, int h) {
        const Palette& t = th();
        const int right = (cx_ + 1) * kCell + 12, left = cx_ * kCell - 12 - w;
        box_x_ = right + w <= kW - 8 ? right : std::max(8, left);
        box_y_ = std::min(kH - 8 - h, std::max(8, cy_ * kCell + kCell / 2 - h / 2));
        box_w_ = w;
        c.color(t.f_high);
        c.fill(box_x_ - 4, box_y_ - 4, w + 8, h + 8);
        c.color(t.b_low);
        c.fill(box_x_, box_y_, w, h);
    }

    // One 64 px row: label left, value right; selected row is inverted.
    void row(Canvas& c, int y, bool sel, const std::string& label, const std::string& value, bool adjustable) {
        const Palette& t = th();
        if (sel) {
            c.color(t.b_high);
            c.fill(box_x_ + 8, y, box_w_ - 16, kRow);
        }
        c.color(sel ? t.f_inv : t.f_high);
        c.text(box_x_ + 24, y + 18, label, kBody);
        std::string v = value;
        if (adjustable && sel) v = "< " + v + " >";
        c.text(box_x_ + box_w_ - 24 - Canvas::width(v, kBody), y + 18, v, kBody);
    }

    void draw_op_popup(Canvas& c) {
        const Palette& t = th();
        constexpr int tile = 72;
        popup_box(c, kPaletteCols * tile + 16, kPaletteRows * tile + 16 + 56);
        for (int i = 0; i < kPaletteSize; ++i) {
            const int tx = box_x_ + 8 + (i % kPaletteCols) * tile, ty = box_y_ + 8 + (i / kPaletteCols) * tile;
            const bool sel = i == pick_;
            c.color(sel ? t.b_high : t.b_med);
            if (sel) c.rounded(tx + 2, ty + 2, tile - 4, tile - 4);
            else c.frame(tx + 2, ty + 2, tile - 4, tile - 4, 2);
            c.color(sel ? t.f_inv : t.f_high);
            c.operator_icon(tx + 4, ty + 4, kPalette[i], E);
        }
        c.color(t.f_high);
        c.text_center(box_x_ + box_w_ / 2, box_y_ + kPaletteRows * tile + 22, info(kPalette[pick_]).name, kBody);
    }

    void draw_action_popup(Canvas& c) {
        popup_box(c, 280, kRow + 16);
        row(c, box_y_ + 8, true, "ERASE", "", false);
    }

    void draw_edit(Canvas& c) {
        const Cell& cl = cell();
        const Runtime& r = rt();
        const auto rows = edit_rows();
        const int n = static_cast<int>(rows.size());
        popup_box(c, 480, 64 + n * kRow + 8);
        const Palette& t = th();
        std::string head = info(cl.op).name;
        if (cl.op == Op::Turn) head += std::string("  OUT ") + kDirName[cl.mount];
        else if (cl.op != Op::Source && cl.op != Op::Output) head += std::string("  IN ") + kDirName[opposite(cl.mount)];
        c.color(t.f_med);
        c.text(box_x_ + 24, box_y_ + 20, head, kBody);
        int y = box_y_ + 64;
        for (int i = 0; i < n; ++i) {
            const bool sel = i == edit_row_;
            switch (rows[static_cast<size_t>(i)]) {
            case kMove: row(c, y, sel, "MOVE", "", false); break;
            case kValue: {
                const std::string v = cl.op == Op::Fork ? (r.param ? "LEFT" : "RIGHT")
                                    : cl.op == Op::Chance ? std::to_string(r.param) + "%" : std::to_string(r.param);
                const char* label = cl.op == Op::Output ? "CHANNEL" : cl.op == Op::Fork ? "BRANCH"
                                    : cl.op == Op::Count ? "LIMIT" : cl.op == Op::Gate ? "AT LEAST"
                                    : cl.op == Op::Delay ? "TICKS" : cl.op == Op::Chance ? "CHANCE" : "VALUE";
                row(c, y, sel, label, v, true);
                break;
            }
            case kOctave: row(c, y, sel, "OCTAVE", std::to_string(cl.octave), true); break;
            case kOption:
                if (cl.op == Op::Output) row(c, y, sel, "PULSE", cl.option ? "KEEP" : "PASS", true);
                else row(c, y, sel, "ELSE", cl.option ? "LEFT" : "RIGHT", true);
                break;
            case kType: row(c, y, sel, "CHANGE TYPE", "", false); break;
            }
            y += kRow;
        }
    }

    // Centred dialog (main menu, controls).
    void center_box(Canvas& c, int w, int h) {
        const Palette& t = th();
        box_x_ = (kW - w) / 2;
        box_y_ = (kH - h) / 2;
        box_w_ = w;
        c.color(t.f_high);
        c.fill(box_x_ - 4, box_y_ - 4, w + 8, h + 8);
        c.color(t.b_low);
        c.fill(box_x_, box_y_, w, h);
    }

    void draw_menu(Canvas& c) {
        const World& w = v_.world;
        center_box(c, 760, kMenuRows * kRow + 16);
        int y = box_y_ + 8;
        auto conf = [&](int r) { return confirm_ == r ? std::string("A AGAIN") : std::string(); };
        for (int i = 0; i < kMenuRows; ++i) {
            const bool sel = i == menu_row_;
            switch (i) {
            case kTempo: row(c, y, sel, "TEMPO", std::to_string(w.bpm) + " BPM", true); break;
            case kGate: row(c, y, sel, "GATE", std::to_string(w.gate) + "%", true); break;
            case kRoot_: row(c, y, sel, "ROOT", kRoot[w.root], true); break;
            case kScale: row(c, y, sel, "SCALE", scale_name(w.scale), true); break;
            case kTheme: {
                row(c, y, sel, "THEME", th().name, true);
                c.color(th().b_inv); // accent swatch
                c.fill(box_x_ + 220, y + 16, 32, 32);
                break;
            }
            case kInfo: row(c, y, sel, "INFO STRIP", strip_ ? "ON" : "OFF", false); break;
            case kLoad:
                row(c, y, sel, "LOAD", confirm_ == kLoad ? "A AGAIN" : machines_[load_pick_].name, confirm_ != kLoad);
                break;
            case kPanic: row(c, y, sel, "PANIC", "", false); break;
            case kControls: row(c, y, sel, "CONTROLS", "", false); break;
            case kExit: row(c, y, sel, "EXIT", conf(kExit), false); break;
            }
            y += kRow;
        }
    }

    void draw_controls(Canvas& c) {
        constexpr int n = sizeof(kControlLines) / sizeof(kControlLines[0]);
        center_box(c, 800, n * 56 + 32 + 56);
        c.color(th().f_high);
        int y = box_y_ + 30;
        for (const char* line : kControlLines) {
            c.text(box_x_ + 32, y, line, kBody);
            y += 56;
        }
        c.color(th().f_med);
        c.text(box_x_ + 32, y, std::string("Spore ") + kVersion, kBody);
    }

    static void save(SDL_Renderer* r, const char* path) {
        int w = 0, h = 0;
        SDL_GetRendererOutputSize(r, &w, &h);
        SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
        if (s && SDL_RenderReadPixels(r, nullptr, s->format->format, s->pixels, s->pitch) == 0) SDL_SaveBMP(s, path);
        if (s) SDL_FreeSurface(s);
    }

    const std::vector<Machine>& machines_;
    size_t index_, load_pick_ = 0;
    Sim sim_;
    MidiOut midi_;
    Player player_;
    std::mutex mutex_;
    std::atomic<bool> stop_{false};
    View v_;
    std::vector<int64_t> note_until_, ctrl_until_;
    Mirror mirror_;
    std::string saved_json_, pending_json_;
    int64_t pending_since_ = 0, next_save_check_ = 0;
    std::vector<uint64_t> stamp_;
    std::vector<uint8_t> trail_dir_;

    Mode mode_ = Mode::Grid;
    Dialog dialog_ = Dialog::None;
    PickFor pick_for_ = PickFor::Place;
    int theme_ = 0;
    int cx_ = 0, cy_ = 0, gx_ = 0, gy_ = 0, current_ = 0, pick_ = 0;
    int edit_row_ = 0, menu_row_ = 0, confirm_ = -1;
    int box_x_ = 0, box_y_ = 0, box_w_ = 0, flash_dir_ = 0;
    bool quit_ = false, strip_ = false, group_ = false;
    bool held_[kBtnCount] = {};
    int64_t since_[kBtnCount] = {}, next_repeat_[kBtnCount] = {};
    int64_t toast_until_ = 0, value_toast_ = 0, flash_until_ = 0;
    std::vector<Edit> undo_;
    std::string toast_;
};

} // namespace

int run_gui(const std::vector<Machine>& all, const std::string& name, Transport& t) {
    // No name: restore the autosaved patch, falling back to "pulse".
    const std::string want = name.empty() ? "pulse" : name;
    size_t index = 0;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].name == want) index = i;
    Gui gui(all, index, name.empty(), t);
    return gui.run(std::getenv("SPORE_SCREENSHOT"));
}

} // namespace spore
