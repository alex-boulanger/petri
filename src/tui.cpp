// Thin keyboard test harness for M1 (PRD §7): a terminal grid editor driving
// the real engine, scheduler and MIDI transport. Not the gamepad UI.

#include "tui.hpp"

#include "player.hpp"

#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <string>
#include <vector>

namespace spore {
namespace {

volatile std::sig_atomic_t g_quit = 0;
void on_signal(int) { g_quit = 1; }

int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

const char* kRoot[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
const char* kArrow[4] = {"↑", "→", "↓", "←"};
const char kDirName[4] = {'N', 'E', 'S', 'W'};

std::string note_name(int p) { return std::string(kRoot[p % 12]) + std::to_string(p / 12 - 1); }

class Terminal {
public:
    Terminal() {
        tcgetattr(STDIN_FILENO, &saved_);
        termios raw = saved_;
        raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO | ISIG));
        raw.c_iflag &= static_cast<tcflag_t>(~(IXON | ICRNL));
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &raw);
        std::fputs("\x1b[?1049h\x1b[?25l", stdout);
    }
    ~Terminal() {
        std::fputs("\x1b[0m\x1b[?25h\x1b[?1049l", stdout);
        std::fflush(stdout);
        tcsetattr(STDIN_FILENO, TCSANOW, &saved_);
    }

private:
    termios saved_{};
};

enum Key { None = 0, Up = 1000, Down, Right, Left, Esc, Enter };

struct UndoStep {
    std::vector<Edit> restore;
    int x = -1, y = -1; // param-repeat grouping
    int64_t at = 0;
    bool param = false;
};

class Jam {
public:
    Jam(const Machine& m, Transport& t) : sim_(m.world), midi_(t), player_(sim_, midi_), machine_(m) {
        cx_ = m.cx;
        cy_ = m.cy;
        trail_.assign(sim_.world().cells.size(), 0);
        status_ = m.about;
    }

    int run() {
        std::signal(SIGINT, on_signal);
        std::signal(SIGTERM, on_signal);
        std::signal(SIGHUP, on_signal);
        Terminal term;
        int64_t next_frame = 0;
        uint64_t seen_tick = UINT64_MAX;
        while (!g_quit && !quit_) {
            const int64_t now = now_ns();
            const int64_t wake = player_.update(now);
            if (sim_.tick() != seen_tick) {
                seen_tick = sim_.tick();
                for (auto& t : trail_) t = static_cast<uint8_t>(t ? t - 1 : 0);
                for (const Pulse& p : sim_.pulses()) trail_[static_cast<size_t>(p.y * sim_.world().width + p.x)] = 4;
            }
            if (now >= next_frame) {
                render();
                next_frame = now + 33'000'000;
            }
            const int64_t until = std::min(wake, next_frame) - now_ns();
            pollfd pfd{STDIN_FILENO, POLLIN, 0};
            const int ms = static_cast<int>(std::max<int64_t>(0, std::min<int64_t>(until / 1'000'000, 33)));
            if (poll(&pfd, 1, ms) > 0) {
                char buf[64];
                const ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
                for (ssize_t i = 0; i < n;) i += key(buf + i, static_cast<size_t>(n - i));
                next_frame = 0;
            }
        }
        player_.pause();
        midi_.panic();
        return 0;
    }

private:
    // Parses one key; returns bytes consumed.
    size_t key(const char* b, size_t n) {
        int k = static_cast<unsigned char>(b[0]);
        size_t used = 1;
        if (k == 0x1b) {
            if (n >= 3 && b[1] == '[') {
                used = 3;
                switch (b[2]) {
                case 'A': k = Up; break;
                case 'B': k = Down; break;
                case 'C': k = Right; break;
                case 'D': k = Left; break;
                default: k = None;
                }
            } else {
                k = Esc;
            }
        } else if (k == '\r' || k == '\n') {
            k = Enter;
        }
        handle(k);
        return used;
    }

