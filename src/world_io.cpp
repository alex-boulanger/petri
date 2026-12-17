#include "world_io.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>
#include <unistd.h>
#include <vector>

namespace spore {
namespace {

const char kDirName[4] = {'N', 'E', 'S', 'W'};

// ---- Minimal JSON reader: objects, arrays, strings, integers. ----
struct Json {
    enum Kind { Null, Int, Str, Arr, Obj } kind = Null;
    long long i = 0;
    std::string s;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;
};

class Parser {
public:
    explicit Parser(const std::string& text) : t_(text) {}
    bool parse(Json& out, std::string& err) {
        if (!value(out, 0)) {
            err = "malformed JSON at byte " + std::to_string(p_);
            return false;
        }
        ws();
        if (p_ != t_.size()) {
            err = "trailing data at byte " + std::to_string(p_);
            return false;
        }
        return true;
    }

private:
    void ws() {
        while (p_ < t_.size() && (t_[p_] == ' ' || t_[p_] == '\n' || t_[p_] == '\r' || t_[p_] == '\t')) ++p_;
    }
    bool eat(char c) {
        ws();
        if (p_ < t_.size() && t_[p_] == c) {
            ++p_;
            return true;
        }
        return false;
    }
    bool string(std::string& s) {
        if (!eat('"')) return false;
        while (p_ < t_.size() && t_[p_] != '"') {
            if (t_[p_] == '\\' || static_cast<unsigned char>(t_[p_]) < 0x20) return false; // no escapes needed
            s += t_[p_++];
        }
        return eat('"');
    }
    bool value(Json& v, int depth) {
        if (depth > 8) return false;
        ws();
        if (p_ >= t_.size()) return false;
        const char c = t_[p_];
        if (c == '"') {
            v.kind = Json::Str;
            return string(v.s);
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            v.kind = Json::Int;
            bool neg = c == '-';
            if (neg) ++p_;
            size_t digits = 0;
            while (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9' && digits < 12) {
                v.i = v.i * 10 + (t_[p_++] - '0');
                ++digits;
            }
            if (!digits || (p_ < t_.size() && (t_[p_] >= '0' && t_[p_] <= '9'))) return false;
            if (neg) v.i = -v.i;
            return true;
        }
        if (c == '[') {
            ++p_;
            v.kind = Json::Arr;
            if (eat(']')) return true;
            do {
                v.arr.emplace_back();
                if (!value(v.arr.back(), depth + 1)) return false;
            } while (eat(','));
            return eat(']');
        }
        if (c == '{') {
            ++p_;
            v.kind = Json::Obj;
            if (eat('}')) return true;
            do {
                std::string key;
                if (!string(key) || !eat(':')) return false;
                Json item;
                if (!value(item, depth + 1)) return false;
                if (!v.obj.emplace(key, std::move(item)).second) return false; // duplicate key
            } while (eat(','));
            return eat('}');
        }
        return false;
    }
    const std::string& t_;
    size_t p_ = 0;
};

bool get_int(const Json& o, const char* key, long long lo, long long hi, long long& out, std::string& err) {
    auto it = o.obj.find(key);
    if (it == o.obj.end() || it->second.kind != Json::Int) {
        err = std::string("missing integer \"") + key + "\"";
        return false;
    }
    if (it->second.i < lo || it->second.i > hi) {
        err = std::string("\"") + key + "\" out of range: " + std::to_string(it->second.i);
        return false;
    }
    out = it->second.i;
    return true;
}

bool get_str(const Json& o, const char* key, std::string& out, std::string& err) {
    auto it = o.obj.find(key);
    if (it == o.obj.end() || it->second.kind != Json::Str) {
        err = std::string("missing string \"") + key + "\"";
        return false;
    }
    out = it->second.s;
    return true;
}

// Parameter ranges before format 10, and their place on the 0-Z scale.
// NOTE values saved only when set.
struct MacroKey {
    const char* key;
    int8_t Settings::* value;
};
constexpr MacroKey kMacros[] = {{"timbre", &Settings::timbre}, {"morph", &Settings::morph}, {"harmo", &Settings::harmo},
                                {"decay", &Settings::decay}, {"filter", &Settings::filter}};

// Fixed names for "listen": menu names can change, and two FX share TONE and LEVEL.
const char* field_key(Field f) {
    static const char* keys[kFieldCount] = {"value", "pitch", "octave", "length", "timbre", "morph", "harmo",
                                            "decay", "filter", "track", "option", "emit", "color", "trig", "span", "side", "fill",
                                            "knob0", "knob1", "knob2", "knob3", "knob4", "knob5", "knob6", "knob7"};
    return keys[static_cast<size_t>(f)];
}

struct OldRange { int min, max; };
OldRange old_range(Op op) {
    switch (op) {
    case Op::Source:
    case Op::Every: return {1, 64};
    case Op::Add: return {-127, 127};
    case Op::Mult: return {-16, 16};
    case Op::Mod:
    case Op::Count:
    case Op::Random: return {1, 128};
    case Op::Gate: return {0, 128};
    case Op::Chance: return {0, 100};
    case Op::Delay: return {1, 16};
    case Op::Drunk: return {1, 8};
    default: return {info(op).min, info(op).max};
    }
}

int converted_param(Op op, int param) {
    switch (op) {
    case Op::Add:
    case Op::Mult: return floor_mod(param, kDigits); // -1 becomes Z, which still subtracts 1
    case Op::Chance: return (param * kTop + 50) / 100;
    case Op::Source:
    case Op::Every:
    case Op::Mod:
    case Op::Count:
    case Op::Random:
    case Op::Gate: return std::min(param, kTop);
    default: return param;
    }
}

bool read_sound(const Json& root, SoundSettings& sound, int version, std::string& err) {
    const auto mix = root.obj.find("sound");
    if (mix == root.obj.end() || mix->second.kind != Json::Obj) {
        err = "missing sound settings";
        return false;
    }
    const Json& settings = mix->second;
    auto read = [&](const Json& o, const char* key, int max, uint8_t& field) {
        long long value;
        if (!get_int(o, key, 0, max, value, err)) return false;
        field = static_cast<uint8_t>(value);
        return true;
    };
    if (version >= 9) {
        static const char* keys[kFxTargetCount] = {"delay_time",   "delay_feedback", "delay_tone", "delay_level",
                                                   "reverb_decay", "reverb_tone",    "reverb_level"};
        for (int i = 0; i < kFxTargetCount; ++i)
            if (!read(settings, keys[i], 100, sound.fx[i])) return false;
        uint8_t mode;
        if (!read(settings, "delay_mode", kDelayModeCount - 1, mode)) return false;
        sound.delay_mode = static_cast<DelayMode>(mode);
    } else {
        // Before ADR 0005 feedback topped out at 85% of today's scale.
        uint8_t feedback;
        if (!read(settings, "delay_feedback", 100, feedback) ||
            !read(settings, "reverb_return", 100, sound.fx[ReverbLevel])) return false;
        sound.fx[DelayFeedback] = static_cast<uint8_t>((feedback * 85 + 50) / 100);
    }
    if (version >= 4 && !read(settings, "master", 100, sound.master)) return false;
    const auto parts = settings.obj.find("parts");
    if (parts == settings.obj.end() || parts->second.kind != Json::Arr || parts->second.arr.size() != kPartCount) {
        err = "sound requires four parts";
        return false;
    }
    for (size_t i = 0; i < sound.parts.size(); ++i) {
        const Json& o = parts->second.arr[i];
        PartSettings& p = sound.parts[i];
        uint8_t mute;
        if (version >= 15) {
            std::string name;
            if (!get_str(o, "engine", name, err)) return false;
            int engine = 0;
            while (engine < kEngineCount && name != engine_name(engine)) ++engine;
            if (engine == kEngineCount) {
                err = "unknown engine \"" + name + "\"";
                return false;
            }
            p.engine = static_cast<uint8_t>(engine);
        } else {
            uint8_t old; // one of two; only PLUCK's pair, STRING and MODAL, still exists
            if (!read(o, version >= 12 ? "engine" : "preset", 1, old)) return false;
            if (i == Track2) p.engine = old ? Modal : String;
        }
        if (            !read(o, version >= 12 ? "timbre" : "brightness", 100, p.timbre) ||
            !read(o, "decay", 100, p.decay) || !read(o, "level", 100, p.level) || !read(o, "mute", 1, mute) ||
            !read(o, "delay", 100, p.delay) || !read(o, "reverb", 100, p.reverb)) return false;
        p.mute = mute != 0;
        if (version >= 12 && (!read(o, "harmo", 100, p.harmo) || !read(o, "morph", 100, p.morph))) return false;
        if (version >= 4 && (!read(o, "pan", 100, p.pan) || !read(o, "cutoff", 100, p.cutoff))) return false;
    }
    return true;
}

// Before format 15 DRONE and PERCUSSION had their own sounds, and CHORD was an
// operator. Drums become short NOISE. Chords keep their track if no NOTE is on
// it, else move to a free one, and it gets the CHORD engine. With no track free
// they play one note.
void convert_tracks(World& w, const std::vector<std::pair<int, int>>& chords) {
    std::array<bool, kPartCount> used{};
    for (int y = 0; y < w.height; ++y)
        for (int x = 0; x < w.width; ++x)
            if (w.at(x, y).op == Op::Note && std::find(chords.begin(), chords.end(), std::pair(x, y)) == chords.end())
                used[w.at(x, y).part] = true;
    const auto give = [&](Part part, Engine engine) {
        w.sound.parts[part].engine = engine;
        default_macros(w.sound.parts[part]);
    };
    give(Track3, Noise);
    give(Track4, used[Track4] ? Noise : Chord);
    if (used[Track4]) w.sound.parts[Track4].decay = 20;
    if (chords.empty()) return;
    const Part own = w.at(chords[0].first, chords[0].second).part;
    for (Part free : {own, Track4, Track3, Track2, Track1}) {
        if (used[free]) continue;
        const PartSettings from = w.sound.parts[own];
        w.sound.parts[free] = from; // its level, sends and pan
        give(free, Chord);
        for (const auto& [x, y] : chords) w.at(x, y).part = free;
        return;
    }
}

} // namespace

std::string world_to_json(const World& w) {
    std::string s;
    char b[512];
    std::snprintf(b, sizeof(b),
                  "{\n  \"format_version\": %d,\n  \"width\": %d,\n  \"height\": %d,\n  \"bpm\": %d,\n  \"gate\": %d,\n"
                  "  \"root\": %d,\n  \"scale\": \"%s\",\n  \"seed\": %u,\n",
                  kWorldFormatVersion, w.width, w.height, w.bpm, w.gate, w.root, scale_name(w.scale), w.seed);
    s += b;
    std::snprintf(b, sizeof(b),
                  "  \"sound\": {\"delay_mode\": %u, \"delay_time\": %u, \"delay_feedback\": %u, \"delay_tone\": %u, "
                  "\"delay_level\": %u, \"reverb_decay\": %u, \"reverb_tone\": %u, \"reverb_level\": %u, \"master\": %u, "
                  "\"parts\": [",
                  static_cast<unsigned>(w.sound.delay_mode), w.sound.fx[DelayTime], w.sound.fx[DelayFeedback],
                  w.sound.fx[DelayTone], w.sound.fx[DelayLevel], w.sound.fx[ReverbDecay], w.sound.fx[ReverbTone],
                  w.sound.fx[ReverbLevel], w.sound.master);
    s += b;
    for (size_t i = 0; i < w.sound.parts.size(); ++i) {
        const PartSettings& p = w.sound.parts[i];
        std::snprintf(b, sizeof(b), "%s\n    {\"engine\": \"%s\", \"harmo\": %u, \"timbre\": %u, \"morph\": %u, \"decay\": %u, \"level\": %u, "
                      "\"mute\": %u, \"delay\": %u, \"reverb\": %u, \"pan\": %u, \"cutoff\": %u}",
                      i ? "," : "", engine_name(p.engine), p.harmo, p.timbre, p.morph, p.decay, p.level, p.mute, p.delay, p.reverb, p.pan, p.cutoff);
        s += b;
    }
    s += "\n  ]},\n  \"cells\": [";
    bool first = true;
    for (int y = 0; y < w.height; ++y)
        for (int x = 0; x < w.width; ++x) {
            const Cell& c = w.at(x, y);
            if (c.op == Op::Empty) continue;
            std::snprintf(b, sizeof(b), "%s\n    {\"x\": %d, \"y\": %d, \"op\": \"%s\", \"mount\": \"%c\", \"param\": %d, \"octave\": %d, \"option\": %d",
                          first ? "" : ",", x, y, info(c.op).name, kDirName[c.mount & 3], c.param, c.octave, c.option);
            s += b;
            if (plays_notes(c.op)) {
                std::snprintf(b, sizeof(b), ", \"part\": %u, \"length\": %u, \"pitch\": %d", c.part, c.length, c.pitch);
                s += b;
                for (const MacroKey& m : kMacros) // left out: the track's own
                    if (c.*m.value >= 0) s += std::string(", \"") + m.key + "\": " + std::to_string(c.*m.value);
                b[0] = 0;
                s += b;
            }
            if (find_setting(c, Field::Span)) {
                std::snprintf(b, sizeof(b), ", \"span\": %u", c.span);
                s += b;
            }
            if (c.op == Op::Source) {
                std::snprintf(b, sizeof(b), ", \"emit\": %d", c.emit.value);
                s += b;
            }
            if (c.op != Op::Paint && gives_color(c.op)) s += ", \"color\": " + std::to_string(static_cast<int>(c.emit.color));
            if (c.op == Op::Source) s += std::string(", \"trig\": ") + (c.emit.trig ? "1" : "0");
            if (c.op == Op::Paint) s += ", \"fill\": " + std::to_string(c.fill);
            if (find_setting(c, Field::Side)) {
                std::snprintf(b, sizeof(b), ", \"nudge\": %u", c.nudge);
                s += b;
            }
            std::string listen; // setting -> color
            for (const Setting& setting : settings(c))
                if (setting.listens && c.color(setting.field) >= 0)
                    listen += std::string(listen.empty() ? "" : ", ") + "\"" + field_key(setting.field) + "\": " +
                              std::to_string(c.color(setting.field));
            if (!listen.empty()) s += ", \"listen\": {" + listen + "}";
            s += "}";
            first = false;
        }
    s += first ? "]\n}\n" : "\n  ]\n}\n";
    return s;
}

bool world_from_json(const std::string& json, World& out, std::string& err, int* file_version) {
    Json root;
    if (!Parser(json).parse(root, err)) return false;
    if (root.kind != Json::Obj) {
        err = "not a JSON object";
        return false;
    }
    long long version, width, height, bpm, gate, rootnote, seed;
    if (!get_int(root, "format_version", 0, 1000, version, err)) return false;
    if (version < 1 || version > kWorldFormatVersion) {
        err = "unsupported format_version " + std::to_string(version);
        return false;
    }
    if (!get_int(root, "width", kLegacyWidth, kMapWidth, width, err) ||
        !get_int(root, "height", kLegacyHeight, kMapHeight, height, err) ||
        !get_int(root, "bpm", 40, 200, bpm, err) || !get_int(root, "gate", 10, 200, gate, err) ||
        !get_int(root, "root", 0, 11, rootnote, err) || !get_int(root, "seed", 1, 0xFFFFFFFFll, seed, err))
        return false;
    const bool legacy_size = width == kLegacyWidth && height == kLegacyHeight;
    const bool map_size = width == kMapWidth && height == kMapHeight;
    if (!legacy_size && !(version >= 3 && map_size)) {
        err = "unsupported patch dimensions";
        return false;
    }
    std::string scale_str;
    if (!get_str(root, "scale", scale_str, err)) return false;
    int scale = -1;
    for (int i = 0; i < kScaleCount; ++i)
        if (scale_str == scale_name(static_cast<Scale>(i))) scale = i;
    if (scale < 0) {
        err = "unknown scale \"" + scale_str + "\"";
        return false;
    }

    World w(static_cast<int>(width), static_cast<int>(height));
    w.bpm = static_cast<int>(bpm);
    w.gate = static_cast<int>(gate);
    w.root = static_cast<int>(rootnote);
    w.scale = static_cast<Scale>(scale);
    w.seed = static_cast<uint32_t>(seed);
    if (version >= 3 && !read_sound(root, w.sound, static_cast<int>(version), err)) return false;

    auto cells = root.obj.find("cells");
    if (cells == root.obj.end() || cells->second.kind != Json::Arr) {
        err = "missing array \"cells\"";
        return false;
    }
    std::vector<std::pair<int, int>> chords; // where old CHORDs were
    for (size_t n = 0; n < cells->second.arr.size(); ++n) {
        const Json& c = cells->second.arr[n];
        const std::string where = "cell " + std::to_string(n) + ": ";
        if (c.kind != Json::Obj) {
            err = where + "not an object";
            return false;
        }
        long long x, y, param, octave, option = 0;
        std::string op_str, mount_str;
        if (!get_int(c, "x", 0, width - 1, x, err) || !get_int(c, "y", 0, height - 1, y, err) ||
            !get_str(c, "op", op_str, err) || !get_str(c, "mount", mount_str, err) ||
            !get_int(c, "param", -100000, 100000, param, err) || !get_int(c, "octave", 2, 6, octave, err) ||
            (version >= 2 && !get_int(c, "option", 0, 1, option, err))) {
            err = where + err;
            return false;
        }
        Op op = Op::Empty;
        for (int i = 1; i < kOpCount; ++i)
            if (op_str == info(static_cast<Op>(i)).name) op = static_cast<Op>(i);
        if (version < 4 && op == Op::Control) op = Op::Empty;
        const bool chord = version >= 5 && version < 15 && op_str == "CHORD";
        if (chord) op = Op::Note;
        if (version < 6 && (op == Op::Meet || op == Op::Switch)) op = Op::Empty;
        if (version < 8 && op == Op::Drunk) op = Op::Empty;
        if (version < 11 && op == Op::Paint) op = Op::Empty;
        if (version < 14 && op >= Op::Cycle) op = Op::Empty;
        if (version == 3 && op_str == "FX") op = Op::Control;
        if (version < 3) op = op_str == "OUTPUT" ? Op::Note : op == Op::Note ? Op::Empty : op;
        // Format 10 pulses carried four values. Only their pitch is kept, so the
        // operators that worked on the others go; pulses run through the gaps.
        if (version == 10) {
            const bool shapes = op == Op::Add || op == Op::Mult || op == Op::Mod || op == Op::Count || op == Op::Random || op == Op::Drunk;
            long long on = 0;
            if (shapes && !get_int(c, "on", 0, 3, on, err)) {
                err = where + err;
                return false;
            }
            if (op_str == "PATCH" || on != 0) continue;
        }
        if (op == Op::Empty) {
            err = where + "unknown op \"" + op_str + "\"";
            return false;
        }
        const char* d = mount_str.size() == 1 ? std::strchr("NESW", mount_str[0]) : nullptr;
        if (!d || !*d) {
            err = where + "bad mount \"" + mount_str + "\"";
            return false;
        }
        int mount = static_cast<int>(d - "NESW");
        const OpInfo& in = info(op);
        if (op == Op::Count && param == 0 && version < 10) param = 128; // pre-limit COUNT patches
        if (version == 1 && op == Op::Turn) {             // its heading becomes its mounting
            if (param < 0 || param > 3) {
                err = where + "TURN heading " + std::to_string(param) + " out of range";
                return false;
            }
            mount = static_cast<int>(param);
            param = 0;
        }
        // Before format 9 there were two shared FX targets (feedback, reverb
        // return) ahead of the part controls; format 3 had only those two.
        const OldRange range = version >= 10 ? OldRange{in.min, in.max} : old_range(op);
        // Formats before 12 had five controls per part.
        constexpr int kOldPartControls = 5;
        const int shared = version >= 9 ? static_cast<int>(kFxTargetCount) : 2;
        const int max = op != Op::Control || version >= 13 ? range.max
                        : version == 12 ? kControlCount - 1
                        : version == 3 ? 1 : shared + static_cast<int>(kPartCount) * kOldPartControls - 1;
        if (param < range.min || param > max) {
            err = where + "param " + std::to_string(param) + " out of range for " + in.name;
            return false;
        }
        if (op == Op::Control && version < 9)
            param = param == 0 ? static_cast<int>(DelayFeedback) : param == 1 ? static_cast<int>(ReverbLevel) : param - 2 + kFxTargetCount;
        if (op == Op::Control && version < 12 && param >= kFxTargetCount) {
            const int old = static_cast<int>(param) - kFxTargetCount;
            param = part_control(static_cast<Part>(old / kOldPartControls), static_cast<PartControl>(old % kOldPartControls));
        }
        if (version < 10) param = converted_param(op, static_cast<int>(param));
        Cell& cell = w.at(static_cast<int>(x), static_cast<int>(y));
        if (cell.op != Op::Empty) {
            err = where + "duplicate cell at " + std::to_string(x) + "," + std::to_string(y);
            return false;
        }
        cell = make_cell(op);
        cell.mount = static_cast<uint8_t>(mount);
        if (op == Op::Control && version < 13) { // one target, moved by any color: green now
            w.control(static_cast<int>(x), static_cast<int>(y), mount, static_cast<int>(param));
            continue;
        }
        cell.param = static_cast<int32_t>(param);
        cell.octave = static_cast<uint8_t>(octave);
        cell.option = static_cast<uint8_t>(option);
        if (plays_notes(op)) {
            cell.part = legacy_part(static_cast<int>(param));
            if (version >= 3) {
                long long part, length;
                if (!get_int(c, "part", 0, kPartCount - 1, part, err) || !get_int(c, "length", 0, 32, length, err)) {
                    err = where + err;
                    return false;
                }
                if (std::find(kNoteLengths.begin(), kNoteLengths.end(), length) == kNoteLengths.end()) {
                    err = where + "unsupported note length";
                    return false;
                }
                cell.part = static_cast<Part>(part);
                cell.length = static_cast<uint8_t>(length);
            }
        }
        if (chord) {
            long long voicing;
            if (!get_int(c, "voicing", 0, 1, voicing, err)) {
                err = where + err;
                return false;
            }
            if (voicing == 1) cell.morph = 26; // OPEN: the middle note an octave up
            chords.emplace_back(static_cast<int>(x), static_cast<int>(y));
        }
        if (find_setting(cell, Field::Span)) {
            long long span;
            if (!get_int(c, "span", kSpanMin, version >= 10 ? kSpanMax : 32, span, err)) {
                err = where + err;
                return false;
            }
            cell.span = static_cast<uint8_t>(span);
        }
        if (version >= 14 && op == Op::Paint) {
            long long fill;
            if (!get_int(c, "fill", 0, kPaintTrigCount - 1, fill, err)) {
                err = where + err;
                return false;
            }
            cell.fill = static_cast<uint8_t>(fill);
        }
        if (op == Op::Cycle || op == Op::Splash) {
            long long color;
            if (!get_int(c, "color", 0, kColorCount - 1, color, err)) {
                err = where + err;
                return false;
            }
            cell.emit.color = static_cast<Color>(color);
        }
        if (version >= 11 && (op == Op::Source || (op == Op::Paint && version < 14))) {
            long long color, trig;
            if (!get_int(c, "color", 0, version >= 13 ? kColorCount - 1 : version == 12 ? 3 : 2, color, err) || !get_int(c, "trig", 0, 1, trig, err)) {
                err = where + err;
                return false;
            }
            // Format 11 had LOUDNESS (1) and TIMBRE (2); TIMBRE does both now.
            if (version == 11 && color == 2) color = static_cast<int>(Color::Purple);
            if (op == Op::Paint) cell.param = static_cast<int32_t>(color), cell.fill = trig ? MakePlay : MakeSilent;
            else cell.emit = Signal(0, static_cast<Color>(color), trig != 0);
        }
        if (version == 10 && op == Op::Source) {
            std::string emit; // four digits, pitch first
            if (!get_str(c, "emit", emit, err)) {
                err = where + err;
                return false;
            }
            const int v = emit.empty() ? -1 : digit_value(emit[0]);
            if (v < 0) {
                err = where + "bad emit \"" + emit + "\"";
                return false;
            }
            cell.emit.value = static_cast<int8_t>(v);
        }
        if (version >= 7 && version != 10 && op == Op::Source) {
            long long emit;
            if (!get_int(c, "emit", version >= 11 ? 0 : -127, version >= 11 ? kTop : 127, emit, err)) {
                err = where + err;
                return false;
            }
            cell.emit.value = static_cast<int8_t>(floor_mod(emit, kDigits));
        }
        if (version >= (op == Op::Paint ? 12 : 7) && find_setting(cell, Field::Side)) {
            long long nudge;
            if (!get_int(c, "nudge", 0, 1, nudge, err)) {
                err = where + err;
                return false;
            }
            cell.nudge = static_cast<uint8_t>(nudge);
        }
        if (version >= 13) {
            if (plays_notes(op)) {
                long long pitch;
                if (!get_int(c, "pitch", 0, kTop, pitch, err)) {
                    err = where + err;
                    return false;
                }
                cell.pitch = static_cast<int8_t>(pitch);
                for (const MacroKey& m : kMacros) {
                    long long value;
                    if (c.obj.find(m.key) == c.obj.end()) continue;
                    if (!get_int(c, m.key, 0, kTop, value, err)) {
                        err = where + err;
                        return false;
                    }
                    cell.*m.value = static_cast<int8_t>(value);
                }
            }
            cell.listen = no_colors();
            const auto listen = c.obj.find("listen");
            if (listen != c.obj.end()) {
                for (const auto& entry : listen->second.obj) {
                    long long color;
                    if (chord && entry.first == "voicing") continue;
                    if (!get_int(listen->second, entry.first.c_str(), 0, kColorCount - 1, color, err)) {
                        err = where + err;
                        return false;
                    }
                    const Setting* match = nullptr;
                    for (const Setting& setting : settings(cell))
                        if (setting.listens && entry.first == field_key(setting.field)) match = &setting;
                    if (!match) {
                        err = where + "nothing called " + entry.first + " can listen";
                        return false;
                    }
                    cell.color(match->field) = static_cast<int8_t>(color);
                }
            }
        }
    }
    if (version < 15) convert_tracks(w, chords);
    out = std::move(w);
    if (file_version) *file_version = static_cast<int>(version);
    return true;
}

bool save_world(const std::string& path, const World& w, std::string& err) {
    const std::string json = world_to_json(w);
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) {
        err = std::string("open: ") + std::strerror(errno);
        return false;
    }
    const bool wrote = std::fwrite(json.data(), 1, json.size(), f) == json.size() && std::fflush(f) == 0 &&
                       fsync(fileno(f)) == 0;
    if (std::fclose(f) != 0 || !wrote) {
        err = std::string("write: ") + std::strerror(errno);
        std::remove(tmp.c_str());
        return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        err = std::string("rename: ") + std::strerror(errno);
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

bool load_world(const std::string& path, World& out, std::string& err, int* version) {
    err.clear();
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) {
        if (errno != ENOENT) err = std::string("open: ") + std::strerror(errno);
        return false;
    }
    std::string json;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0 && json.size() < (1u << 20)) json.append(buf, n);
    std::fclose(f);
    if (json.size() >= (1u << 20)) {
        err = "file too large";
        return false;
    }
    return world_from_json(json, out, err, version);
}

std::string slot_path(const std::string& autosave, int slot) {
    const std::string ext = ".json", tag = ".slot" + std::to_string(slot + 1) + ext;
    const bool has_ext = autosave.size() > ext.size() && autosave.compare(autosave.size() - ext.size(), ext.size(), ext) == 0;
    return (has_ext ? autosave.substr(0, autosave.size() - ext.size()) : autosave) + tag;
}

} // namespace spore
