#include "sequencer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace seq {
namespace {
constexpr int scales[4][7] = {
    {0, 2, 3, 5, 7, 8, 10},
    {0, 2, 4, 5, 7, 9, 11},
    {0, 2, 3, 5, 7, 9, 10},
    {0, 3, 5, 7, 10, 0, 0},
};
long double step_ns(int tempo) { return 60000000000.0L / (tempo * 4); }
int wrap(int value, int size) { return (value % size + size) % size; }
}

void Events::push(int status, int data1, int data2) {
    if (count < static_cast<int>(data.size()))
        data[count++] = {static_cast<uint8_t>(status), static_cast<uint8_t>(data1), static_cast<uint8_t>(data2)};
}

int scale_size(int scale) { return scale == 3 ? 5 : 7; }
int scale_interval(int scale, int degree) { return scales[scale][degree % scale_size(scale)]; }
int midi_note(const Params& p, int degree) {
    return 12 * (p.octave + 1) + p.root + scale_interval(p.scale, degree);
}

Engine::Engine(uint32_t seed) : rng_(seed ? seed : 0x6d2b79f5u) { generate_all(); }

uint32_t Engine::random() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

bool Engine::chance(int percent) {
    if (percent == 0) return false;
    if (percent == 100) return true;
    return random() % 100 < static_cast<uint32_t>(percent);
}

int Engine::sample_step() {
    return chance(state_.params.density) ? static_cast<int>(random() % scale_size(state_.params.scale)) : -1;
}

void Engine::generate_all() {
    for (int i = 0; i < 16; ++i) {
        const int value = sample_step();
        state_.changed[i] = value != state_.pattern[i];
        state_.pattern[i] = value;
    }
}

void Engine::mutate_active() {
    state_.changed.fill(false);
    if (state_.locked) return;
    for (int i = 0; i < state_.params.length; ++i) {
        if (chance(state_.params.mutation)) {
            const int value = sample_step();
            state_.changed[i] = value != state_.pattern[i];
            state_.pattern[i] = value;
        }
    }
}

void Engine::boundary() {
    if (state_.pending_length) {
        state_.params.length = state_.pending_length;
        state_.pending_length = 0;
    }
    if (state_.pending_gen) {
        generate_all();
        state_.pending_gen = false;
    } else {
        mutate_active();
    }
    ++state_.cycle;
    next_index_ = 0;
}

void Engine::release(Events& out) {
    if (active_note_ >= 0) {
        out.push(0x80 | active_channel_, active_note_, 0);
        active_note_ = -1;
        active_channel_ = -1;
    }
    note_off_ns_ = -1;
}

void Engine::stop(Events& out, bool apply_pending) {
    release(out);
    state_.playing = false;
    state_.playhead = -1;
    state_.cycle = 0;
    next_index_ = 0;
    if (state_.pending_length) {
        state_.params.length = state_.pending_length;
        state_.pending_length = 0;
    }
    if (apply_pending && state_.pending_gen) generate_all();
    state_.pending_gen = false;
}

void Engine::toggle_play(int64_t now_ns, Events& out) {
    if (state_.playing) { stop(out, true); return; }
    if (cleanup_pending_) return;
    state_.playing = true;
    state_.cycle = 1;
    next_index_ = 0;
    next_step_ns_ = now_ns;
    tick(now_ns, out);
}

void Engine::generate() {
    if (state_.playing) state_.pending_gen = true;
    else generate_all();
}

void Engine::toggle_lock() { state_.locked = !state_.locked; }

void Engine::edit(Param param, int delta, Events& out) {
    auto& p = state_.params;
    switch (param) {
    case Param::Tempo: p.tempo = std::clamp(p.tempo + delta, 40, 200); break;
    case Param::Length: {
        int& length = state_.playing ? state_.pending_length : p.length;
        length = std::clamp((length ? length : p.length) + delta, 1, 16);
        break;
    }
    case Param::Density: p.density = std::clamp(p.density + delta * 5, 0, 100); break;
    case Param::Mutate: p.mutation = std::clamp(p.mutation + delta * 5, 0, 100); break;
    case Param::Gate: p.gate = std::clamp(p.gate + delta * 5, 10, 90); break;
    case Param::Root: p.root = wrap(p.root + delta, 12); break;
    case Param::Scale: p.scale = wrap(p.scale + delta, 4); break;
    case Param::Octave: p.octave = std::clamp(p.octave + delta, 2, 6); break;
    case Param::Channel:
        release(out);
        p.channel = std::clamp(p.channel + delta, 1, 16);
        break;
    }
}

void Engine::cleanup(Events& out) {
    for (int ch = 0; ch < 16; ++ch) {
        if (!used_channels_[ch]) continue;
        out.push(0xB0 | ch, 123, 0);
        out.push(0xB0 | ch, 120, 0);
    }
    used_channels_.fill(false);
    cleanup_pending_ = false;
}

void Engine::panic(Events& out) {
    stop(out, false);
    cleanup(out);
}

void Engine::disconnect() {
    Events ignored;
    stop(ignored, false);
    cleanup_pending_ = true;
}

void Engine::tick(int64_t now_ns, Events& out) {
    if (!state_.playing) return;
    if (note_off_ns_ >= 0 && now_ns >= note_off_ns_) release(out);
    if (now_ns < next_step_ns_) return;
    const long double duration = step_ns(state_.params.tempo);
    if (now_ns >= next_step_ns_ + duration) {
        const uint64_t missed = static_cast<uint64_t>(std::ceil((now_ns - next_step_ns_) / duration));
        state_.skipped_steps += missed;
        if (next_index_ + missed >= static_cast<uint64_t>(state_.params.length)) {
            const auto until_boundary = static_cast<uint64_t>(state_.params.length - next_index_);
            boundary();
            next_index_ = static_cast<int>((missed - until_boundary) % state_.params.length);
        } else {
            next_index_ += static_cast<int>(missed);
        }
        next_step_ns_ += missed * duration;
        if (now_ns < next_step_ns_) return;
    }
    if (next_index_ >= state_.params.length) boundary();
    state_.playhead = next_index_;
    const int degree = state_.pattern[next_index_++];
    if (degree >= 0) {
        const int note = midi_note(state_.params, degree);
        const int channel = state_.params.channel - 1;
        out.push(0x90 | channel, note, 100);
        active_note_ = note;
        active_channel_ = channel;
        used_channels_[channel] = true;
        note_off_ns_ = next_step_ns_ + duration * state_.params.gate / 100;
    }
    next_step_ns_ += duration;
}

int64_t Engine::next_deadline_ns() const {
    if (!state_.playing) return std::numeric_limits<int64_t>::max();
    long double next = next_step_ns_;
    if (note_off_ns_ >= 0) next = std::min(next, note_off_ns_);
    return static_cast<int64_t>(std::ceil(next));
}

} // namespace seq