    void submit(const Edit& e) {
        const bool ok = player_.playing() ? sim_.queue(e) : sim_.apply_now(e);
        if (!ok) status_ = "Edit rejected";
    }

    // Records the authored cells an edit is about to change (one-level undo).
    void remember(std::initializer_list<std::pair<int, int>> cells, bool param = false) {
        const int64_t now = now_ns();
        if (param && undo_.param && undo_.x == cx_ && undo_.y == cy_ && now - undo_.at < 600'000'000) {
            undo_.at = now; // held repeat: one undo transaction
            return;
        }
        undo_ = UndoStep{};
        for (auto [x, y] : cells) {
            Edit r{Edit::Restore};
            r.x = static_cast<int16_t>(x);
            r.y = static_cast<int16_t>(y);
            r.cell = sim_.world().at(x, y);
            undo_.restore.push_back(r);
        }
        undo_.param = param;
        undo_.x = cx_;
        undo_.y = cy_;
        undo_.at = now;
    }

    void edit(Edit::Kind kind, int32_t value = 0, Op op = Op::Empty) {
        Edit e{kind};
        e.x = static_cast<int16_t>(cx_);
        e.y = static_cast<int16_t>(cy_);
        e.value = value;
        e.op = op;
        submit(e);
    }

    void move_cursor(int dx, int dy) {
        cx_ = std::min(sim_.world().width - 1, std::max(0, cx_ + dx));
        cy_ = std::min(sim_.world().height - 1, std::max(0, cy_ + dy));
    }

