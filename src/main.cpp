#include "machines.hpp"
#include "midi_out.hpp"
#include "sim.hpp"
#include "gui.hpp"
#include "tui.hpp"
#include "version.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace petri;

namespace {

void usage() {
    std::printf("petri %s\n", kVersion);
    std::puts("usage: petri gui [machine] [--midi | --mock]   standalone gamepad groovebox (default on the Brick)\n"
              "       petri jam [machine] [--mock]      terminal keyboard harness (default on desktop)\n"
              "       petri trace <machine> [ticks]      print deterministic note trace\n"
              "       petri machines                    list reference machines\n"
              "       petri --midi-list | --midi-test   MIDI output diagnostics\n"
              "       petri --version                    print the version");
}

const char* kRoot[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};

int trace(const Machine& m, long ticks) {
    Sim sim(m.world);
    uint64_t hash = 0xcbf29ce484222325ull;
    for (long t = 0; t < ticks; ++t) {
        if (t == 0 && m.inject) {
            Edit e{Edit::Inject};
            e.x = static_cast<int16_t>(m.cx);
            e.y = static_cast<int16_t>(m.cy);
            e.value = m.inject_dir;
            sim.queue(e);
        }
        const TickResult r = sim.step();
        hash = trace_hash(hash, r);
        if (r.notes.empty() && !r.dropped_pulses && !r.dropped_notes) continue;
        std::printf("%6llu", static_cast<unsigned long long>(r.tick));
        for (const Note& n : r.notes)
            std::printf("  ch%-2d %3d %s%d", n.channel + 1, n.pitch, kRoot[n.pitch % 12], n.pitch / 12 - 1);
        if (r.dropped_pulses || r.dropped_notes) std::printf("  [dropped pulses %u notes %u]", r.dropped_pulses, r.dropped_notes);
        std::printf("\n");
    }
    std::printf("trace hash %016llx (%ld ticks)\n", static_cast<unsigned long long>(hash), ticks);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    const auto all = machines();
    bool mock = false;
    bool midi = false;
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--mock") mock = true;
        else if (a == "--midi") midi = true;
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else if (a == "-v" || a == "--version") { std::printf("petri %s\n", kVersion); return 0; }
        else if (a == "--midi-list") return midi_list();
        else if (a == "--midi-test") {
            auto t = make_transport();
            return midi_test(*t);
        } else args.push_back(a);
    }
#ifdef PETRI_TARGET
    std::string cmd = "gui";
#else
    std::string cmd = "jam";
#endif
    if (!args.empty() && (args[0] == "gui" || args[0] == "jam" || args[0] == "trace" || args[0] == "machines")) {
        cmd = args[0];
        args.erase(args.begin());
    }
    // gui without a machine restores the autosaved patch; other commands default to "first".
    const std::string name = args.empty() ? (cmd == "gui" ? "" : "first") : args[0];
    const std::string extra = args.size() > 1 ? args[1] : "";
    if (cmd == "machines") {
        for (const Machine& m : all) std::printf("%-9s %s\n", m.name.c_str(), m.about.c_str());
        return 0;
    }
    const Machine* m = name.empty() ? &all[0] : find_machine(all, name);
    if (!m) {
        std::fprintf(stderr, "unknown machine: %s\n", name.c_str());
        return 2;
    }
    if (cmd == "trace") return trace(*m, extra.empty() ? 256 : std::strtol(extra.c_str(), nullptr, 10));
    if (cmd == "gui" && !midi) return run_gui(all, name, nullptr, mock);

    std::unique_ptr<Transport> t;
    if (mock) t = std::make_unique<MockTransport>();
    else t = make_transport();
    if (cmd == "gui") return run_gui(all, name, t.get());
    return run_jam(*m, *t);
}
