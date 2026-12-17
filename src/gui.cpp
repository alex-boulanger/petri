// On-device gamepad screen (ADR 0001 rev 2). Native 1024x768: the 16x12 grid
// fills the panel with 64 px cells; everything else is a popup beside the
// cursor, a dialog, a toast or the info strip. A pulse fills its cell with its
// value, fading softly, and leaves a dithered trail. The engine runs on its own timing thread;
// rendering only reads a copy of the state.

#include "gui.hpp"

#include "audio_device.hpp"
#include "device_volume.hpp"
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
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace petri {
namespace {

constexpr int kW = 1024, kH = 768, kCell = 64, kBeat = 4;
constexpr int kViewWidth = kW / kCell, kViewHeight = kH / kCell;
constexpr int kMapCell = kW / kMapWidth;
static_assert(kMapWidth * kMapCell == kW && kMapHeight * kMapCell == kH);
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
    Rgb background, f_high, f_med, f_low, f_inv, b_high, b_med, b_low;
    Rgb purple, blue, yellow, red, pink; // pulse colors beside f_med, the green one
    // There is no accent color: beside six pulse colors, highlights invert (ADR 0010).
};
constexpr Rgb hex(uint32_t v) { return {static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)}; }
const Palette kPalettes[] = {
    // light, daylight contrast: emerald as green
    {"SUN", hex(0xFFFFFF), hex(0x000000), hex(0x007F5A), hex(0xA9A9A9), hex(0xFFFFFF),
     hex(0x000000), hex(0xE2E2E2), hex(0xF4F4F4), hex(0x6A35D9), hex(0x1597E5), hex(0xF0A500), hex(0xD8341C), hex(0xF08CC8)},
    // dark: mint as green
    {"NIGHT", hex(0x0F1115), hex(0xF2F2EC), hex(0x3FE0B5), hex(0x40464F), hex(0x0F1115),
     hex(0xF2F2EC), hex(0x2A2E36), hex(0x1A1D23), hex(0x9A62FF), hex(0x45AEFF), hex(0xFFD84A), hex(0xFF5542), hex(0xFF8AE0)},
};
Rgb pulse_hue(const Palette& t, Color c) {
    const Rgb hues[kColorCount] = {t.f_med, t.purple, t.blue, t.yellow, t.red, t.pink};
    return hues[static_cast<size_t>(c)];
}
// Dark or light, whichever reads better on `c`.
Rgb ink_on(Rgb c) { return c.r * 3 + c.g * 6 + c.b > 1150 ? hex(0x111111) : hex(0xF6F2E8); }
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
const char* kIconMeet = // output E: three inputs converge on a dot (NEED 1)
    "XX.........."
    ".XX........."
    "..XX........"
    "...XX...XX.."
    "....XX.XXXX."
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX"
    "....XX.XXXX."
    "...XX...XX.."
    "..XX........"
    ".XX........."
    "XX..........";
const char* kIconMeetNeed = // NEED 2: the inputs converge on a wall
    "XX.........."
    ".XX........."
    "..XX......XX"
    "...XX.....XX"
    "....XX....XX"
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX"
    "....XX....XX"
    "...XX.....XX"
    "..XX......XX"
    ".XX........."
    "XX..........";
const char* kIconSwitchFwd = // data heading E, branch R (to the S), set forward: the branch is dashed
    "............"
    "............"
    "............"
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX"
    "...XX......."
    "....XX......"
    "............"
    "......XX...."
    ".......XX..."
    "............"
    ".........XX.";
const char* kIconSwitchBranch = // set to the branch: forward is dashed
    "............"
    "............"
    "............"
    "XXXXX..XX..X"
    "XXXXX..XX..X"
    "...XX......."
    "....XX......"
    ".....XX....."
    "......XX...."
    ".......XX..."
    "........XX.."
    ".........XX.";
const char* kIconDrunk = // a random walk, drawn as a step plot
    "............"
    ".XXXXXX....."
    ".XXXXXX....."
    ".XX..XX....."
    ".XX..XX....."
    ".XX..XX..XXX"
    ".XX..XX..XXX"
    ".XX..XX..XX."
    "XXX..XX..XX."
    "XXX..XXXXXX."
    ".....XXXXXX."
    "............";
const char* kIconPaint = // a drop; its core shows the color it gives
    ".....XX....."
    "....XXXX...."
    "....XXXX...."
    "...XX..XX..."
    "..XX....XX.."
    "..XX....XX.."
    ".XX......XX."
    ".XX......XX."
    ".XX......XX."
    ".XX......XX."
    "..XXX..XXX.."
    "...XXXXXX...";
const char* kIconCycle = // going round; its core is the next color
    "...XXXXX..XX"
    "..XXXXXXX.XX"
    ".XX....XXXXX"
    "XX......XXXX"
    "XX.......XXX"
    "XX.........."
    "XX.........."
    "XX........XX"
    "XX.......XXX"
    ".XX.....XXX."
    "..XXXXXXXX.."
    "...XXXXXX...";
const char* kIconSplash = // a splat; its core is the last color
    ".....XX....."
    ".XX..XX..XX."
    ".XX......XX."
    "............"
    "............"
    "XX........XX"
    "XX........XX"
    "............"
    "............"
    ".XX......XX."
    ".XX..XX..XX."
    ".....XX.....";
const char* kIconSort = // data heading E; the color in its core leaves S
    "........XX.."
    "XXXXXXXXXXXX"
    "XXXXXXXXXXXX"
    "........XX.."
    "............"
    "............"
    "............"
    "............"
    "..XXXXXXXX.."
    "...XXXXXX..."
    "....XXXX...."
    ".....XX.....";
const char* kIconBeat = // one filled pulse among outlines
    "XXXXX..XXXXX"
    "XXXXX..X...X"
    "XXXXX..X...X"
    "XXXXX..X...X"
    "XXXXX..XXXXX"
    "............"
    "............"
    "XXXXX..XXXXX"
    "X...X..X...X"
    "X...X..X...X"
    "X...X..X...X"
    "XXXXX..XXXXX";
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
const char* kIconNote = // eighth note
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
const char* kIconNoteKeep = // the note lands on a floor and stays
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
const char* kIconControl =
    "............"
    "...XX......."
    "..XXXX......"
    "..X..X...XX."
    ".XX..XX...XX"
    "XX....X....X"
    "......X....X"
    "......XX..XX"
    ".......XXXX."
    ".......XXX.."
    "............"
    "............";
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
    // A pulse `size` px square: filled if it plays, an outline if it only sets.
    void pulse(int x, int y, int size, const Signal& s, Rgb hue, Rgb inside) {
        color(hue);
        fill(x, y, size, size);
        if (s.trig) return;
        const int edge = std::max(4, size / 10);
        color(inside);
        fill(x + edge, y + edge, size - 2 * edge, size - 2 * edge);
    }
    // The middle of an icon that has a color, filled or not as its pulses are.
    void pulse_core(int px, int py, Op op, const Signal& s, Rgb hue, Rgb inside) {
        const int x = px + 24, y = py + (op == Op::Paint ? 32 : 24);
        color(hue);
        fill(x + 4, y, 8, 16);
        fill(x, y + 4, 16, 8);
        if (s.trig) return;
        color(inside);
        fill(x + 4, y + 4, 8, 8);
    }
    // Operator icon centered in the 64 px box at (x, y). `variant` is the
    // L branch for FORK and GATE, KEEP for NOTE, NEED 2 for MEET, branch and
    // position for SWITCH (see icon_variant).
    void operator_icon(int x, int y, Op op, int dir, int variant = 0) {
        x += (kCell - kIcon * 4) / 2;
        y += (kCell - kIcon * 4) / 2;
        const char* bm = nullptr;
        switch (op) {
        case Op::Turn: bitmap(x, y, kIconTurn, kIcon, 4, N, dir); return;
        case Op::Fork: bitmap(x, y, kIconFork, kIcon, 4, E, dir, variant != 0); return;
        case Op::Gate: bitmap(x, y, kIconGate, kIcon, 4, E, dir, variant != 0); return;
        case Op::Control: bitmap(x, y, kIconControl, kIcon, 4, E, dir); return;
        case Op::Meet: bitmap(x, y, variant ? kIconMeetNeed : kIconMeet, kIcon, 4, E, dir); return;
        case Op::Switch: // variant bit 0: L branch, bit 1: set to the branch
            bitmap(x, y, variant & 2 ? kIconSwitchBranch : kIconSwitchFwd, kIcon, 4, E, dir, variant & 1);
            return;
        case Op::Source: bm = kIconSource; break;
        case Op::Add: bm = kIconAdd; break;
        case Op::Mult: bm = kIconMult; break;
        case Op::Mod: bm = kIconMod; break;
        case Op::Count: bm = kIconCount; break;
        case Op::Every: bm = kIconEvery; break;
        case Op::Random: bm = kIconRandom; break;
        case Op::Drunk: bm = kIconDrunk; break;
        case Op::Paint: bm = kIconPaint; break;
        case Op::Cycle: bm = kIconCycle; break;
        case Op::Splash: bm = kIconSplash; break;
        case Op::Sort: bitmap(x, y, kIconSort, kIcon, 4, E, dir, variant != 0); return;
        case Op::Beat: bm = kIconBeat; break;
        case Op::Note: bm = variant ? kIconNoteKeep : kIconNote; break;
        case Op::Chance: bm = kIconChance; break;
        case Op::Delay: bm = kIconDelay; break;
        default: return;
        }
        bitmap(x, y, bm, kIcon, 4);
    }
    SDL_Renderer* r_;
};

// SWITCH shows its position.
int icon_variant(const Cell& c) {
    if (c.op == Op::Switch) return c.option | (c.param ? 2 : 0);
    return c.op == Op::Fork ? c.param : c.option;
}

// ---- Virtual buttons ----
enum Btn { A, B, X, Y, L1, R1, L2, R2, Start, Select, Menu, Up, Down, Left, Right, kBtnCount };
const char* kBtnName[kBtnCount] = {"A", "B", "X", "Y", "L1", "R1", "L2", "R2", "START", "SELECT", "MENU",
                                   "UP", "DOWN", "LEFT", "RIGHT"};

const char* kRoot[12] = {"C", "C#", "D", "EB", "E", "F", "F#", "G", "AB", "A", "BB", "B"};
const char* kScaleShort[kScaleCount] = {"MAJ", "MIN", "MAJ5", "MIN5"};
const char kDirName[4] = {'N', 'E', 'S', 'W'};
// Operator popup (ADR 0004): one labelled row per use. kPalette lists the
// operators row by row; kGroups says where each row starts.
const Op kPalette[] = {Op::Source, Op::Count, Op::Random, Op::Drunk,              // make values
                       Op::Turn,   Op::Fork,  Op::Switch, Op::Meet,  Op::Gate,    // route pulses
                       Op::Add,    Op::Mult,  Op::Mod,                            // change values
                       Op::Paint,  Op::Cycle, Op::Splash, Op::Sort,               // change and split colors
                       Op::Delay,  Op::Every, Op::Chance, Op::Beat,               // time, thinning and trigs
                       Op::Note,   Op::Control};                                  // sound
constexpr int kPaletteSize = kOpCount - 1;
static_assert(sizeof(kPalette) / sizeof(kPalette[0]) == kPaletteSize, "every operator is in the popup");
struct OpGroup {
    const char* name;
    int first, count;
};
constexpr OpGroup kGroups[] = {{"MAKE", 0, 4}, {"ROUTE", 4, 5}, {"MATH", 9, 3}, {"COLOR", 12, 4}, {"TIME", 16, 4}, {"SOUND", 20, 2}};
constexpr int kGroupCount = sizeof(kGroups) / sizeof(kGroups[0]);
constexpr int kPaletteCols = 5; // the longest row
static_assert(kGroups[kGroupCount - 1].first + kGroups[kGroupCount - 1].count == kPaletteSize, "groups cover the popup");

int palette_group(int index) {
    int g = 0;
    while (g + 1 < kGroupCount && index >= kGroups[g + 1].first) ++g;
    return g;
}