    void handle(int k) {
        const Cell& cell = sim_.world().at(cx_, cy_);
        if (k != 'Z') confirm_reset_ = false;

        if (inject_) { // i + arrow
            inject_ = false;
            const int dir = k == Up ? N : k == Right ? E : k == Down ? S : k == Left ? W : -1;
            if (dir < 0) return;
            if (!player_.playing()) {
                status_ = "Inject needs playback";
                return;
            }
            edit(Edit::Inject, dir);
            status_ = std::string("Injected ") + kDirName[dir];
            return;
        }
        if (grab_) {
            switch (k) {
            case Up: move_cursor(0, -1); return;
            case Down: move_cursor(0, 1); return;
            case Right: move_cursor(1, 0); return;
            case Left: move_cursor(-1, 0); return;
            case Esc:
            case 'b':
                grab_ = false;
                cx_ = gx_;
                cy_ = gy_;
                status_ = "Move cancelled";
                return;
            case Enter:
            case 'g': {
                grab_ = false;
                if (cell.op != Op::Empty) {
                    status_ = "Destination occupied";
                    cx_ = gx_;
                    cy_ = gy_;
                    return;
                }
                remember({{gx_, gy_}, {cx_, cy_}});
                Edit e{Edit::Move};
                e.x = static_cast<int16_t>(gx_);
                e.y = static_cast<int16_t>(gy_);
                e.x2 = static_cast<int16_t>(cx_);
                e.y2 = static_cast<int16_t>(cy_);
                submit(e);
                status_ = "Moved";
                return;
            }
            default: return;
            }
        }

        const char* glyphs = "s>t y+*%#/ro=?~fh&jw";
        const Op ops[] = {Op::Source, Op::Turn,  Op::Turn,   Op::Empty, Op::Fork,  Op::Add,  Op::Mult, Op::Mod,
                          Op::Count,  Op::Every, Op::Random, Op::Note, Op::Gate, Op::Chance, Op::Delay, Op::Control, Op::Chord,
                          Op::Meet,   Op::Switch, Op::Drunk};
        for (int i = 0; glyphs[i]; ++i) {
            if (k == glyphs[i] && ops[i] != Op::Empty) {
                if (cell.op != Op::Empty) {
                    status_ = "Occupied: erase (d) or move (g) first";
                    return;
                }
                remember({{cx_, cy_}});
                edit(Edit::Place, 0, ops[i]);
                return;
            }
        }

        switch (k) {
        case Up: move_cursor(0, -1); break;
        case Down: move_cursor(0, 1); break;
        case Right: move_cursor(1, 0); break;
        case Left: move_cursor(-1, 0); break;
        case 'x':
            if (cell.op == Op::Empty) {
                status_ = "Rotate: N/A";
                break;
            }
            remember({{cx_, cy_}});
            edit(Edit::Rotate);
            break;
        case '[': case ']': case '{': case '}':
            if (!info(cell.op).has_param) {
                status_ = "No parameter";
                break;
            }
            remember({{cx_, cy_}}, true);
            edit(Edit::Param, k == '[' ? -1 : k == ']' ? 1 : k == '{' ? -10 : 10);
            break;
        case 'k':
            if (!plays_notes(cell.op) && cell.op != Op::Gate && cell.op != Op::Switch && cell.op != Op::Meet) break;
            remember({{cx_, cy_}});
            edit(Edit::Option);
            break;
        case 'm':
            if (!info(cell.op).modulatable || !nudgeable(cell.op)) break;
            remember({{cx_, cy_}});
            edit(Edit::Nudge);
            break;
        case ',': case '.':
            if (cell.op != Op::Drunk) break;
            remember({{cx_, cy_}});
            edit(Edit::Span, k == ',' ? -1 : 1);
            break;
        case 'p': case 'P':
            if (cell.op != Op::Source) break;
            remember({{cx_, cy_}}, true);
            edit(Edit::Emit, k == 'p' ? -1 : 1);
            break;
        case 'e': case 'E':
            if (!plays_notes(cell.op)) break;
            remember({{cx_, cy_}});
            edit(Edit::Octave, k == 'e' ? -1 : 1);
            break;
        case 'H':
            if (cell.op != Op::Chord) break;
            remember({{cx_, cy_}});
            edit(Edit::Voicing, 1);
            break;
        case 'd': case 127: case 8:
            if (cell.op == Op::Empty) break;
            remember({{cx_, cy_}});
            edit(Edit::Erase);
            break;
        case 'g':
            if (cell.op == Op::Empty) break;
            grab_ = true;
            gx_ = cx_;
            gy_ = cy_;
            status_ = "Move: arrows, Enter to drop, Esc to cancel";
            break;
        case 'u':
            if (undo_.restore.empty()) {
                status_ = "Nothing to undo";
                break;
            }
            for (const Edit& e : undo_.restore) submit(e);
            undo_ = UndoStep{};
            status_ = "Undone";
            break;
        case 'i': inject_ = true; status_ = "Inject: arrow for heading"; break;
        case ' ':
            if (player_.playing()) {
                player_.pause();
                status_ = "Paused";
            } else {
                player_.play(now_ns());
                status_ = "Playing";
            }
            break;
        case '!':
            player_.panic();
            status_ = "PANIC: pulses cleared, all notes off. Space to restart.";
            break;
        case 'Z':
            if (!confirm_reset_) {
                confirm_reset_ = true;
                status_ = "Reset? Press Z again";
            } else {
                confirm_reset_ = false;
                player_.reset();
                status_ = "Reset to authored state, tick 0";
            }
            break;
        case 'b': case 'B': settings(sim_.world().bpm + (k == 'b' ? -5 : 5), -1, -1, -1); break;
        case 'v': case 'V': settings(-1, sim_.world().gate + (k == 'v' ? -10 : 10), -1, -1); break;
        case 'n': case 'N': settings(-1, -1, sim_.world().root + (k == 'n' ? 11 : 1), -1); break;
        case 'c': settings(-1, -1, -1, (static_cast<int>(sim_.world().scale) + 1) % kScaleCount); break;
        case 'q': case 3: quit_ = true; break;
        default: break;
        }
    }

    void settings(int bpm, int gate, int root, int scale) {
        const World& w = sim_.world();
        sim_.set_world_settings(bpm < 0 ? w.bpm : bpm, gate < 0 ? w.gate : gate, root < 0 ? w.root : root,
                                scale < 0 ? w.scale : static_cast<Scale>(scale));
    }

