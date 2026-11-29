#include "worker.hpp"
#include "midi.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <limits>
#include <array>

namespace {
int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
}

Worker::Worker(uint32_t seed) : thread_(&Worker::run, this, seed) {}
Worker::~Worker() { stop(); }

void Worker::send(Command command) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (stopped_) return;
    if (commands_.size() == 64 && command.action == Action::Edit) return;
    cv_.wait(lock, [this] { return commands_.size() < 64 || stopped_; });
    if (stopped_) return;
    commands_.push_back(command);
    cv_.notify_one();
}

Snapshot Worker::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

void Worker::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopped_) return;
        stopped_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void Worker::run(uint32_t seed) {
    seq::Engine engine(seed);
    midi_output_start();
    int last_kind = midi_output_kind();
    uint64_t last_skipped = 0;
    bool running = true;
    while (running) {
        midi_output_poll();
        int kind = midi_output_kind();
        if (kind != last_kind) {
            if (last_kind && engine.state().playing) engine.disconnect();
            if (kind) {
                seq::Events cleanup;
                engine.cleanup(cleanup);
                for (int i = 0; i < cleanup.count; ++i) {
                    const auto& m = cleanup.data[i];
                    if (!midi_output_send(m.status, m.data1, m.data2)) break;
                }
            }
            last_kind = midi_output_kind();
        }

        std::array<Command, 65> commands{};
        int command_count = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& command : commands_) commands[command_count++] = command;
            commands_.clear();
            cv_.notify_all();
            if (stopped_) commands[command_count++] = {Action::Exit};
        }
        auto dispatch = [&](const seq::Events& events) {
            for (int i = 0; i < events.count; ++i) {
                const auto& m = events.data[i];
                if (!midi_output_send(m.status, m.data1, m.data2)) {
                    engine.disconnect();
                    last_kind = 0;
                    break;
                }
            }
        };
        for (int c = 0; c < command_count; ++c) {
            const auto& command = commands[c];
            seq::Events events;
            switch (command.action) {
            case Action::Play:
                if (midi_output_kind() || engine.state().playing) engine.toggle_play(now_ns(), events);
                break;
            case Action::Generate: engine.generate(); break;
            case Action::Lock: engine.toggle_lock(); break;
            case Action::Panic: engine.panic(events); break;
            case Action::Edit: engine.edit(command.param, command.delta, events); break;
            case Action::Exit: engine.panic(events); running = false; break;
            }
            dispatch(events);
            if (!running) break;
        }
        if (running) {
            seq::Events events;
            engine.tick(now_ns(), events);
            dispatch(events);
        }
        if (engine.state().skipped_steps != last_skipped) {
            last_skipped = engine.state().skipped_steps;
            std::fprintf(stderr, "scheduler skipped steps: %llu\n", static_cast<unsigned long long>(last_skipped));
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot_ = {engine.state(), midi_output_kind(), midi_output_name()};
        }
        if (!running) break;
        const int64_t deadline = std::min(engine.next_deadline_ns(), now_ns() + 100000000);
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait_until(lock, std::chrono::steady_clock::time_point(std::chrono::nanoseconds(deadline)),
                       [this] { return !commands_.empty() || stopped_; });
    }
    midi_output_stop();
}
