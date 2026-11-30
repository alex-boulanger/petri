#include "player.hpp"

#include <algorithm>

namespace spore {

int64_t Player::tick_ns() const { return 15'000'000'000LL / sim_.world().bpm; }

void Player::play(int64_t now) {
    if (playing_) return;
    midi_.clear_failure();
    playing_ = true;
    fault_.clear();
    recent_count_ = 0;
    next_tick_ = now; // resume at the next unprocessed tick, no catch-up
}

void Player::pause(const std::string& fault) {
    playing_ = false;
    if (!fault.empty()) fault_ = fault;
    midi_.silence();
    sim_.flush_edits(); // queued edits apply now; pending injections are discarded
}

void Player::panic() {
    playing_ = false;
    sim_.panic();
    midi_.panic();
}

void Player::reset() {
    playing_ = false;
    sim_.flush_edits(); // keep authored edits made just before Stop
    sim_.reset();
    midi_.panic();
    last_ = TickResult{};
}

int64_t Player::update(int64_t now) {
    midi_.service(now);
    if (playing_ && midi_.failed()) pause("MIDI write failed");
    while (playing_ && now >= next_tick_) {
        const int64_t len = tick_ns();
        const int64_t late = now - next_tick_;
        if (late > kMaxLagNs) {
            pause("Clock jump: paused");
            break;
        }
        last_ = sim_.step();
        dropped_pulses_ += last_.dropped_pulses;
        dropped_notes_ += last_.dropped_notes;
        if (late < len) {
            const int64_t off_at = next_tick_ + len * sim_.world().gate / 100;
            for (const Note& n : last_.notes) midi_.note_on(n.channel, n.pitch, off_at);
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
        if (midi_.failed()) pause("MIDI write failed");
    }
    const int64_t due = midi_.next_due();
    return playing_ ? std::min(next_tick_, due) : due;
}

} // namespace spore