    std::string glyph_for(int x, int y) const {
        const World& w = sim_.world();
        const Cell& c = w.at(x, y);
        const Runtime& r = sim_.runtime(x, y);
        const size_t i = static_cast<size_t>(y * w.width + x);
        const bool cursor = x == cx_ && y == cy_;
        const bool grabbed = grab_ && x == gx_ && y == gy_;
        const bool control = r.control_tick != UINT64_MAX && r.control_tick + 1 >= sim_.tick() && sim_.tick() > 0;

        int pulse_dir = -1;
        for (const Pulse& p : sim_.pulses())
            if (p.x == x && p.y == y) {
                pulse_dir = p.heading;
                break;
            }

        std::string s = cursor ? "\x1b[7m" : grabbed ? "\x1b[4m" : "";
        if (c.op == Op::Empty) {
            s += "\x1b[38;5;238m ·";
        } else {
            s += control ? "\x1b[38;5;201m" : "\x1b[38;5;77m";
            s += " ";
            s += info(c.op).glyph;
        }
        if (c.op != Op::Empty && !plays_notes(c.op)) s += std::string("\x1b[38;5;65m") + kArrow[c.mount];
        else s += " ";
        // Pulse / fading trail.
        if (pulse_dir >= 0) s += std::string("\x1b[38;5;214m") + kArrow[pulse_dir];
        else if (trail_[i] >= 3) s += "\x1b[38;5;136m░";
        else if (trail_[i] >= 1) s += "\x1b[38;5;94m░";
        else s += " ";
        s += "\x1b[0m";
        return s;
    }

    std::string inspector() const {
        const Cell& c = sim_.world().at(cx_, cy_);
        const Runtime& r = sim_.runtime(cx_, cy_);
        const OpInfo& in = info(c.op);
        char b[200];
        std::string s;
        std::snprintf(b, sizeof(b), "(%2d,%2d) %-6s", cx_, cy_, in.name);
        s += b;
        if (c.op == Op::Source) {
            std::snprintf(b, sizeof(b), " out %c", kDirName[c.mount]);
            s += b;
        } else if (c.op == Op::Turn || c.op == Op::Meet) {
            std::snprintf(b, sizeof(b), " data from any side -> %c", kDirName[c.mount]);
            s += b;
        } else if (plays_notes(c.op)) {
            s += c.option ? " data from any side, kept" : " data from any side, passed on";
        } else if (c.op != Op::Empty) {
            std::snprintf(b, sizeof(b), " data %c->%c", kDirName[opposite(c.mount)], kDirName[c.mount]);
            s += b;
        }
        if (c.op == Op::Source && c.emit) {
            std::snprintf(b, sizeof(b), " emits %d", c.emit);
            s += b;
        }
        if (c.nudge) s += "  nudge";
        if (in.modulatable)
            s += c.op == Op::Gate || c.op == Op::Switch ? std::string("  value from ") + kDirName[opposite(branch_heading(c))]
                                  : std::string("  value from either side");
        switch (c.op) {
        case Op::Turn: break;
        case Op::Fork: s += c.param ? "  branch L" : "  branch R"; break;
        case Op::Gate:
            std::snprintf(b, sizeof(b), "  >= %d (live %d) else %c", c.param, r.param, c.option ? 'L' : 'R');
            s += b;
            break;
        case Op::Count: std::snprintf(b, sizeof(b), "  counter %d", r.counter); s += b; break;
        case Op::Drunk:
            std::snprintf(b, sizeof(b), "  step %d (live %d) at %d of %d", c.param, r.param, r.counter, c.span);
            s += b;
            break;
        case Op::Meet: s += std::string("  ") + meet_mode_name(c.param) + (c.option ? "  need 2" : "  need 1"); break;
        case Op::Switch:
            std::snprintf(b, sizeof(b), "  %s (live %s) else %c", c.param ? "branch" : "fwd", r.param ? "branch" : "fwd",
                          c.option ? 'L' : 'R');
            s += b;
            break;
        case Op::Chord:
        case Op::Note:
            std::snprintf(b, sizeof(b), "  ch %d  oct %d", c.param, c.octave);
            s += b;
            if (c.op == Op::Chord) s += std::string("  ") + voicing_name(c.voicing);
            break;
        case Op::Control: {
            const Part target = control_part(c.param);
            if (target != kPartCount) s += std::string("  ") + part_name(target);
            s += std::string("  ") + control_name(c.param);
            break;
        }
        case Op::Empty: break;
        default: std::snprintf(b, sizeof(b), "  param %d (live %d)", c.param, r.param); s += b;
        }
        if (c.op == Op::Every) {
            std::snprintf(b, sizeof(b), "  hits %llu", static_cast<unsigned long long>(r.hits));
            s += b;
        }
        if (r.has_input) {
            std::snprintf(b, sizeof(b), "  last in %d", r.last_input);
            s += b;
            if (c.op == Op::Note)
                s += " = " + note_name(pitch(r.last_input, sim_.world().root, sim_.world().scale, c.octave));
            if (c.op == Op::Chord) {
                s += " =";
                const World& w = sim_.world();
                for (uint8_t key : chord_pitches(r.last_input, w.root, w.scale, c.octave, c.voicing))
                    s += " " + note_name(key);
            }
        }
        return s;
    }

