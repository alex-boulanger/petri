#include "../src/sequencer.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace seq;

void edit_n(Engine& engine, Param param, int count) {
    Events events;
    const int delta = count < 0 ? -1 : 1;
    for (int i = 0; i < (count < 0 ? -count : count); ++i) engine.edit(param, delta, events);
}

int main() {
    Engine a(42), b(42);
    assert(a.state().pattern == b.state().pattern);
    edit_n(a, Param::Density, -13);
    a.generate();
    for (int degree : a.state().pattern) assert(degree == -1);
    edit_n(a, Param::Density, 20);
    a.generate();
    for (int degree : a.state().pattern) assert(degree >= 0 && degree < 7);

    Params p;
    assert(midi_note(p, 0) == 60);
    p.root = 11; p.octave = 6; p.scale = 3;
    assert(midi_note(p, 4) == 105);
    assert(midi_note(p, 5) == midi_note(p, 0));

    Engine clock(99);
    edit_n(clock, Param::Density, 7);
    clock.generate();
    Events events;
    clock.toggle_play(0, events);
    assert(events.count == 1 && (events.data[0].status & 0xf0) == 0x90);
    const int first_note = events.data[0].data1;
    events = {};
    assert(clock.next_deadline_ns() == 62500000);
    clock.tick(62500000, events);
    assert(events.count == 1 && events.data[0].status == 0x80 && events.data[0].data1 == first_note);
    events = {};
    assert(clock.next_deadline_ns() == 125000000);
    clock.tick(125000000, events);
    assert(events.count == 1 && (events.data[0].status & 0xf0) == 0x90);
    events = {};
    clock.edit(Param::Channel, 1, events);
    assert(events.count == 1 && events.data[0].status == 0x80);
    events = {};
    clock.tick(250000000, events);
    assert(events.count == 1 && events.data[0].status == 0x91);
    clock.panic(events);
    assert(events.count >= 5); // note off plus cleanup on both used channels

    Engine phase(123);
    edit_n(phase, Param::Density, 7);
    phase.generate();
    events = {};
    phase.toggle_play(0, events);
    phase.edit(Param::Tempo, -60, events);
    assert(phase.next_deadline_ns() == 62500000);
    events = {};
    phase.tick(125000000, events);
    assert(phase.next_deadline_ns() == 250000000); // gate at 50% of a 250 ms step
    events = {};
    phase.tick(1000000000, events);
    assert(events.count <= 1 && phase.state().skipped_steps > 0);
    assert(phase.next_deadline_ns() > 1000000000);

    Engine late(5);
    edit_n(late, Param::Density, 7);
    late.generate();
    events = {};
    late.toggle_play(0, events);
    events = {};
    late.tick(250000000, events); // 125 ms was missed; 250 ms is still due
    assert(late.state().skipped_steps == 1);
    assert(late.state().playhead == 2);
    assert(events.count == 2 && events.data[0].status == 0x80 && events.data[1].status == 0x90);

    Engine loop(7), reference(7);
    edit_n(loop, Param::Density, 7);
    edit_n(reference, Param::Density, 7);
    loop.generate(); reference.generate();
    edit_n(loop, Param::Length, -15);
    edit_n(reference, Param::Length, -15);
    loop.toggle_lock();
    events = {};
    loop.toggle_play(0, events);
    const auto frozen = loop.state().pattern;
    events = {};
    loop.tick(125000000, events);
    assert(loop.state().pattern == frozen && loop.state().cycle == 2);
    loop.generate(); loop.generate();
    assert(loop.state().pending_gen);
    reference.generate();
    events = {};
    loop.tick(250000000, events);
    assert(loop.state().pattern == reference.state().pattern);
    assert(!loop.state().pending_gen && loop.state().cycle == 3);
    edit_n(loop, Param::Length, 1);
    assert(loop.state().params.length == 1 && loop.state().pending_length == 2);
    events = {};
    loop.tick(375000000, events);
    assert(loop.state().params.length == 2 && loop.state().pending_length == 0);
    loop.generate();
    events = {};
    loop.toggle_play(400000000, events);
    assert(!loop.state().playing && !loop.state().pending_gen);

    Engine mutate(8128), regenerated(8128);
    edit_n(mutate, Param::Density, 7);
    edit_n(regenerated, Param::Density, 7);
    mutate.generate(); regenerated.generate();
    edit_n(mutate, Param::Mutate, 17); // 100%, every step resampled
    events = {};
    mutate.toggle_play(0, events);
    for (int i = 1; i <= 16; ++i) {
        events = {};
        mutate.tick(static_cast<int64_t>(i) * 125000000, events);
    }
    regenerated.generate();
    assert(mutate.state().pattern == regenerated.state().pattern);
    const auto stable = mutate.state().pattern;
    edit_n(mutate, Param::Mutate, -20);
    for (int i = 17; i <= 32; ++i) {
        events = {};
        mutate.tick(static_cast<int64_t>(i) * 125000000, events);
    }
    assert(mutate.state().pattern == stable);
    edit_n(mutate, Param::Scale, 3);
    assert(mutate.state().pattern == stable);
    for (int degree : stable) assert(midi_note(mutate.state().params, degree) >= 0 &&
                                     midi_note(mutate.state().params, degree) <= 127);

    Engine drift(1);
    edit_n(drift, Param::Density, -13);
    drift.generate();
    edit_n(drift, Param::Tempo, 3);
    events = {};
    drift.toggle_play(0, events);
    assert(events.count == 0); // rests never emit Note On
    for (int i = 0; i < 10000; ++i) {
        events = {};
        drift.tick(drift.next_deadline_ns(), events);
        assert(events.count == 0);
    }
    const long double expected = 10001.0L * 60000000000.0L / (123 * 4);
    assert(std::fabs(static_cast<long double>(drift.next_deadline_ns()) - expected) < 1000);
    std::puts("sequencer tests passed");
}
