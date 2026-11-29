// Desktop transports: CoreMIDI virtual source on macOS, printing mock elsewhere.

#include "midi_out.hpp"

#include <cstdio>

#ifdef __APPLE__
#include <CoreMIDI/CoreMIDI.h>
#include <mach/mach_time.h>

namespace spore {
namespace {
// Publishes a virtual CoreMIDI source named "Spore" (select it as a MIDI
// input in Live, Logic, MIDI Monitor, ...). Same mechanism as the Mac bridge.
class CoreMidiTransport : public Transport {
public:
    CoreMidiTransport() {
        OSStatus s = MIDIClientCreate(CFSTR("Spore"), nullptr, nullptr, &client_);
        if (s == noErr) s = MIDISourceCreate(client_, CFSTR("Spore"), &source_);
        if (s != noErr) std::fprintf(stderr, "CoreMIDI: could not create source (%d)\n", static_cast<int>(s));
        ok_ = s == noErr;
    }
    ~CoreMidiTransport() override {
        if (source_) MIDIEndpointDispose(source_);
        if (client_) MIDIClientDispose(client_);
    }
    bool connected() const override { return ok_; }
    bool write(const uint8_t* bytes, size_t count) override {
        if (!ok_) return false;
        MIDIPacketList list;
        MIDIPacket* p = MIDIPacketListInit(&list);
        p = MIDIPacketListAdd(&list, sizeof(list), p, mach_absolute_time(), count, bytes);
        if (!p || MIDIReceived(source_, &list) != noErr) {
            ok_ = false;
            return false;
        }
        return true;
    }
    std::string name() const override { return "CoreMIDI Spore"; }

private:
    MIDIClientRef client_ = 0;
    MIDIEndpointRef source_ = 0;
    bool ok_ = false;
};
} // namespace

std::unique_ptr<Transport> make_transport() { return std::make_unique<CoreMidiTransport>(); }

int midi_list() {
    std::puts("CoreMIDI virtual source: Spore (exists while spore runs)");
    const ItemCount n = MIDIGetNumberOfDestinations();
    std::printf("%lu CoreMIDI destination(s) visible on this Mac\n", static_cast<unsigned long>(n));
    return 0;
}
} // namespace spore
#else
namespace spore {
std::unique_ptr<Transport> make_transport() {
    auto t = std::make_unique<MockTransport>();
    t->echo = true;
    return t;
}
int midi_list() {
    std::puts("Mock MIDI: no hardware endpoints on this host build");
    return 0;
}
} // namespace spore
#endif