// One line under the popup: what the highlighted operator does.
const char* op_hint(Op op) {
    switch (op) {
    case Op::Source: return "PULSE EVERY N TICKS";
    case Op::Count: return "COUNTS UP AND WRAPS";
    case Op::Random: return "RANDOM 0 TO N-1";
    case Op::Drunk: return "RANDOM WALK";
    case Op::Turn: return "TURNS PULSES";
    case Op::Fork: return "COPIES TO A BRANCH";
    case Op::Switch: return "SIDE PULSE FLIPS IT";
    case Op::Meet: return "COMBINES ARRIVALS";
    case Op::Gate: return "ROUTES BY VALUE";
    case Op::Add: return "ADDS N";
    case Op::Mult: return "MULTIPLIES BY N";
    case Op::Mod: return "REMAINDER BY N";
    case Op::Delay: return "HOLDS N TICKS";
    case Op::Every: return "PASSES EVERY NTH";
    case Op::Paint: return "CHANGES THE COLOR";
    case Op::Cycle: return "COLORS IN TURN";
    case Op::Splash: return "RANDOM COLORS";
    case Op::Sort: return "ONE COLOR GOES ASIDE";
    case Op::Beat: return "PLAYS N OF THE PULSES";
    case Op::Chance: return "PASSES BY CHANCE";
    case Op::Note: return "PLAYS A NOTE";
    case Op::Control: return "SETS MIX OR FX";
    default: return "";
    }
}

std::string note_name(int p) { return std::string(kRoot[p % 12]) + std::to_string(p / 12 - 1); }
// Values on the 0-Z scale are one character everywhere (ADR 0007).
std::string digit_text(int v) { return std::string(1, digit(v)); }
// The 0-100 setting one digit above or below `percent`.
int step_percent(int percent, int steps) { return digit_percent(std::clamp(percent_digit(percent) + steps, 0, kTop)); }
int value_scale(size_t chars) { return chars == 1 ? 6 : chars == 2 ? 5 : chars == 3 ? 3 : 2; }

struct CellView {
    int32_t param, counter; // the written main number; View::world has the live one
    uint64_t hits;
    bool has_input;
    Signal last_input;
    uint8_t held_count;
};

// Copy of engine state for one frame. Live values are needed only in detail view.
struct View {
    World world; // its blocks hold their live settings
    std::vector<int32_t> counters; // Runtime::counter, by cell
    std::array<CellView, kViewWidth * kViewHeight> rt{};
    std::vector<Pulse> pulses;
    uint64_t tick = 0;
    bool playing = false;
    std::string fault;
    bool output_ready = false, output_failed = false;
    ControlValues overrides = untouched_controls();
    uint64_t misses = 0, dropped_pulses = 0, dropped_notes = 0;
    int64_t tick_ns = 1;
};

enum class Mode { Grid, Move, Aim };
enum class Dialog { None, OpPopup, Edit, MainMenu, Mixer, Patches, Settings, Controls };
enum class PickFor { Place, ChangeType };

enum MenuRow { kMixMenu, kSoundMenu, kFxMenu, kTempo, kGate, kRoot_, kScale, kNewPatch, kPatches, kPanic, kSettings, kExit, kMenuRows };
// confirm() keys of the PATCHES dialog, clear of every MenuRow.
enum PatchConfirm { kConfirmLoad = 100, kConfirmSave, kConfirmErase };
enum SettingsRow { kTheme, kInfo, kControls, kSettingsRows };
enum EditAction { kMove, kType, kErase, kEditActions }; // below the block's settings
enum MixerPage { kMixPage, kSoundPage, kFxPage, kMixerPages };
enum MixRow { kLevel, kPan, kFilter, kDelaySend, kReverbSend, kMixRows };
enum SoundRow { kEngine, kHarmo, kTimbre, kMorph, kDecay, kSoundRows };
// FX rows: MODE, the seven shared targets in order, then OUTPUT (ADR 0005 §5).
enum FxRow { kDelayMode, kFirstFxTarget, kOutput = kFirstFxTarget + kFxTargetCount, kFxRows };
constexpr PartControl kMixControls[] = {Level, Pan, Cutoff, DelaySend, ReverbSend};
constexpr const char* kMixLabels[] = {"LEVEL", "PAN", "FILTER", "DELAY", "REVERB"};
constexpr const char* kSoundLabels[] = {"ENGINE", "HARMO", "TIMBRE", "MORPH", "DECAY"};
constexpr PartControl kSoundControls[] = {HarmoKnob, TimbreKnob, MorphKnob}; // from kHarmo
constexpr Color kSoundColors[] = {Color::Yellow, Color::Purple, Color::Blue, Color::Red}; // what a new NOTE listens to
constexpr bool is_macro(int row) { return row >= kHarmo && row <= kMorph; }
constexpr const char* kFxLabels[] = {"MODE", "TIME", "FEEDBACK", "TONE", "LEVEL", "DECAY", "TONE", "LEVEL", "OUTPUT"};

const char* kControlLines[] = {
    "D-PAD     MOVE CURSOR",    "Y HOLD    VALUES / MAP FINE",   "Y+D-PAD   JUMP IN CLOSE-UP",
    "A         PLACE / EDIT / ZOOM IN",
    "B         OVERVIEW / BACK", "X         ROTATE",            "L1 R1     VALUE - +",
    "L2        UNDO",           "R2        AIM AND INJECT",    "RIGHT     PLAY / PAUSE",
    "CENTER    STOP",           "LEFT      MENU (INFO INSIDE)",
};

std::string world_path() {
    if (const char* p = std::getenv("PETRI_WORLD")) return p;
#ifdef PETRI_TARGET
    return "world.json"; // launch.sh runs from the Pak directory
#else
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.petri-world.json";
#endif
}

std::string config_path() {
    if (const char* p = std::getenv("PETRI_CONFIG")) return p;
#ifdef PETRI_TARGET
    return "petri.cfg"; // launch.sh runs from the Pak directory
#else
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.petri.cfg";
#endif
}

