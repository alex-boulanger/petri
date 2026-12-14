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
        if (!read(o, "preset", 1, p.preset) || !read(o, "brightness", 100, p.brightness) ||
            !read(o, "decay", 100, p.decay) || !read(o, "level", 100, p.level) || !read(o, "mute", 1, mute) ||
            !read(o, "delay", 100, p.delay) || !read(o, "reverb", 100, p.reverb)) return false;
        p.mute = mute != 0;
        if (version >= 4 && (!read(o, "pan", 100, p.pan) || !read(o, "cutoff", 100, p.cutoff))) return false;
    }
    return true;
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
        std::snprintf(b, sizeof(b), "%s\n    {\"preset\": %u, \"brightness\": %u, \"decay\": %u, \"level\": %u, "
                      "\"mute\": %u, \"delay\": %u, \"reverb\": %u, \"pan\": %u, \"cutoff\": %u}",
                      i ? "," : "", p.preset, p.brightness, p.decay, p.level, p.mute, p.delay, p.reverb, p.pan, p.cutoff);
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
                std::snprintf(b, sizeof(b), ", \"part\": %u, \"length\": %u", c.part, c.length);
                s += b;
            }
            if (c.op == Op::Chord) {
                std::snprintf(b, sizeof(b), ", \"voicing\": %u", static_cast<unsigned>(c.voicing));
                s += b;
            }
            if (c.op == Op::Drunk) {
                std::snprintf(b, sizeof(b), ", \"span\": %u", c.span);
                s += b;
            }
            if (c.op == Op::Source) {
                std::snprintf(b, sizeof(b), ", \"emit\": %d", c.emit);
                s += b;
            }
            if (info(c.op).modulatable && nudgeable(c.op)) {
                std::snprintf(b, sizeof(b), ", \"nudge\": %u", c.nudge);
                s += b;
            }
            s += "}";
            first = false;
        }
    s += first ? "]\n}\n" : "\n  ]\n}\n";
    return s;
}

bool world_from_json(const std::string& json, World& out, std::string& err) {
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
        if (version < 5 && op == Op::Chord) op = Op::Empty;
        if (version < 6 && (op == Op::Meet || op == Op::Switch)) op = Op::Empty;
        if (version < 8 && op == Op::Drunk) op = Op::Empty;
        if (version == 3 && op_str == "FX") op = Op::Control;
        if (version < 3) op = op_str == "OUTPUT" ? Op::Note : op == Op::Note ? Op::Empty : op;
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
        if (op == Op::Count && param == 0) param = in.def; // pre-limit COUNT patches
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
        const int max = op != Op::Control || version >= 9 ? in.max
                        : version == 3                    ? 1
                                                          : 2 + static_cast<int>(kPartCount) * kPartControlCount - 1;
        if (param < in.min || param > max) {
            err = where + "param " + std::to_string(param) + " out of range for " + in.name;
            return false;
        }
        if (op == Op::Control && version < 9)
            param = param == 0 ? static_cast<int>(DelayFeedback) : param == 1 ? static_cast<int>(ReverbLevel) : param - 2 + kFxTargetCount;
        Cell& cell = w.at(static_cast<int>(x), static_cast<int>(y));
        if (cell.op != Op::Empty) {
            err = where + "duplicate cell at " + std::to_string(x) + "," + std::to_string(y);
            return false;
        }
        cell.op = op;
        cell.mount = static_cast<uint8_t>(mount);
        cell.param = static_cast<int32_t>(param);
        cell.octave = static_cast<uint8_t>(octave);
        cell.option = static_cast<uint8_t>(option);
        if (plays_notes(op)) {
            cell.part = legacy_part(static_cast<int>(param));
            if (version >= 3) {
                long long part, length;
                if (!get_int(c, "part", 0, part_count(op) - 1, part, err) || !get_int(c, "length", 0, 32, length, err)) {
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
        if (op == Op::Chord) {
            long long voicing;
            if (!get_int(c, "voicing", 0, kChordVoicingCount - 1, voicing, err)) {
                err = where + err;
                return false;
            }
            cell.voicing = static_cast<ChordVoicing>(voicing);
        }
        if (op == Op::Drunk) {
            long long span;
            if (!get_int(c, "span", kSpanMin, kSpanMax, span, err)) {
                err = where + err;
                return false;
            }
            cell.span = static_cast<uint8_t>(span);
        }
        if (version >= 7 && op == Op::Source) {
            long long emit;
            if (!get_int(c, "emit", kEmitMin, kEmitMax, emit, err)) {
                err = where + err;
                return false;
            }
            cell.emit = static_cast<int16_t>(emit);
        }
        if (version >= 7 && in.modulatable && nudgeable(op)) {
            long long nudge;
            if (!get_int(c, "nudge", 0, 1, nudge, err)) {
                err = where + err;
                return false;
            }
            cell.nudge = static_cast<uint8_t>(nudge);
        }
    }
    out = std::move(w);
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

bool load_world(const std::string& path, World& out, std::string& err) {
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
    return world_from_json(json, out, err);
}

std::string slot_path(const std::string& autosave, int slot) {
    const std::string ext = ".json", tag = ".slot" + std::to_string(slot + 1) + ext;
    const bool has_ext = autosave.size() > ext.size() && autosave.compare(autosave.size() - ext.size(), ext.size(), ext) == 0;
    return (has_ext ? autosave.substr(0, autosave.size() - ext.size()) : autosave) + tag;
}

} // namespace spore