    void render() {
        const World& w = sim_.world();
        std::string out = "\x1b[H";
        out += "\x1b[38;5;214mSPORE\x1b[0m  " + machine_.name + "\x1b[K\r\n";
        for (int y = 0; y < w.height; ++y) {
            for (int x = 0; x < w.width; ++x) out += glyph_for(x, y);
            out += "\x1b[K\r\n";
        }
        char b[256];
        std::snprintf(b, sizeof(b),
                      "%s%-5s\x1b[0m tick %-6llu %3d BPM  %s %-9s gate %3d%%  pulses %3zu  drop p%llu n%llu  miss %llu",
                      player_.playing() ? "\x1b[38;5;214m" : "\x1b[38;5;245m", player_.playing() ? "PLAY" : "PAUSE",
                      static_cast<unsigned long long>(sim_.tick()), w.bpm, kRoot[w.root], scale_name(w.scale), w.gate,
                      sim_.pulses().size(), static_cast<unsigned long long>(player_.dropped_pulses()),
                      static_cast<unsigned long long>(player_.dropped_notes()),
                      static_cast<unsigned long long>(player_.misses()));
        out += std::string("\r\n") + b + "\x1b[K\r\n";
        std::snprintf(b, sizeof(b), "MIDI %s %s  active %zu", midi_.transport().name().c_str(),
                      midi_.ready() ? "ok" : midi_.failed() ? "FAILED" : "waiting", midi_.active());
        out += b;
        if (!player_.fault().empty()) out += "  \x1b[38;5;196m" + player_.fault() + "\x1b[0m";
        out += "\x1b[K\r\n" + inspector() + "\x1b[K\r\n";
        out += "\x1b[38;5;180m" + status_ + "\x1b[0m\x1b[K\r\n\r\n";
        out += "\x1b[38;5;245marrows move   place: s > y + * % # / r o = ? ~   x rotate   [ ] param  { } x10   e E octave   k keep/branch\x1b[K\r\n";
        out += "d erase   g move   u undo   i+arrow inject   space play/pause   ! PANIC   Z reset\x1b[K\r\n";
        out += "b B tempo   v V gate   n N root   c scale   q quit\x1b[0m\x1b[K\r\n\x1b[J";
        std::fwrite(out.data(), 1, out.size(), stdout);
        std::fflush(stdout);
    }

    Sim sim_;
    MidiOut midi_;
    Player player_;
    const Machine& machine_;
    int cx_ = 0, cy_ = 0, gx_ = 0, gy_ = 0;
    bool grab_ = false, inject_ = false, quit_ = false, confirm_reset_ = false;
    UndoStep undo_;
    std::vector<uint8_t> trail_;
    std::string status_;
};

} // namespace

int run_jam(const Machine& m, Transport& t) { return Jam(m, t).run(); }

} // namespace spore