class Gui {
public:
    // restore: start from the autosaved patch if there is one, else machine `index`.
    Gui(const std::vector<Machine>& all, size_t index, bool restore, Transport* midi, bool silent)
        : machines_(all), sim_(expand_map(all[index].world)),
          midi_(midi ? std::make_unique<MidiOut>(*midi) : nullptr),
          player_(sim_, midi_.get(), midi_ ? nullptr : &audio_.engine()), silent_(silent) {
        cx_ = all[index].cx;
        cy_ = all[index].cy;
        load_config();
        std::string msg = all[index].name + "  START PLAY  MENU HELP";
        World saved;
        std::string err;
        int version = kWorldFormatVersion;
        if (restore && load_world(world_path(), saved, err, &version)) {
            sim_ = Sim(expand_map(std::move(saved)));
            cursor_on_first_operator();
            msg = "LAST PATCH RESTORED  START PLAY";
            if (version < kWorldFormatVersion) { // converted: keep the original
                const std::string kept = world_path() + ".v" + std::to_string(version);
                std::ifstream in(world_path(), std::ios::binary);
                std::ofstream(kept, std::ios::binary) << in.rdbuf();
                std::fprintf(stderr, "autosave converted from format %d: original kept as %s\n", version, kept.c_str());
                msg = "OLD PATCH CONVERTED  START PLAY";
            }
        } else if (restore && !err.empty()) {
            // Keep the unreadable file aside instead of overwriting it.
            std::fprintf(stderr, "autosave unreadable (%s): kept as %s.bad\n", err.c_str(), world_path().c_str());
            std::rename(world_path().c_str(), (world_path() + ".bad").c_str());
            msg = "SAVED PATCH UNREADABLE: KEPT AS .BAD";
        }
        follow_cursor();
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
#ifdef PETRI_TARGET
        const Uint32 flags = SDL_WINDOW_FULLSCREEN_DESKTOP;
#else
        const Uint32 flags = SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI;
#endif
        SDL_Window* window = SDL_CreateWindow("Petri", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kW, kH, flags);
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
        std::printf("Petri %s\n", kVersion);
        std::printf("SDL video=%s output=%dx%d joysticks=%d %s\n", SDL_GetCurrentVideoDriver(), ow, oh,
                    SDL_NumJoysticks(), joy ? SDL_JoystickName(joy) : "");
        std::fflush(stdout);

        if (!midi_ && !silent_ && !audio_.open()) player_.pause("Audio unavailable: press START to retry");
        std::thread timing([this] { timing_loop(); });
        mirror_.start();
        script(std::getenv("PETRI_KEYS"));
        Canvas canvas(renderer);
        const char* frames_env = std::getenv("PETRI_SCREENSHOT_FRAMES");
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
            if (midi_) midi_->panic();
        }
        autosave(true);
        stop_ = true;
        timing.join();
        audio_.close();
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
        camera_ = {cx_ - kViewWidth / 2 + 1, cy_ - kViewHeight / 2 + 1}; // an empty map: centre the view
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
        v_.counters.resize(w.cells.size());
        for (size_t i = 0; i < w.cells.size(); ++i) {
            const Runtime& r = sim_.runtime(static_cast<int>(i) % w.width, static_cast<int>(i) / w.width);
            static_cast<Settings&>(v_.world.cells[i]) = r;
            v_.counters[i] = r.counter;
        }
        if (!overview_) {
            for (int y = camera_.y; y < camera_.y + kViewHeight; ++y) {
                for (int x = camera_.x; x < camera_.x + kViewWidth; ++x) {
                    const Runtime& r = sim_.runtime(x, y);
                    v_.rt[detail_index(x, y)] = {w.at(x, y).param, r.counter, r.hits, r.has_input, r.last_input, r.held_count};
                }
            }
        }
        v_.pulses = sim_.pulses();
        uint64_t prev = v_.tick;
        v_.tick = sim_.tick();
        v_.playing = player_.playing();
        v_.fault = player_.fault();
        v_.output_ready = midi_ ? midi_->ready() : silent_ || audio_.ready();
        v_.output_failed = midi_ ? midi_->failed() : !v_.output_ready;
        v_.overrides = player_.control_overrides();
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
            trail_signal_.assign(n, Signal());
        }
        if (reset_display_ || v_.tick < prev) {
            std::fill(stamp_.begin(), stamp_.end(), UINT64_MAX);
            std::fill(note_until_.begin(), note_until_.end(), 0);
            std::fill(ctrl_until_.begin(), ctrl_until_.end(), 0);
            reset_display_ = false;
            if (!v_.playing) return;
            if (v_.tick < prev) prev = 0;
        }
        if (v_.tick <= prev) return;
        // Trail stamps: the tick each cell last held a pulse.
        for (const Pulse& p : v_.pulses) {
            const size_t i = static_cast<size_t>(p.y * w.width + p.x);
            stamp_[i] = v_.tick;
            trail_dir_[i] = p.heading;
            trail_signal_[i] = p.signal;
        }
        // Accent flashes for notes and control arrivals since the last frame.
        const int64_t hold = std::max<int64_t>(150 * kMs, v_.tick_ns * 9 / 10);
        for (int y = 0; y < w.height; ++y) {
            for (int x = 0; x < w.width; ++x) {
                const Op op = w.at(x, y).op;
                if (op == Op::Empty) continue;
                const size_t i = static_cast<size_t>(y * w.width + x);
                const Runtime& r = sim_.runtime(x, y);
                if (plays_notes(op) && r.active_tick >= prev && r.active_tick < v_.tick) {
                    note_until_[i] = now + std::max<int64_t>(250 * kMs, hold);
                    part_until_[r.part] = note_until_[i];
                }
                if (r.control_tick >= prev && r.control_tick < v_.tick) ctrl_until_[i] = now + hold;
            }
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
        if (const char* t = std::getenv("PETRI_THEME"))
            if (palette_named(t) >= 0) theme_ = palette_named(t);
    }
    void save_config() const {
        if (FILE* f = std::fopen(config_path().c_str(), "w")) {
            std::fprintf(f, "theme=%s\n", kPalettes[theme_].name);
            std::fclose(f);
        }
    }

    // ---- Input ----
    // PETRI_KEYS="B,DOWN": press and release these buttons at startup (screenshots,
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
        case SDL_AUDIODEVICEREMOVED:
            if (!e.adevice.iscapture && audio_.is_playback_device(e.adevice.which)) {
                std::lock_guard<std::mutex> lock(mutex_);
                player_.pause("Audio disconnected: press START to retry");
                audio_.close();
            }
            break;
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

    // Desktop keyboard (docs/DEVELOPING.md).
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
        const bool travel = overview_ && dialog_ == Dialog::None && !held_[Y] && dir_of(b) >= 0;
        next_repeat_[b] = now + (travel ? 200 : 300) * kMs;
        if (b == L1 || b == R1) group_ = false; // a new press is a new undo step
        press(b, false);
    }

    void update_held() {
        const int64_t now = now_ns();
        const bool map = overview_ && dialog_ == Dialog::None;
        int interval = map ? (held_[Y] ? 90 : 64) : (held_[Y] ? 220 : 90);
        if (mode_ == Mode::Aim && dialog_ == Dialog::None) interval = std::max(1, 15000 / v_.world.bpm); // one tick
        for (int b : {Up, Down, Left, Right}) {
            if (!held_[b] || now < next_repeat_[b]) continue;
            next_repeat_[b] = now + interval * kMs;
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
        case Dialog::Edit: return edit_press(b, steps, repeat);
        case Dialog::MainMenu: return menu_press(b, steps, repeat);
        case Dialog::Mixer: return mixer_press(b, repeat);
        case Dialog::Patches: return patches_press(b, repeat);
        case Dialog::Settings: return settings_press(b, repeat);
        case Dialog::Controls:
            if (!repeat && (b == A || b == B || b == Menu)) dialog_ = Dialog::Settings;
            return;
        case Dialog::None: break;
        }
        const int dir = dir_of(b);
        if (mode_ == Mode::Aim) {
            // Holding the D-pad repeats once per tick (update_held).
            if (dir >= 0) inject(dir);
            else if (b == L1 || b == R1) {
                aim_value_ = std::clamp(aim_value_ + (b == L1 ? -steps : steps), 0, kTop);
                toast("AIM " + digit_text(aim_value_) + "  L1 R1 VALUE  B DONE");
            }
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
                follow_cursor();
                mode_ = Mode::Grid;
                toast("MOVE CANCELLED");
            }
            return;
        }
        if (!repeat && b == Menu) {
            dialog_ = Dialog::MainMenu;
            confirm_ = -1;
            return;
        }
        if (overview_) {
            if (dir >= 0) {
                const int stride = held_[Y] ? 1 : kBeat;
                map_cursor_.x = std::clamp(map_cursor_.x + stride * kDx[dir], 0, kMapWidth - 1);
                map_cursor_.y = std::clamp(map_cursor_.y + stride * kDy[dir], 0, kMapHeight - 1);
            } else if (!repeat && b == A) {
                cx_ = map_cursor_.x;
                cy_ = map_cursor_.y;
                camera_ = centered_camera(cx_, cy_);
                overview_ = false;
                toast_until_ = 0;
            } else if (!repeat && b == B) {
                overview_ = false;
                toast_until_ = 0;
            }
            return;
        }
        if (!repeat && (b == B || (b == X && held_[Y]))) {
            map_cursor_ = {cx_, cy_};
            overview_ = true;
            toast("Y FINE  A ZOOM IN  B BACK", 2500);
            return;
        }
        if (dir >= 0) return move_cursor(dir);
        if (repeat && b != L1 && b != R1) return;
        switch (b) {
        case A:
            if (occupied(cx_, cy_)) open_edit();
            else open_op_popup(PickFor::Place);
            break;
        case X: rotate(); break;
        case L1:
        case R1: param_step(b == L1 ? -steps : steps); break;
        case L2: undo(); break;
        case R2:
            if (!v_.playing) toast("PRESS START TO PLAY FIRST");
            else mode_ = Mode::Aim;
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
        const int g = palette_group(pick_);
        const OpGroup& row = kGroups[g];
        const int col = pick_ - row.first;
        switch (b) {
        case Left: pick_ = row.first + (col + row.count - 1) % row.count; break;
        case Right: pick_ = row.first + (col + 1) % row.count; break;
        case Up:
        case Down: {
            // Keep the column where the next row is long enough.
            const OpGroup& next = kGroups[(g + (b == Up ? kGroupCount - 1 : 1)) % kGroupCount];
            pick_ = next.first + std::min(col, next.count - 1);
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
        const Cell old = [this] {
            std::lock_guard<std::mutex> lock(mutex_);
            return sim_.world().at(cx_, cy_); // as written, not as pulses left it
        }();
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
        if (info(old.op).has_param && in.has_param && old.op != Op::Control && op != Op::Control && old.op != Op::Paint && op != Op::Paint && old.op != Op::Sort && op != Op::Sort && old.param >= in.min && old.param <= in.max && old.param != in.def) {
            Edit p{Edit::Change};
            p.x = e.x;
            p.y = e.y;
            p.value = old.param - in.def;
            submit(p);
        }
    }

    // ---- Edit dialog (A on an occupied cell) ----
    // Every setting of the block, then the actions. MIDI picks a channel where
    // the built-in sound picks a track.
    std::vector<Setting> edit_settings() const { return edit_settings_of(cell()); }
    std::vector<Setting> edit_settings_of(const Cell& cl) const {
        std::vector<Setting> rows = settings(cl);
        if (plays_notes(cl.op)) {
            const Field hidden = midi_ ? Field::Track : Field::Value;
            rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Setting& s) { return s.field == hidden; }), rows.end());
        }
        return rows;
    }

    void open_edit() {
        dialog_ = Dialog::Edit;
        edit_row_ = 0;
        group_ = false;
    }

    void edit_press(int b, int steps, bool repeat) {
        const auto rows = edit_settings();
        const int count = static_cast<int>(rows.size()), n = count + kEditActions;
        edit_row_ = std::min(edit_row_, n - 1);
        const Setting* s = edit_row_ < count ? &rows[static_cast<size_t>(edit_row_)] : nullptr;
        const int action = edit_row_ - count;
        switch (b) {
        case Up: edit_row_ = (edit_row_ + n - 1) % n; group_ = false; return;
        case Down: edit_row_ = (edit_row_ + 1) % n; group_ = false; return;
        case B:
            if (!repeat) dialog_ = Dialog::None;
            return;
        case Left:
        case Right:
        case L1:
        case R1: {
            if (!s) return;
            if (b == Left || b == Right) group_ = false; // each D-pad step is its own undo
            const int delta = b == Left || b == L1 ? -steps : steps;
            if (is_knob(s->field)) {
                if (!repeat) edit_here(Edit::Listen, delta > 0 ? 1 : -1, Op::Empty, s->field);
            } else if (!s->wraps) {
                setting_step(s->field, delta);
            } else if (!repeat) {
                edit_here(Edit::Change, delta > 0 ? 1 : -1, Op::Empty, s->field);
            }
            return;
        }
        case X:
            if (repeat || !s) return;
            if (s->listens) edit_here(Edit::Listen, 1, Op::Empty, s->field);
            else toast(std::string(s->name) + " TAKES NO COLOR");
            return;
        case A:
            if (repeat) return;
            if (s) {
                if (is_knob(s->field)) edit_here(Edit::Listen, 1, Op::Empty, s->field);
                else if (s->wraps) edit_here(Edit::Change, 1, Op::Empty, s->field);
            } else if (action == kMove) {
                dialog_ = Dialog::None;
                gx_ = cx_;
                gy_ = cy_;
                mode_ = Mode::Move;
            } else if (action == kType) {
                open_op_popup(PickFor::ChangeType);
            } else {
                const std::string name = info(cell().op).name;
                dialog_ = Dialog::None;
                edit_here(Edit::Erase);
                toast("ERASED " + name + "  L2 UNDO");
            }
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
        case kMixMenu:
        case kSoundMenu:
        case kFxMenu:
            if (a) {
                mixer_page_ = static_cast<MixerPage>(menu_row_ - kMixMenu);
                dialog_ = Dialog::Mixer;
            }
            return;
        case kTempo: bpm += delta; break;
        case kGate: gate += delta * 10; break;
        case kRoot_: root = floor_mod(root + delta, 12); break;
        case kScale: scale = floor_mod(scale + delta, kScaleCount); break;
        case kNewPatch:
            if (a) {
                read_slots();
                match_patches(w);
                if (!patch_kept_ && !confirm(kNewPatch)) return;
                open_patch(World(kMapWidth, kMapHeight), "NEW PATCH  A ADDS A BLOCK");
            }
            return;
        case kPatches:
            if (a) {
                read_slots();
                match_patches(w);
                confirm_ = -1;
                patch_note_.clear();
                dialog_ = Dialog::Patches;
            }
            return;
        case kPanic:
            if (a) {
                player_.panic();
                reset_display_ = true;
                mode_ = Mode::Grid;
                dialog_ = Dialog::None;
                toast_locked("PANIC: NOTES OFF, PULSES CLEARED");
            }
            return;
        case kSettings:
            if (a) {
                settings_row_ = kTheme;
                dialog_ = Dialog::Settings;
            }
            return;
        case kExit:
            if (a && confirm(kExit)) quit_ = true;
            return;
        }
        if (delta) sim_.set_world_settings(bpm, gate, root, static_cast<Scale>(scale));
    }

    // ---- Patches (ADR 0006) ----
    struct Slot {
        enum State { Empty, Ready, Damaged } state = Empty;
        World world;
        std::string json;
    };

    void read_slots() {
        for (int i = 0; i < kSlotCount; ++i) {
            Slot s;
            std::string err;
            if (load_world(slot_path(world_path(), i), s.world, err)) {
                s.state = Slot::Ready;
                s.world = expand_map(std::move(s.world));
                s.json = world_to_json(s.world);
            } else if (!err.empty()) {
                s.state = Slot::Damaged;
                std::fprintf(stderr, "slot %d unreadable: %s\n", i + 1, err.c_str());
            }
            slots_[static_cast<size_t>(i)] = std::move(s);
        }
        demos_.clear();
        for (const Machine& m : machines_) {
            if (m.name == "stress") continue; // a benchmark, last in the list
            Slot s;
            s.state = Slot::Ready;
            s.world = expand_map(m.world);
            s.json = world_to_json(s.world);
            demos_.push_back(std::move(s));
        }
    }

    // Which slots and demos hold exactly the current patch. If none does,
    // loading would lose work, so it needs A twice.
    void match_patches(const World& w) {
        const std::string json = world_to_json(w);
        patch_kept_ = std::all_of(w.cells.begin(), w.cells.end(), [](const Cell& c) { return c.op == Op::Empty; });
        for (size_t i = 0; i < slots_.size(); ++i) {
            slot_current_[i] = slots_[i].state == Slot::Ready && slots_[i].json == json;
            patch_kept_ = patch_kept_ || slot_current_[i];
        }
        for (const Slot& d : demos_) patch_kept_ = patch_kept_ || d.json == json;
    }

    // Replaces the current patch and returns to the grid, stopped. The caller
    // holds the lock. Without `at`, the cursor goes to the first operator, or
    // the middle of an empty map.
    void open_patch(const World& w, const std::string& msg, const Machine* at = nullptr) {
        player_.panic();
        sim_ = Sim(w);
        camera_ = {};
        cursor_on_first_operator();
        if (at) cx_ = at->cx, cy_ = at->cy;
        follow_cursor();
        overview_ = false;
        reset_display_ = true;
        undo_.clear();
        mode_ = Mode::Grid;
        dialog_ = Dialog::None;
        confirm_ = -1;
        toast_locked(msg);
    }

    void patches_press(int b, bool repeat) {
        if (b == B || b == Menu) {
            if (!repeat) dialog_ = Dialog::MainMenu;
            confirm_ = -1;
            return;
        }
        const int count = demo_page_ ? static_cast<int>(demos_.size()) : kSlotCount;
        int& pick = demo_page_ ? demo_pick_ : slot_pick_;
        if (b == L1 || b == R1 || dir_of(b) >= 0) {
            if (b == L1 || b == R1) {
                if (!repeat) demo_page_ = !demo_page_;
            } else if (b == Left || b == Right) {
                pick = floor_mod(pick + (b == Left ? -1 : 1), count);
            } else {
                const int next = pick + (b == Up ? -kPatchCols : kPatchCols);
                if (next >= 0 && next / kPatchCols <= (count - 1) / kPatchCols) pick = std::min(next, count - 1);
            }
            confirm_ = -1;
            patch_note_.clear();
            return;
        }
        if (repeat) return;
        const size_t i = static_cast<size_t>(pick);
        const std::string name = demo_page_ ? machines_[i].name : "SLOT " + std::to_string(pick + 1);
        const Slot& slot = demo_page_ ? demos_[i] : slots_[i];
        patch_note_.clear();
        if (b == A) {
            if (slot.state != Slot::Ready) {
                patch_note_ = name + (slot.state == Slot::Empty ? " IS EMPTY" : " IS UNREADABLE");
                confirm_ = -1;
                return;
            }
            if (!patch_kept_ && !confirm(kConfirmLoad)) return;
            std::lock_guard<std::mutex> lock(mutex_);
            open_patch(slot.world, name + " LOADED  START PLAY", demo_page_ ? &machines_[i] : nullptr);
        } else if (b == X && !demo_page_) {
            if (slot.state != Slot::Empty && !slot_current_[i] && !confirm(kConfirmSave)) return;
            confirm_ = -1;
            World w;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                w = sim_.world();
            }
            std::string err; // written outside the lock: the timing thread must not wait for the card
            if (!save_world(slot_path(world_path(), pick), w, err)) {
                std::fprintf(stderr, "slot %d save failed: %s\n", pick + 1, err.c_str());
                patch_note_ = "SAVE FAILED: PATCH NOT STORED";
                return;
            }
            read_slots();
            match_patches(w);
            patch_note_ = "SAVED TO " + name;
        } else if (b == Y && !demo_page_ && slot.state != Slot::Empty) {
            if (!confirm(kConfirmErase)) return;
            const bool erased = std::remove(slot_path(world_path(), pick).c_str()) == 0;
            read_slots();
            World w;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                w = sim_.world();
            }
            match_patches(w);
            patch_note_ = erased ? name + " ERASED" : "ERASE FAILED";
        } else {
            confirm_ = -1;
        }
    }

    void settings_press(int b, bool repeat) {
        if (b == B || b == Menu) {
            if (!repeat) dialog_ = Dialog::MainMenu;
            return;
        }
        if (b == Up || b == Down) {
            settings_row_ = floor_mod(settings_row_ + (b == Up ? -1 : 1), kSettingsRows);
            return;
        }
        const int delta = b == Left || b == L1 ? -1 : b == Right || b == R1 ? 1 : 0;
        const bool a = b == A && !repeat;
        if (settings_row_ == kTheme && ((delta && !repeat) || a)) {
            theme_ = floor_mod(theme_ + (delta < 0 ? -1 : 1), kPaletteCount);
            save_config();
        } else if (settings_row_ == kInfo && (a || (delta && !repeat))) {
            strip_ = !strip_;
        } else if (settings_row_ == kControls && a) {
            dialog_ = Dialog::Controls;
        }
    }

    // One scheme on every page (ADR 0005 §5): L1/R1 change page, L2/R2 the
    // element (the part on MIX and SOUND, the setting on FX), Up/Down the row
    // and Left/Right the value. A mutes and X solos the selected part.
    void mixer_press(int b, bool repeat) {
        if (b == B || b == Menu) {
            if (!repeat) dialog_ = Dialog::MainMenu;
            return;
        }
        if (b == L1 || b == R1) {
            if (!repeat) mixer_page_ = static_cast<MixerPage>(floor_mod(mixer_page_ + (b == L1 ? -1 : 1), kMixerPages));
            return;
        }
        const bool fx = mixer_page_ == kFxPage;
        if ((b == L2 || b == R2) && !fx) {
            mixer_part_ = static_cast<Part>(floor_mod(mixer_part_ + (b == L2 ? -1 : 1), kPartCount));
            return;
        }
        constexpr int row_counts[] = {kMixRows, kSoundRows, kFxRows};
        int& row = mixer_rows_[mixer_page_];
        if (b == Up || b == Down || b == L2 || b == R2) {
            row = floor_mod(row + (b == Up || b == L2 ? -1 : 1), row_counts[mixer_page_]);
            return;
        }
        const int sign = b == Left ? -1 : b == Right ? 1 : 0;
        std::lock_guard<std::mutex> lock(mutex_);
        SoundSettings sound = sim_.world().sound;
        if (!fx && (b == A || b == X)) {
            if (repeat) return;
            if (b == A) sound.parts[mixer_part_].mute ^= 1;
            else sound.solo = static_cast<int8_t>(sound.solo == mixer_part_ ? -1 : mixer_part_);
            sim_.set_sound(sound);
            return;
        }
        if (!sign) return;
        // One press is one character of the 0-Z scale.
        const auto adjust = [sign](uint8_t& value) { value = static_cast<uint8_t>(step_percent(value, sign)); };
        const auto turn = [&](int target) {
            const int now = player_.control_value(target);
            player_.edit_control(target, step_percent(now, sign) - now);
        };
        if (mixer_page_ == kMixPage) {
            turn(part_control(mixer_part_, kMixControls[row]));
            return;
        }
        if (mixer_page_ == kSoundPage) {
            PartSettings& part = sound.parts[mixer_part_];
            if (is_macro(row)) {
                turn(part_control(mixer_part_, kSoundControls[row - kHarmo]));
                return;
            }
            if (row == kDecay) adjust(part.decay);
            else if (!repeat) change_engine(part, floor_mod(part.engine + sign, kEngineCount));
            sim_.set_sound(sound);
            return;
        }
        if (row == kDelayMode) {
            if (repeat) return;
            sound.delay_mode = static_cast<DelayMode>(floor_mod(static_cast<int>(sound.delay_mode) + sign, kDelayModeCount));
            sim_.set_sound(sound);
        } else if (row == kOutput) {
            adjust(sound.master);
            sim_.set_sound(sound);
        } else if (row - kFirstFxTarget == DelayTime) {
            const int now = player_.control_value(DelayTime);
            const int next = std::clamp(delay_division(now) + sign, 0, kDelayDivisionCount - 1);
            player_.edit_control(DelayTime, delay_division_value(next) - now);
        } else {
            turn(row - kFirstFxTarget);
        }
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
    const CellView& rt() const { return v_.rt[detail_index(cx_, cy_)]; }
    bool occupied(int x, int y) const { return v_.world.at(x, y).op != Op::Empty; }

    static SDL_Point centered_camera(int x, int y) {
        return {std::clamp(x - kViewWidth / 2, 0, kMapWidth - kViewWidth),
                std::clamp(y - kViewHeight / 2, 0, kMapHeight - kViewHeight)};
    }

    void follow_cursor() {
        camera_.x = std::clamp(camera_.x, cx_ - kViewWidth + 1, cx_);
        camera_.y = std::clamp(camera_.y, cy_ - kViewHeight + 1, cy_);
    }

    bool in_detail(int x, int y) const {
        return x >= camera_.x && x < camera_.x + kViewWidth && y >= camera_.y && y < camera_.y + kViewHeight;
    }

    size_t detail_index(int x, int y) const {
        return static_cast<size_t>((y - camera_.y) * kViewWidth + x - camera_.x);
    }

    int detail_x(int x) const { return (x - camera_.x) * kCell; }
    int detail_y(int y) const { return (y - camera_.y) * kCell; }

    // Plain step, or with Y held, jump to the next beat line (every 4 cells).
    void move_cursor(int dir) {
        const int oldx = cx_, oldy = cy_;
        if (held_[Y]) {
            auto jump = [](int v, int d) { return d > 0 ? (v / kBeat + 1) * kBeat : (v % kBeat ? v - v % kBeat : v - kBeat); };
            if (kDx[dir]) cx_ = jump(cx_, kDx[dir]);
            if (kDy[dir]) cy_ = jump(cy_, kDy[dir]);
        } else {
            cx_ += kDx[dir];
            cy_ += kDy[dir];
        }
        cx_ = std::clamp(cx_, 0, kMapWidth - 1);
        cy_ = std::clamp(cy_, 0, kMapHeight - 1);
        follow_cursor();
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
            if (!midi_ && !silent_ && !audio_.ready() && !audio_.open()) {
                player_.pause("Audio unavailable: press START to retry");
                return;
            }
            player_.play(now_ns());
            toast_locked("Play");
        }
    }

    void stop_playback() {
        std::lock_guard<std::mutex> lock(mutex_);
        player_.reset();
        reset_display_ = true;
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

    void edit_here(Edit::Kind kind, int32_t value = 0, Op op = Op::Empty, Field field = Field::Value) {
        if (kind == Edit::Erase && !occupied(cx_, cy_)) return;
        if (kind == Edit::Place && occupied(cx_, cy_)) return;
        remember(cx_, cy_);
        Edit e{kind};
        e.x = static_cast<int16_t>(cx_);
        e.y = static_cast<int16_t>(cy_);
        e.value = value;
        e.op = op;
        e.field = field;
        submit(e);
    }

    void rotate() {
        if (!occupied(cx_, cy_)) return;
        if (plays_notes(cell().op)) {
            toast(std::string(info(cell().op).name) + " ACCEPTS ALL SIDES");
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
        setting_step(plays_notes(op) && !midi_ ? Field::Track : Field::Value, delta);
        if (show) value_toast_ = now_ns() + 1200 * kMs;
    }

    void setting_step(Field field, int delta) {
        if (!group_) remember(cx_, cy_); // one undo per press-and-hold
        group_ = true;
        Edit e{Edit::Change};
        e.x = static_cast<int16_t>(cx_);
        e.y = static_cast<int16_t>(cy_);
        e.field = field;
        e.value = delta;
        submit(e);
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
        e.pulse = Signal(aim_value_);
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
        const int volume = device_volume_.update(now / kMs, held_[Menu] || held_[Select] || held_[Start]);
        c.color(t.background);
        SDL_RenderClear(c.r_);
        if (overview_) draw_overview(c, now);
        else {
            draw_detail(c, now);
            if (strip_) draw_strip(c);
        }
        draw_message(c, now);
        switch (dialog_) {
        case Dialog::OpPopup: draw_op_popup(c); break;
        case Dialog::Edit: draw_edit(c); break;
        case Dialog::MainMenu:
        case Dialog::Mixer:
        case Dialog::Patches:
        case Dialog::Settings:
        case Dialog::Controls:
            c.color(t.background, 153);
            c.fill(0, 0, kW, kH);
            if (dialog_ == Dialog::MainMenu) draw_menu(c);
            else if (dialog_ == Dialog::Mixer) draw_mixer(c);
            else if (dialog_ == Dialog::Patches) draw_patches(c);
            else if (dialog_ == Dialog::Settings) draw_settings(c);
            else draw_controls(c);
            break;
        case Dialog::None: break;
        }
        if (volume >= 0) draw_volume(c, volume);
    }

    void draw_volume(Canvas& c, int percent) {
        const Palette& t = th();
        constexpr int w = 320, h = 84, x = (kW - w) / 2, y = 16, bar = w - 48;
        c.color(t.b_low);
        c.fill(x, y, w, h);
        c.color(t.f_high);
        c.frame(x, y, w, h, 3);
        c.text_center(kW / 2, y + 14, "VOLUME " + std::to_string(percent) + "%", kBody);
        c.color(t.b_med);
        c.fill(x + 24, y + 56, bar, 12);
        c.color(t.f_high);
        c.fill(x + 24, y + 56, bar * percent / 100, 12);
    }

    void draw_overview(Canvas& c, int64_t now) {
        const Palette& t = th();
        const World& w = v_.world;
        c.color(t.f_low);
        for (int y = 0; y < w.height; y += kBeat)
            for (int x = 0; x < w.width; x += kBeat)
                c.fill(x * kMapCell + 7, y * kMapCell + 7, 2, 2);

        for (int y = 0; y < w.height; ++y) {
            for (int x = 0; x < w.width; ++x) {
                const Op op = w.at(x, y).op;
                if (op == Op::Empty) continue;
                const size_t i = static_cast<size_t>(y * w.width + x);
                c.color(t.f_high);
                const int center_x = x * kMapCell + kMapCell / 2, center_y = y * kMapCell + kMapCell / 2;
                if (now < note_until_[i]) c.fill(center_x - 6, center_y - 6, 12, 12);
                else if (plays_notes(op) || op == Op::Control) c.frame(center_x - 4, center_y - 4, 8, 8, 2);
                else c.fill(center_x - 2, center_y - 2, 4, 4);
            }
        }
        for (const Pulse& p : v_.pulses)
            c.pulse(p.x * kMapCell + 3, p.y * kMapCell + 3, 10, p.signal, pulse_hue(t, p.signal.color), t.background);

        const SDL_Point target = centered_camera(map_cursor_.x, map_cursor_.y);
        c.color(t.f_high, 170);
        c.frame(target.x * kMapCell, target.y * kMapCell, kViewWidth * kMapCell, kViewHeight * kMapCell, 2);
        c.color(t.f_high);
        c.frame(map_cursor_.x * kMapCell + 1, map_cursor_.y * kMapCell + 1, kMapCell - 2, kMapCell - 2, 2);
    }

    void draw_detail(Canvas& c, int64_t now) {
        const Palette& t = th();
        const World& w = v_.world;
        const std::vector<Route> routes = visible_routes();
        std::array<bool, kViewWidth * kViewHeight> routed{};
        for (const Route& route : routes) {
            for (int i = 0; i < route.cells; ++i) {
                const int x = route.x + kDx[route.dir] * i, y = route.y + kDy[route.dir] * i;
                if (in_detail(x, y)) routed[detail_index(x, y)] = true;
            }
        }
        c.color(t.f_low);
        for (int y = camera_.y; y < camera_.y + kViewHeight; ++y) {
            for (int x = camera_.x; x < camera_.x + kViewWidth; ++x) {
                const size_t i = static_cast<size_t>(y * w.width + x);
                if (w.at(x, y).op != Op::Empty || recent(i) || routed[detail_index(x, y)]) continue;
                const int mx = detail_x(x) + kCell / 2, my = detail_y(y) + kCell / 2;
                if (x % kBeat == 0 && y % kBeat == 0) {
                    c.fill(mx - 7, my - 1, 14, 3);
                    c.fill(mx - 1, my - 7, 3, 14);
                } else {
                    c.fill(mx - 2, my - 2, 4, 4);
                }
            }
        }
        draw_routes(c, routes);
        draw_pulses(c);
        for (int y = camera_.y; y < camera_.y + kViewHeight; ++y)
            for (int x = camera_.x; x < camera_.x + kViewWidth; ++x) draw_cell(c, x, y, now);
        draw_cursor(c, now);
        if (mode_ != Mode::Grid) {
            c.color(t.f_high);
            c.frame(0, 0, kW, kH, 6);
        }
    }

    // Cells a pulse held this tick or the previous tick (pulse or trail).
    bool recent(size_t i) const { return i < stamp_.size() && stamp_[i] != UINT64_MAX && v_.tick - stamp_[i] <= 1; }

    // A pulse fills its cell. One dithered cell fades away behind it.
    void draw_pulses(Canvas& c) {
        const Palette& t = th();
        const World& w = v_.world;
        static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
        for (int y = camera_.y; y < camera_.y + kViewHeight; ++y) {
            for (int x = camera_.x; x < camera_.x + kViewWidth; ++x) {
                const size_t i = static_cast<size_t>(y * w.width + x);
                if (!recent(i) || w.cells[i].op != Op::Empty) continue;
                const int sx = detail_x(x), sy = detail_y(y);
                const Signal& s = trail_signal_[i];
                if (v_.tick == stamp_[i]) {
                    c.pulse(sx, sy, kCell, s, pulse_hue(t, s.color), t.background);
                    continue;
                }
                c.color(pulse_hue(t, s.color));
                const int dir = trail_dir_[i];
                const bool horizontal = dir == E || dir == W;
                for (int py = 0; py < kCell / 4; ++py) {
                    for (int px = 0; px < kCell / 4; ++px) {
                        const int along = dir == E ? px : dir == W ? 15 - px : dir == S ? py : 15 - py;
                        const int across = std::abs((horizontal ? py : px) * 4 + 2 - kCell / 2);
                        const int level = (3 + along * 6 / 15) * std::max(0, 18 - across) / 18;
                        if (bayer[(py % 4) * 4 + px % 4] < level) c.fill(sx + px * 4, sy + py * 4, 4, 4);
                    }
                }
            }
        }
        for (const Pulse& p : v_.pulses) {
            if (!in_detail(p.x, p.y) || w.at(p.x, p.y).op != Op::Empty) continue;
            const int x = detail_x(p.x) + kCell / 2, y = detail_y(p.y) + kCell / 2;
            // Pulses crossing on one cell: the one drawn is the last stamped.
            const Signal& s = p.signal;
            if (!(s == trail_signal_[static_cast<size_t>(p.y * w.width + p.x)])) continue;
            c.color(s.trig ? ink_on(pulse_hue(t, s.color)) : t.f_high);
            c.text_center(x, y - 21, digit_text(s.value), 6);
        }
    }

    std::string cell_label(const Cell& cl, const CellView& r) const {
        static const char* short_part[kPartCount] = {"T1", "T2", "T3", "T4"};
        switch (cl.op) {
        case Op::Empty:
        case Op::Turn: return "";
        case Op::Fork: return cl.param ? "L" : "R";
        case Op::Note: return midi_ ? std::to_string(cl.param) : short_part[cl.part];
        case Op::Control: return r.has_input ? digit_text(r.last_input.value) : "SET";
        case Op::Count: return digit_text(r.counter);
        case Op::Meet: {
            static const char* mark[kMeetModeCount] = {"+", ">", "<", "-"};
            return mark[std::clamp<int>(cl.param, 0, kMeetModeCount - 1)];
        }
        case Op::Switch: return cl.param ? "BR" : "FWD";
        default: return digit_text(cl.param);
        }
    }

    // What an icon's core shows: the color a block gives or sorts, hollow when
    // its pulses leave silent.
    static bool has_core(Op op) { return gives_color(op) || op == Op::Sort; }
    Signal core(const Cell& cl, size_t i) const {
        const bool trig = cl.op == Op::Source ? cl.emit.trig : cl.op != Op::Paint || cl.fill != MakeSilent;
        return Signal(0, cl.op == Op::Sort ? static_cast<Color>(cl.param) : given_color(cl.op, cl, v_.counters[i]), trig);
    }

    void draw_cell(Canvas& c, int x, int y, int64_t now) {
        const Palette& t = th();
        const World& w = v_.world;
        const size_t i = static_cast<size_t>(y * w.width + x);
        const Cell& cl = w.cells[i];
        if (cl.op == Op::Empty) return;
        const CellView& r = v_.rt[detail_index(x, y)];
        const int px = detail_x(x), py = detail_y(y);
        // A note that plays, or a CONTROL that moved a knob, lights up inverted.
        const bool control = now < ctrl_until_[i];
        const bool lit = now < note_until_[i] || (control && cl.op == Op::Control);
        if (lit) {
            c.color(t.f_high);
            c.fill(px, py, kCell, kCell);
        }
        c.color(lit ? t.background : t.f_high);
        // A number that was just changed from a side shows for a moment.
        const bool changed = control && info(cl.op).modulatable && cl.op != Op::Switch && cl.op != Op::Paint && cl.op != Op::Sort;
        const bool values = changed || (held_[Y] && cl.op != Op::Turn && cl.op != Op::Paint && cl.op != Op::Sort);
        if (values) {
            const std::string label = changed ? digit_text(cl.param) : cell_label(cl, r);
            const int scale = value_scale(label.size());
            c.text_center(px + kCell / 2, py + (kCell - 7 * scale) / 2, label, scale);
        } else {
            c.operator_icon(px, py, cl.op, cl.mount, icon_variant(cl));
        }
        if (has_core(cl.op) && !values) c.pulse_core(px, py, cl.op, core(cl, i), pulse_hue(t, core(cl, i).color), t.background);
        if (held_[Y]) draw_listens(c, cl, px + kCell / 2, py + kCell - 9, lit ? t.f_high : t.background);
        // Notches: the sides where any pulse changes this block's number.
        // Only where something is connected, and on the selected block.
        if (!info(cl.op).modulatable) return;
        const bool selected = x == cx_ && y == cy_ && mode_ == Mode::Grid;
        c.color(t.f_high);
        for (int side = 0; side < 4; ++side)
            if (value_port(cl, side) && (selected || connected(x, y, side)))
                for (int across : {14, 40}) route_rect(c, x, y, opposite(side), -7, selected ? 7 : 12, across, 10);
    }

    // A small mark for each color the block listens to, centred on `x`.
    void draw_listens(Canvas& c, const Cell& cl, int x, int y, Rgb behind) {
        std::array<bool, kColorCount> used{};
        int count = 0;
        for (const Setting& s : edit_settings_of(cl))
            if (const int color = cl.color(s.field); color >= 0 && !used[static_cast<size_t>(color)]) used[static_cast<size_t>(color)] = true, ++count;
        if (!count) return;
        x -= count * 5;
        c.color(behind);
        c.fill(x - 1, y - 1, count * 10 + 2, 10);
        for (int k = 0; k < kColorCount; ++k) {
            if (!used[static_cast<size_t>(k)]) continue;
            c.color(pulse_hue(th(), static_cast<Color>(k)));
            c.fill(x + 1, y, 8, 8);
            x += 10;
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

    // Headings an operator sends pulses in. A pulse passed by NOTE
    // keeps the heading it arrived with, so they have none of their own.
    static std::array<int, 2> out_dirs(const Cell& cl) {
        return {plays_notes(cl.op) ? -1 : cl.mount, branches(cl.op) ? branch_heading(cl) : -1};
    }

    // The first operator from (x, y) in direction `dir` that stops or handles
    // a pulse: notes that pass pulses on are walked through. False at the edge.
    bool next_operator(int& x, int& y, int dir) const {
        const World& w = v_.world;
        do {
            x += kDx[dir];
            y += kDy[dir];
            if (!w.in(x, y)) return false;
        } while (w.at(x, y).op == Op::Empty || (plays_notes(w.at(x, y).op) && w.at(x, y).option == 0));
        return true;
    }

    // Whether another block sends pulses into this side.
    bool connected(int x, int y, int side) const {
        if (!next_operator(x, y, side)) return false;
        const auto dirs = out_dirs(v_.world.at(x, y));
        return dirs[0] == opposite(side) || dirs[1] == opposite(side);
    }

    // SORT sends its own color aside and everything else on.
    uint8_t leaving(const std::vector<uint8_t>& flow, size_t i, int dir) const {
        const Cell& cl = v_.world.cells[i];
        return cl.op == Op::Sort && dir == branch_heading(cl) ? static_cast<uint8_t>(cl.param) : flow[i];
    }

    // The color leaving each operator, followed from the painters through
    // the data inputs. Where two colors meet, the first one found is used.
    std::vector<uint8_t> flow_colors() const {
        const World& w = v_.world;
        constexpr uint8_t kNone = 255;
        std::vector<uint8_t> flow(w.cells.size(), kNone);
        std::vector<int> open;
        for (size_t i = 0; i < w.cells.size(); ++i) {
            if (!gives_color(w.cells[i].op)) continue;
            flow[i] = static_cast<uint8_t>(core(w.cells[i], i).color);
            open.push_back(static_cast<int>(i));
        }
        for (size_t k = 0; k < open.size(); ++k) {
            const size_t from = static_cast<size_t>(open[k]);
            for (int d : out_dirs(w.cells[from])) {
                int x = open[k] % w.width, y = open[k] / w.width;
                if (d < 0 || !next_operator(x, y, d)) continue;
                const size_t to = static_cast<size_t>(y * w.width + x);
                if (flow[to] != kNone || landing(w.cells[to], d) != Landing::Data) continue;
                flow[to] = leaving(flow, from, d);
                open.push_back(static_cast<int>(to));
            }
        }
        for (uint8_t& f : flow)
            if (f == kNone) f = static_cast<uint8_t>(Color::Green);
        return flow;
    }

    void routes_from(int x, int y, std::vector<Route>& out) const {
        const World& w = v_.world;
        const Cell& cl = w.at(x, y);
        for (int d : out_dirs(cl)) {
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
            for (int y = 0; y < w.height; ++y) {
                const bool visible_row = y >= camera_.y && y < camera_.y + kViewHeight;
                const int left = visible_row ? 0 : camera_.x;
                const int right = visible_row ? w.width : camera_.x + kViewWidth;
                for (int x = left; x < right; ++x)
                    if (w.at(x, y).op != Op::Empty) routes_from(x, y, out);
            }
        } else if (w.in(cx_, cy_) && w.at(cx_, cy_).op != Op::Empty) {
            routes_from(cx_, cy_, out);
        }
        return out;
    }

    // Rect in cell (x, y) given along the heading `dir` (from the edge the
    // route enters) and across it (from its left side), in px.
    void route_rect(Canvas& c, int x, int y, int dir, int along, int len, int across, int width) {
        const int px = detail_x(x), py = detail_y(y);
        switch (dir) {
        case N: c.fill(px + across, py + kCell - along - len, width, len); break;
        case E: c.fill(px + along, py + across, len, width); break;
        case S: c.fill(px + kCell - across - width, py + along, width, len); break;
        case W: c.fill(px + kCell - along - len, py + kCell - across - width, len, width); break;
        }
    }

    static bool listens_to(const Cell& cl, uint8_t color) {
        return std::find(cl.listen.begin(), cl.listen.end(), static_cast<int8_t>(color)) != cl.listen.end();
    }

    void draw_routes(Canvas& c, const std::vector<Route>& routes) {
        const Palette& t = th();
        if (routes.empty()) return;
        const std::vector<uint8_t> flow = flow_colors();
        for (const Route& r : routes) {
            // Routes that feed nothing are dimmer than real connections.
            const size_t from = static_cast<size_t>((r.y - kDy[r.dir]) * v_.world.width + r.x - kDx[r.dir]);
            const bool feeds = r.end == Landing::Data || r.end == Landing::Value ||
                               (r.end == Landing::Lost && listens_to(v_.world.at(r.x + kDx[r.dir] * r.cells, r.y + kDy[r.dir] * r.cells), leaving(flow, from, r.dir)));
            c.color(feeds ? pulse_hue(t, static_cast<Color>(leaving(flow, from, r.dir))) : t.f_low);
            for (int i = 0; i < r.cells; ++i) {
                const int x = r.x + kDx[r.dir] * i, y = r.y + kDy[r.dir] * i;
                if (!in_detail(x, y)) continue;
                const bool last = i == r.cells - 1 && r.end != Landing::Edge;
                // 4 px dots on the grid dots' centre line, one through each cell centre.
                for (int along = 6; along < kCell; along += 8) {
                    if (last && along > 46) break; // room for the plug
                    route_rect(c, x, y, r.dir, along, 4, 30, 4);
                }
            }
            if (!feeds) continue;
            // The plug straddles the target's edge, 4 px clear of both icons.
            // A value input has its notches instead (draw_cell).
            if (r.end != Landing::Data) continue;
            const int tx = r.x + kDx[r.dir] * r.cells, ty = r.y + kDy[r.dir] * r.cells;
            if (!in_detail(tx, ty) && !in_detail(tx - kDx[r.dir], ty - kDy[r.dir])) continue;
            c.color(t.f_high);
            route_rect(c, tx, ty, r.dir, -4, 8, 20, 24);
        }
    }

    void draw_cursor(Canvas& c, int64_t now) {
        const Palette& t = th();
        const int px = detail_x(cx_), py = detail_y(cy_);
        if (mode_ == Mode::Move) {
            // Source stays outlined; a ghost of the operator follows the cursor.
            c.color(t.f_high);
            if (in_detail(gx_, gy_)) c.frame(detail_x(gx_) + 4, detail_y(gy_) + 4, kCell - 8, kCell - 8, 3);
            if (!occupied(cx_, cy_)) {
                c.color(t.f_low);
                const Cell& picked = v_.world.at(gx_, gy_);
                c.operator_icon(px, py, picked.op, picked.mount, icon_variant(picked));
            }
        }
        c.color(t.f_high);
        c.frame(px - 2, py - 2, kCell + 4, kCell + 4, 4);
        c.color(t.background);
        c.frame(px + 2, py + 2, kCell - 4, kCell - 4, 2);
        if (mode_ == Mode::Grid && occupied(cx_, cy_)) draw_listens(c, cell(), px + kCell / 2, py + kCell + 7, t.background);
        if (mode_ == Mode::Aim) {
            const bool flash = now < flash_until_;
            for (int d = 0; d < 4; ++d) {
                const int ax = px + 16 + kDx[d] * 52, ay = py + 16 + kDy[d] * 52;
                c.color(t.background);
                c.fill(ax - 2, ay - 2, 36, 36);
                c.color(flash && d == flash_dir_ ? t.f_med : t.f_high);
                c.bitmap(ax, ay, kArrow, 8, 4, N, d);
            }
        }
    }

    // The info strip flips to the top when the cursor is near the bottom.
    bool overlays_top() const { return cy_ - camera_.y >= 8; }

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
        if (midi_) line1 += v_.output_ready ? "  MIDI OK" : v_.output_failed ? "  MIDI FAIL" : "  MIDI WAIT";
        else if (silent_) line1 += "  SILENT";
        else line1 += v_.output_ready ? "  AUDIO" : "  AUDIO FAIL";
        if (v_.dropped_pulses || v_.dropped_notes || v_.misses)
            line1 += "  DROP " + std::to_string(v_.dropped_pulses + v_.dropped_notes + v_.misses);
        if (!v_.fault.empty()) line1 = v_.fault;
        c.color(!v_.fault.empty() || v_.output_failed ? t.red : t.f_high);
        c.text(16, y + 16, line1.substr(0, 41), kBody);
        c.color(t.f_high);
        c.text(16, y + 56, inspector().substr(0, 41), kBody);
    }

    std::string inspector() const {
        const Cell& cl = cell();
        const CellView& r = rt();
        if (cl.op == Op::Empty) return std::string("EMPTY  A PLACES ") + info(kPalette[current_]).name;
        std::string s = info(cl.op).name;
        if (cl.op == Op::Turn || cl.op == Op::Meet) s += std::string(" OUT ") + kDirName[cl.mount];
        if (plays_notes(cl.op)) {
            s += " " + note_name(pitch(cl.pitch, v_.world.root, v_.world.scale, cl.octave));
            s += midi_ ? " CH" + std::to_string(cl.param) : std::string(" ") + part_name(cl.part) + " " + engine_name(v_.world.sound.parts[cl.part].engine);
            for (Field f : {Field::Timbre, Field::Morph, Field::Harmo, Field::Decay, Field::Filter})
                if (const int v = get(cl, f); v >= 0) s += std::string(" ") + find_setting(cl, f)->name[0] + digit(v);
            return s;
        }
        for (const Setting& setting : settings(cl)) {
            if (is_knob(setting.field) || (setting.field == Field::Side && !cl.nudge)) continue;
            s += std::string(" ") + setting.name + " " + setting_text(cl, setting.field, get(cl, setting.field));
            if (setting.field == Field::Value && r.param != cl.param) s += " WAS " + setting_text(cl, setting.field, r.param);
        }
        if (cl.op == Op::Count || cl.op == Op::Drunk || cl.op == Op::Beat) s += " AT " + digit_text(r.counter);
        if (cl.op == Op::Every) s += " HIT " + std::to_string(r.hits);
        if (cl.op == Op::Delay) s += " HOLD " + std::to_string(r.held_count);
        if (r.has_input) s += " IN " + digit_text(r.last_input.value);
        return s;
    }

    std::string value_text() const {
        const Cell& cl = cell();
        if (cl.op == Op::Turn) return std::string("Turn ") + kDirName[cl.mount];
        std::string name = info(cl.op).name;
        for (size_t i = 1; i < name.size(); ++i)
            if (name[i] >= 'A' && name[i] <= 'Z') name[i] += 'a' - 'A';
        const Field f = plays_notes(cl.op) && !midi_ ? Field::Track : Field::Value;
        return name + " " + shown_text(cl, f);
    }

    // A setting's value; a track also says what it sounds like.
    std::string shown_text(const Cell& cl, Field f) const {
        const std::string text = setting_text(cl, f, get(cl, f));
        return f == Field::Track ? text + " " + engine_name(v_.world.sound.parts[cl.part].engine) : text;
    }

    void draw_message(Canvas& c, int64_t now) {
        if (dialog_ != Dialog::None) return;
        const Palette& t = th();
        std::string msg;
        int scale = kBody;
        bool alert = false;
        if (!overview_ && now < value_toast_ && occupied(cx_, cy_)) {
            msg = value_text();
            scale = kTitle;
        } else if (now < toast_until_) {
            msg = toast_;
            if (msg == "Play" || msg == "Pause" || msg == "Stop") scale = kTitle;
        } else if (mode_ == Mode::Move) {
            msg = "MOVE  A DROP  B CANCEL";
        } else if (mode_ == Mode::Aim) {
            msg = "AIM " + digit_text(aim_value_) + "  L1 R1 VALUE  B DONE";
        } else if (!v_.fault.empty() || v_.output_failed) {
            // Faults stay up until resolved, on red.
            msg = "! " + (v_.fault.empty() ? std::string(midi_ ? "MIDI FAILED" : "AUDIO FAILED") : v_.fault);
            alert = true;
        }
        if (msg.empty()) return;
        msg = msg.substr(0, scale == kTitle ? 26 : 40);
        const int tw = Canvas::width(msg, scale), h = 7 * scale + 32, w = tw + 48;
        const int x = (kW - w) / 2;
        const int strip = !overview_ && strip_ && !overlays_top() ? 96 : 0;
        const int y = kH - strip - h - 20;
        c.color(alert ? t.red : t.b_high);
        c.fill(x, y, w, h);
        c.color(t.f_inv);
        c.text(x + 24, y + 16, msg, scale);
    }

    // ---- Popups and dialogs ----
    // Box beside the cursor (right, else left), vertically centred on it and
    // clamped to the screen; never covers the cursor cell.
    void popup_box(Canvas& c, int w, int h) {
        const Palette& t = th();
        const int right = detail_x(cx_ + 1) + 12, left = detail_x(cx_) - 12 - w;
        box_x_ = right + w <= kW - 8 ? right : std::max(8, left);
        box_y_ = std::min(kH - 8 - h, std::max(8, detail_y(cy_) + kCell / 2 - h / 2));
        box_w_ = w;
        c.color(t.f_high);
        c.fill(box_x_ - 4, box_y_ - 4, w + 8, h + 8);
        c.color(t.b_low);
        c.fill(box_x_, box_y_, w, h);
    }

    // One 64 px row: label left, value right; selected row is inverted.
    void row(Canvas& c, int y, bool sel, const std::string& label, const std::string& value, bool adjustable, int h = kRow) {
        const Palette& t = th();
        if (sel) {
            c.color(t.b_high);
            c.fill(box_x_ + 8, y, box_w_ - 16, h);
        }
        c.color(sel ? t.f_inv : t.f_high);
        c.text(box_x_ + 24, y + (h - 28) / 2, label, kBody);
        std::string v = value;
        if (adjustable && sel) v = "< " + v + " >";
        c.text(box_x_ + box_w_ - 24 - Canvas::width(v, kBody), y + (h - 28) / 2, v, kBody);
    }

    void draw_op_popup(Canvas& c) {
        const Palette& t = th();
        constexpr int tile = 72, label = 16 + 6 * 5 * kBody + 8; // margin, 5 characters, gap
        const int picked = palette_group(pick_);
        popup_box(c, label + kPaletteCols * tile + 8, kGroupCount * tile + 16 + 2 * 48 + 8);
        for (int g = 0; g < kGroupCount; ++g) {
            const int ty = box_y_ + 8 + g * tile;
            c.color(g == picked ? t.f_med : t.f_high);
            c.text(box_x_ + 16, ty + (tile - 7 * kBody) / 2, kGroups[g].name, kBody);
            for (int k = 0; k < kGroups[g].count; ++k) {
                const int i = kGroups[g].first + k;
                const int tx = box_x_ + label + k * tile;
                const bool sel = i == pick_;
                c.color(sel ? t.b_high : t.b_med);
                if (sel) c.rounded(tx + 2, ty + 2, tile - 4, tile - 4);
                else c.frame(tx + 2, ty + 2, tile - 4, tile - 4, 2);
                c.color(sel ? t.f_inv : t.f_high);
                c.operator_icon(tx + 4, ty + 4, kPalette[i], E);
            }
        }
        const int text_y = box_y_ + kGroupCount * tile + 24;
        c.color(t.f_high);
        c.text_center(box_x_ + box_w_ / 2, text_y, info(kPalette[pick_]).name, kBody);
        c.color(t.f_med);
        c.text_center(box_x_ + box_w_ / 2, text_y + 48, op_hint(kPalette[pick_]), kBody);
    }

    void draw_edit(Canvas& c) {
        const Cell& cl = cell();
        const auto rows = edit_settings();
        const int count = static_cast<int>(rows.size());
        const int h = std::min(48, (kH - 16 - 64 - 28) / (count + kEditActions));
        popup_box(c, 512, 64 + (count + kEditActions) * h + (count ? 20 : 0) + 8);
        const Palette& t = th();
        std::string head = info(cl.op).name;
        if (cl.op == Op::Turn || cl.op == Op::Meet) head += std::string("  OUT ") + kDirName[cl.mount];
        else if (cl.op != Op::Source && !plays_notes(cl.op)) head += std::string("  IN ") + kDirName[opposite(cl.mount)];
        c.color(t.f_high);
        c.text(box_x_ + 24, box_y_ + 20, head, kBody);
        int y = box_y_ + 64;
        for (int i = 0; i < count; ++i, y += h) {
            const Setting& s = rows[static_cast<size_t>(i)];
            const bool sel = i == edit_row_;
            const int color = cl.color(s.field);
            row(c, y, sel, "", is_knob(s.field) ? listen_name(color) : shown_text(cl, s.field), true, h);
            c.text(box_x_ + 60, y + (h - 28) / 2, s.name, kBody);
            // The color it listens to; a dash where there is none yet.
            if (color >= 0) {
                c.color(pulse_hue(t, static_cast<Color>(color)));
                c.fill(box_x_ + 20, y + h / 2 - 14, 28, 28);
            } else if (s.listens) {
                c.color(sel ? t.f_inv : t.f_low);
                c.fill(box_x_ + 28, y + h / 2 - 2, 12, 4);
            }
            // A value that is a color shows it beside its name.
            if (s.field == Field::Color || (s.field == Field::Value && (cl.op == Op::Paint || cl.op == Op::Sort))) {
                const Color value = static_cast<Color>(get(cl, s.field));
                const bool trig = cl.op == Op::Source ? cl.emit.trig : cl.op != Op::Paint || cl.fill != MakeSilent;
                c.pulse(box_x_ + 72 + 6 * 5 * kBody, y + h / 2 - 14, 28, Signal(0, value, trig), pulse_hue(t, value), sel ? t.b_high : t.b_low);
            }
        }
        if (count) {
            c.color(t.f_low);
            c.fill(box_x_ + 24, y + 8, box_w_ - 48, 3);
            y += 20;
        }
        constexpr const char* actions[kEditActions] = {"MOVE", "CHANGE TYPE", "ERASE"};
        for (int i = 0; i < kEditActions; ++i, y += h) row(c, y, edit_row_ == count + i, actions[i], "", false, h);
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
        constexpr int h = 60; // twelve rows fit the screen
        center_box(c, 760, kMenuRows * h + 16);
        int y = box_y_ + 8;
        auto conf = [&](int r) { return confirm_ == r ? std::string("A AGAIN") : std::string(); };
        for (int i = 0; i < kMenuRows; ++i) {
            const bool sel = i == menu_row_;
            switch (i) {
            case kMixMenu: row(c, y, sel, "MIX", "", false, h); break;
            case kSoundMenu: row(c, y, sel, "SOUND", "", false, h); break;
            case kFxMenu: row(c, y, sel, "FX", "", false, h); break;
            case kTempo: row(c, y, sel, "TEMPO", std::to_string(w.bpm) + " BPM", true, h); break;
            case kGate: row(c, y, sel, "GATE", std::to_string(w.gate) + "%", true, h); break;
            case kRoot_: row(c, y, sel, "ROOT", kRoot[w.root], true, h); break;
            case kScale: row(c, y, sel, "SCALE", scale_name(w.scale), true, h); break;
            case kNewPatch: row(c, y, sel, "NEW PATCH", confirm_ == kNewPatch ? "NOT SAVED: A AGAIN" : "", false, h); break;
            case kPatches: row(c, y, sel, "PATCHES", "", false, h); break;
            case kPanic: row(c, y, sel, "PANIC", "", false, h); break;
            case kSettings: row(c, y, sel, "SETTINGS", "", false, h); break;
            case kExit: row(c, y, sel, "EXIT", conf(kExit), false, h); break;
            }
            y += h;
        }
    }

    // The patch's blocks, zoomed to fill w x h: sources and
    // paints in their pulse's color.
    void thumbnail(Canvas& c, const World& world, int x, int y, int w, int h) {
        const Palette& t = th();
        int x0 = world.width, y0 = world.height, x1 = -1, y1 = -1;
        for (int cy = 0; cy < world.height; ++cy)
            for (int cx = 0; cx < world.width; ++cx)
                if (world.at(cx, cy).op != Op::Empty) {
                    x0 = std::min(x0, cx), x1 = std::max(x1, cx);
                    y0 = std::min(y0, cy), y1 = std::max(y1, cy);
                }
        if (x1 < 0) return;
        const int cols = x1 - x0 + 1, rows = y1 - y0 + 1;
        const int scale = std::clamp(std::min(w / cols, h / rows), 1, 12);
        const int dot = scale > 3 ? scale - 2 : scale;
        x += (w - cols * scale) / 2;
        y += (h - rows * scale) / 2;
        for (int cy = y0; cy <= y1; ++cy)
            for (int cx = x0; cx <= x1; ++cx) {
                const Op op = world.at(cx, cy).op;
                if (op == Op::Empty) continue;
                c.color(gives_color(op) ? pulse_hue(t, given_color(op, world.at(cx, cy))) : t.f_high);
                c.fill(x + (cx - x0) * scale, y + (cy - y0) * scale, dot, dot);
            }
    }

    void draw_patches(Canvas& c) {
        const Palette& t = th();
        center_box(c, 976, 600);
        c.color(t.f_med);
        c.text(box_x_ + 24, box_y_ + 20, "L1", kBody);
        c.text(box_x_ + box_w_ - 68, box_y_ + 20, "R1", kBody);
        constexpr const char* pages[] = {"SLOTS", "DEMOS"};
        for (int i = 0; i < 2; ++i) {
            const int x = kW / 2 + (i ? 88 : -88);
            const bool current = demo_page_ == (i == 1);
            if (current) {
                c.color(t.b_high);
                c.fill(x - 80, box_y_ + 8, 160, 50);
            }
            c.color(current ? t.f_inv : t.f_high);
            c.text_center(x, box_y_ + 20, pages[i], kBody);
        }
        constexpr int tile_w = 236, tile_h = 208, map_h = 152;
        const int count = demo_page_ ? static_cast<int>(demos_.size()) : kSlotCount;
        const int pick = demo_page_ ? demo_pick_ : slot_pick_;
        // Two rows show; the page scrolls to keep the picked one in view.
        const int top = std::max(0, pick / kPatchCols - 1);
        for (int i = top * kPatchCols; i < std::min(count, (top + 2) * kPatchCols); ++i) {
            const size_t k = static_cast<size_t>(i);
            const Slot& slot = demo_page_ ? demos_[k] : slots_[k];
            const int x = box_x_ + 16 + i % kPatchCols * tile_w, y = box_y_ + 70 + (i / kPatchCols - top) * tile_h;
            c.color(t.background);
            c.fill(x + 8, y + 8, tile_w - 16, map_h);
            if (slot.state == Slot::Ready) thumbnail(c, slot.world, x + 20, y + 20, tile_w - 40, map_h - 24);
            if (i == pick) {
                c.color(t.b_high);
                c.frame(x + 2, y + 2, tile_w - 4, tile_h - 4, 4);
            }
            std::string label = demo_page_ ? machines_[k].name : std::to_string(i + 1);
            if (!demo_page_)
                label += slot.state == Slot::Ready ? " " + std::to_string(slot.world.bpm) + "BPM"
                         : slot.state == Slot::Empty ? " EMPTY" : " DAMAGED";
            const bool here = !demo_page_ && slot_current_[k];
            c.color(here ? t.f_med : slot.state == Slot::Empty ? t.f_low : t.f_high);
            c.text_center(x + tile_w / 2, y + map_h + 16, label, kBody);
        }
        const size_t k = static_cast<size_t>(pick);
        const Slot& slot = demo_page_ ? demos_[k] : slots_[k];
        const std::string name = demo_page_ ? machines_[k].name : "SLOT " + std::to_string(pick + 1);
        std::string what = name;
        if (confirm_ == kConfirmLoad) what = "A AGAIN: LOSE THE UNSAVED PATCH";
        else if (confirm_ == kConfirmSave) what = "X AGAIN: OVERWRITE " + name;
        else if (confirm_ == kConfirmErase) what = "Y AGAIN: ERASE " + name;
        else if (!patch_note_.empty()) what = patch_note_;
        else if (slot.state == Slot::Ready) {
            what += "  " + std::to_string(slot.world.bpm) + " BPM  " + kRoot[slot.world.root] + " " + scale_name(slot.world.scale);
            if (!demo_page_ && slot_current_[k]) what += "  CURRENT";
        }
        c.color(confirm_ >= kConfirmLoad ? t.red : t.f_high);
        c.text(box_x_ + 24, box_y_ + 506, what, kBody);
        c.color(t.f_med);
        c.text(box_x_ + 24, box_y_ + 552, demo_page_ ? "A LOAD" : "A LOAD   X SAVE HERE   Y ERASE", kBody);
        if (demo_page_) { // more than fit on the page
            const std::string at = std::to_string(pick + 1) + "/" + std::to_string(count);
            c.text(box_x_ + box_w_ - 24 - Canvas::width(at, kBody), box_y_ + 552, at, kBody);
        }
    }

    void draw_settings(Canvas& c) {
        center_box(c, 760, kSettingsRows * kRow + 16);
        const int y = box_y_ + 8;
        row(c, y, settings_row_ == kTheme, "THEME", th().name, true);
        for (int k = 0; k < kColorCount; ++k) {
            c.color(pulse_hue(th(), static_cast<Color>(k)));
            c.fill(box_x_ + 220 + k * 28, y + 20, 24, 24);
        }
        row(c, y + kRow, settings_row_ == kInfo, "INFO STRIP", strip_ ? "ON" : "OFF", true);
        row(c, y + 2 * kRow, settings_row_ == kControls, "CONTROLS", "", false);
    }

    static std::string knob_text(int value) { return digit_text(percent_digit(value)); }

    static std::string control_text(int target, int value) {
        if (target == DelayTime) return delay_division_name(delay_division(value));
        if (target == ReverbDecay) {
            if (value >= kReverbFreeze) return "FREEZE";
            char b[16];
            std::snprintf(b, sizeof(b), "%.1f S", static_cast<double>(reverb_decay_seconds(value)));
            return b;
        }
        if (target >= kFxTargetCount) {
            const int control = (target - kFxTargetCount) % kPartControlCount;
            if (control == Pan) {
                if (value == 50) return "CENTER";
                return (value < 50 ? "LEFT " : "RIGHT ") + knob_text(value);
            }
            if (control == Cutoff && value == 100) return "OPEN";
        }
        return knob_text(value);
    }

    int mix_value(int target) const {
        const int live = v_.overrides[target];
        return live >= 0 ? live : v_.world.sound.control(target);
    }

    // A 0-100 bar. A value held live by a CONTROL pulse is drawn in
    // green with a tick at the saved value. PAN fills from the centre.
    void bar(Canvas& c, int x, int y, int w, int live, int saved, bool automated, bool sel, bool centered) {
        const Palette& t = th();
        constexpr int h = 16;
        c.color(sel ? t.f_low : t.b_med);
        c.fill(x, y, w, h);
        const int at = x + (w - 4) * std::clamp(live, 0, 100) / 100;
        c.color(automated ? t.f_med : sel ? t.f_inv : t.f_high);
        if (centered) {
            const int mid = x + (w - 4) / 2;
            c.fill(std::min(mid, at), y, std::abs(at - mid) + 4, h);
        } else {
            c.fill(x, y, at - x + 4, h);
        }
        if (centered) {
            c.color(sel ? t.f_inv : t.f_med);
            c.fill(x + (w - 4) / 2 + 1, y - 6, 2, h + 12);
        }
        if (automated) {
            c.color(sel ? t.f_inv : t.f_high);
            c.fill(x + (w - 4) * std::clamp(saved, 0, 100) / 100, y - 8, 4, h + 16);
        }
    }

    // MIX and SOUND: a column per part, a row per setting.
    void draw_parts(Canvas& c, int y) {
        const Palette& t = th();
        const SoundSettings& sound = v_.world.sound;
        const bool mix = mixer_page_ == kMixPage;
        const int rows = mix ? static_cast<int>(kMixRows) : static_cast<int>(kSoundRows);
        const int selected = mixer_rows_[mixer_page_];
        constexpr int left = 176;
        const int column = (box_w_ - left - 16) / kPartCount;
        const int64_t now = now_ns();
        const int header = 80;
        const auto row_height = [&](int r) { return !mix && r == kEngine ? 88 : kRow; };
        int total = header;
        for (int r = 0; r < rows; ++r) total += row_height(r);
        for (int p = 0; p < kPartCount; ++p) {
            const int x = box_x_ + left + p * column;
            const bool current = p == mixer_part_;
            if (current) {
                c.color(t.f_low);
                c.frame(x + 2, y, column - 4, total, 2);
                c.color(t.b_high);
                c.fill(x + 2, y, column - 4, 40);
            }
            // The name flashes when the part plays.
            const bool flash = now < part_until_[p];
            if (flash) {
                c.color(t.f_med);
                c.fill(x + 2, y, column - 4, 40);
            }
            const bool audible = sound.audible(p);
            c.color(flash ? ink_on(t.f_med) : current ? t.f_inv : audible ? t.f_high : t.f_low);
            c.text_center(x + column / 2, y + 8, part_name(static_cast<Part>(p)), kBody);
            const char* status = sound.solo == p ? "SOLO" : sound.parts[p].mute ? "MUTE" : "";
            c.color(t.red);
            c.text_center(x + column / 2, y + 46, status, kBody);
        }
        y += header;
        for (int r = 0; r < rows; ++r) {
            const int h = row_height(r);
            c.color(t.f_high);
            c.text(box_x_ + 20, y + h / 2 - 14, mix ? kMixLabels[r] : kSoundLabels[r], kBody);
            if (!mix && r >= kHarmo) {
                c.color(pulse_hue(t, kSoundColors[r - kHarmo]));
                c.fill(box_x_ + 8, y + h / 2 - 14, 6, 28);
            }
            for (int p = 0; p < kPartCount; ++p) {
                const bool sel = r == selected && p == mixer_part_;
                const int x = box_x_ + left + p * column;
                if (sel) {
                    c.color(t.b_high);
                    c.frame(x + 2, y + 2, column - 4, h - 4, 4);
                }
                const PartSettings& part = sound.parts[p];
                if (mix) {
                    const int target = part_control(static_cast<Part>(p), kMixControls[r]);
                    bar(c, x + 20, y + 24, column - 40, mix_value(target), sound.control(target),
                        v_.overrides[target] >= 0, false, kMixControls[r] == Pan);
                } else if (r == kEngine) {
                    c.color(t.f_high);
                    c.text_center(x + column / 2, y + h / 2 - 14, engine_name(part.engine), kBody);
                } else {
                    const int target = is_macro(r) ? part_control(static_cast<Part>(p), kSoundControls[r - kHarmo]) : -1;
                    const int value = target < 0 ? part.decay : mix_value(target);
                    bar(c, x + 20, y + 24, column - 40, value, target < 0 ? value : sound.control(target),
                        target >= 0 && v_.overrides[target] >= 0, false, false);
                }
            }
            y += h;
        }
        // What the selection is, in words, then the buttons.
        const Part p = mixer_part_;
        std::string what = std::string(part_name(p)) + " ";
        if (mix) {
            const int target = part_control(p, kMixControls[selected]);
            what += std::string(control_name(target)) + "  " + control_text(target, mix_value(target));
            if (v_.overrides[target] >= 0) what += "  LIVE";
        } else if (selected == kEngine) {
            what += std::string("ENGINE  ") + engine_name(sound.parts[p].engine);
        } else if (is_macro(selected)) {
            const int target = part_control(p, kSoundControls[selected - kHarmo]);
            what += std::string(control_name(target)) + "  " + knob_text(mix_value(target));
            if (selected == kHarmo && sound.parts[p].engine == Chord)
                what += std::string(" ") + chord_shape_name(chord_shape(static_cast<float>(mix_value(target)) * 0.01f));
            if (v_.overrides[target] >= 0) what += "  LIVE";
        } else {
            what += "DECAY  " + knob_text(sound.parts[p].decay);
        }
        c.color(t.f_high);
        c.text(box_x_ + 24, y + 16, what, kBody);
        c.color(t.f_med);
        c.text(box_x_ + 24, y + 60, "L2 R2 TRACK  < > VALUE  A MUTE  X SOLO", kBody);
    }

    std::string fx_value(int row) const {
        const SoundSettings& sound = v_.world.sound;
        if (row == kDelayMode) return delay_mode_name(sound.delay_mode);
        if (row == kOutput) return knob_text(sound.master);
        const int target = row - kFirstFxTarget;
        return control_text(target, mix_value(target));
    }

    void draw_fx(Canvas& c, int y) {
        const Palette& t = th();
        const SoundSettings& sound = v_.world.sound;
        const int selected = mixer_rows_[kFxPage];
        constexpr int h = 56, section = 44, bar_x = 248, bar_w = 200;
        for (int r = 0; r < kFxRows; ++r) {
            if (r == kDelayMode || r == kFirstFxTarget + ReverbDecay) {
                c.color(t.f_med);
                c.text(box_x_ + 24, y + 10, r == kDelayMode ? "DELAY" : "REVERB", kBody);
                y += section;
            }
            if (r == kOutput) y += 12;
            const bool sel = r == selected;
            if (sel) {
                c.color(t.b_high);
                c.fill(box_x_ + 8, y, box_w_ - 16, h);
            }
            c.color(sel ? t.f_inv : t.f_high);
            c.text(box_x_ + 48, y + 14, kFxLabels[r], kBody);
            std::string value = fx_value(r);
            if (sel) value = "< " + value + " >";
            c.text(box_x_ + box_w_ - 24 - Canvas::width(value, kBody), y + 14, value, kBody);
            const int target = r - kFirstFxTarget;
            if (r == kOutput) {
                bar(c, box_x_ + bar_x, y + 20, bar_w, sound.master, sound.master, false, sel, false);
            } else if (r != kDelayMode && target != DelayTime) {
                bar(c, box_x_ + bar_x, y + 20, bar_w, mix_value(target), sound.control(target), v_.overrides[target] >= 0,
                    sel, false);
            } else if (r != kDelayMode && v_.overrides[target] >= 0) {
                c.color(sel ? t.f_inv : t.f_med);
                c.text(box_x_ + bar_x, y + 14, "LIVE", kBody);
            }
            y += h;
        }
        c.color(t.f_med);
        c.text(box_x_ + 24, y + 16, "L2 R2 SELECT  < > VALUE", kBody);
    }

    void draw_mixer(Canvas& c) {
        const Palette& t = th();
        const bool fx = mixer_page_ == kFxPage;
        center_box(c, fx ? 760 : 976, fx ? 728 : mixer_page_ == kMixPage ? 576 : 600);
        c.color(t.f_med);
        c.text(box_x_ + 24, box_y_ + 20, "L1", kBody);
        c.text(box_x_ + box_w_ - 68, box_y_ + 20, "R1", kBody);
        constexpr const char* pages[] = {"MIX", "SOUND", "FX"};
        for (int i = 0; i < kMixerPages; ++i) {
            const int x = kW / 2 + (i - 1) * 160;
            const bool current = mixer_page_ == i;
            if (current) {
                c.color(t.b_high);
                c.fill(x - 70, box_y_ + 8, 140, 50);
            }
            c.color(current ? t.f_inv : t.f_high);
            c.text_center(x, box_y_ + 20, pages[i], kBody);
        }
        if (fx) draw_fx(c, box_y_ + 66);
        else draw_parts(c, box_y_ + 70);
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
        c.text(box_x_ + 32, y, std::string("Petri ") + kVersion, kBody);
    }

    static void save(SDL_Renderer* r, const char* path) {
        int w = 0, h = 0;
        SDL_GetRendererOutputSize(r, &w, &h);
        SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
        if (s && SDL_RenderReadPixels(r, nullptr, s->format->format, s->pixels, s->pitch) == 0) SDL_SaveBMP(s, path);
        if (s) SDL_FreeSurface(s);
    }

    const std::vector<Machine>& machines_;
    Sim sim_;
    std::unique_ptr<MidiOut> midi_;
    AudioDevice audio_;
    DeviceVolume device_volume_;
    Player player_;
    bool silent_;
    std::mutex mutex_;
    std::atomic<bool> stop_{false};
    View v_;
    std::vector<int64_t> note_until_, ctrl_until_;
    Mirror mirror_;
    std::string saved_json_, pending_json_;
    int64_t pending_since_ = 0, next_save_check_ = 0;
    std::vector<uint64_t> stamp_;
    std::vector<uint8_t> trail_dir_;
    std::vector<Signal> trail_signal_;

    Mode mode_ = Mode::Grid;
    SDL_Point camera_{}, map_cursor_{};
    bool overview_ = false, reset_display_ = false;
    Dialog dialog_ = Dialog::None;
    PickFor pick_for_ = PickFor::Place;
    int theme_ = 0;
    int cx_ = 0, cy_ = 0, gx_ = 0, gy_ = 0, current_ = 0, pick_ = 0;
    int aim_value_ = 0; // Aim mode: the value of injected pulses (ADR 0003 §3)
    int edit_row_ = 0, menu_row_ = 0, confirm_ = -1;
    MixerPage mixer_page_ = kMixPage;
    std::array<int, kMixerPages> mixer_rows_{};
    std::array<int64_t, kPartCount> part_until_{}; // column flash on MIX and SOUND
    int settings_row_ = kTheme;
    static constexpr int kPatchCols = 4;
    std::array<Slot, kSlotCount> slots_{};
    std::array<bool, kSlotCount> slot_current_{};
    std::vector<Slot> demos_;
    bool demo_page_ = false, patch_kept_ = false;
    int slot_pick_ = 0, demo_pick_ = 0;
    std::string patch_note_;
    Part mixer_part_ = Track1;
    int box_x_ = 0, box_y_ = 0, box_w_ = 0, flash_dir_ = 0;
    bool quit_ = false, strip_ = false, group_ = false;
    bool held_[kBtnCount] = {};
    int64_t since_[kBtnCount] = {}, next_repeat_[kBtnCount] = {};
    int64_t toast_until_ = 0, value_toast_ = 0, flash_until_ = 0;
    std::vector<Edit> undo_;
    std::string toast_;
};

} // namespace

int run_gui(const std::vector<Machine>& all, const std::string& name, Transport* midi, bool silent) {
    const std::string want = name.empty() ? "first" : name;
    size_t index = 0;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].name == want) index = i;
    Gui gui(all, index, name.empty(), midi, silent);
    return gui.run(std::getenv("PETRI_SCREENSHOT"));
}

} // namespace petri
