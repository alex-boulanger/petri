#include "player.hpp"
#include "audio.hpp"

#include <algorithm>

namespace petri {

int64_t Player::tick_ns() const { return 15'000'000'000LL / sim_.world().bpm; }

void Player::play(int64_t now) {
    if (playing_) return;
    if (midi_) midi_->clear_failure();
    playing_ = true;
    fault_.clear();
    recent_count_ = 0;
    sent_bpm_ = 0;
    next_tick_ = now; // resume at the next unprocessed tick, no catch-up
}

void Player::pause(const std::string& fault) {
    playing_ = false;
    if (!fault.empty()) fault_ = fault;
    if (midi_) midi_->silence();
    if (audio_) {
        audio_->silence(false);
        sent_bpm_ = 0;
    }
    sim_.flush_edits(); // queued edits apply now; pending injections are discarded
}

void Player::panic() {
    playing_ = false;
    sim_.panic();
    if (midi_) midi_->panic();
    if (audio_) audio_->silence(true);
    live_controls_.fill(-1);
    sent_bpm_ = 0;
}

void Player::reset() {
    playing_ = false;
    sim_.flush_edits(); // keep authored edits made just before Stop
    sim_.reset();
    if (midi_) midi_->panic();
    if (audio_) audio_->silence(true);
    live_controls_.fill(-1);
    sent_bpm_ = 0;
    last_ = TickResult{};
}

int Player::control_value(int target) const {
    return live_controls_[target] < 0 ? sim_.world().sound.control(target) : live_controls_[target];
}

void Player::edit_control(int target, int delta) {
    SoundSettings sound = sim_.world().sound;
    sound.control(target) = static_cast<uint8_t>(std::clamp(control_value(target) + delta, 0, 100));
    sim_.set_sound(sound);
    live_controls_[target] = -1;
}

bool Player::publish_audio(const TickResult* tick) {
    if (audio_->sample_rate() == 0) return true;
    const World& w = sim_.world();
    SoundSettings sound = w.sound;
    for (int i = 0; i < kControlCount; ++i)
        if (live_controls_[i] >= 0) sound.control(i) = static_cast<uint8_t>(live_controls_[i]);
    if ((!tick || tick->notes.empty()) && sound == sent_sound_ && sound.solo == sent_sound_.solo && w.bpm == sent_bpm_)
        return true;
    if (!audio_->submit(sound, w.bpm, w.gate, tick)) return false;
    sent_sound_ = sound;
    sent_bpm_ = w.bpm;
    return true;
}

int64_t Player::update(int64_t now) {
    if (midi_) {
        midi_->service(now);
        if (playing_ && midi_->failed()) pause("MIDI write failed");
    }
    while (playing_ && now >= next_tick_) {
        const int64_t len = tick_ns();
        const int64_t late = now - next_tick_;
        if (late > kMaxLagNs) {
            pause("Clock jump: paused");
            break;
        }
        last_ = sim_.step(audio_ != nullptr);
        if (audio_) {
            for (size_t i = 0; i < live_controls_.size(); ++i)
                if (last_.controls[i] >= 0) live_controls_[i] = last_.controls[i];
        }
        dropped_pulses_ += last_.dropped_pulses;
        dropped_notes_ += last_.dropped_notes;
        if (late < len) {
            if (midi_) {
                for (const Note& n : last_.notes) {
                    const int64_t duration = n.length ? len * n.length : len * sim_.world().gate / 100;
                    // TIMBRE is also how hard a note is played: I (18) is the
                    // normal 100, Z is 127.
                    const int velocity = n.timbre < 0 ? 100 : n.timbre <= 18 ? std::max(1, n.timbre * 100 / 18)
                                                              : 100 + (n.timbre - 18) * 27 / 17;
                    midi_->note_on(n.channel, n.pitch, next_tick_ + duration, static_cast<uint8_t>(velocity));
                }
            }
            if (audio_ && !publish_audio(&last_)) pause("Audio queue full: paused");
        } else {
            // Missed a whole tick: keep the simulation deterministic but drop
            // its Note Ons rather than bursting late notes.
            ++misses_;
            if (recent_count_ == kMaxMissesInWindow + 1) {
                std::copy(recent_ + 1, recent_ + recent_count_, recent_);
                --recent_count_;
            }
            recent_[recent_count_++] = now;
            if (recent_count_ > kMaxMissesInWindow && now - recent_[0] <= kMissWindowNs)
                pause("Sustained timing lag: paused");
        }
        next_tick_ += len;
        if (midi_ && midi_->failed()) pause("MIDI write failed");
    }
    if (audio_ && !publish_audio(nullptr) && playing_) pause("Audio queue full: paused");
    const int64_t due = midi_ ? midi_->next_due() : INT64_MAX;
    return playing_ ? std::min(next_tick_, due) : due;
}

} // namespace petri
