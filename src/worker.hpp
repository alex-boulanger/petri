#pragma once

#include "sequencer.hpp"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

enum class Action { Play, Generate, Lock, Panic, Edit, Exit };

struct Command {
    Action action = Action::Edit;
    seq::Param param = seq::Param::Tempo;
    int delta = 0;
};

struct Snapshot {
    seq::State sequence;
    int output_kind = 0;
    std::string output_name = "NONE";
};

class Worker {
public:
    explicit Worker(uint32_t seed);
    ~Worker();
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    void send(Command command);
    Snapshot snapshot() const;
    void stop();

private:
    void run(uint32_t seed);
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Command> commands_;
    Snapshot snapshot_;
    std::thread thread_;
    bool stopped_ = false;
};
