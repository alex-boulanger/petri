#include <CoreMIDI/CoreMIDI.h>
#include <mach/mach_time.h>

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static volatile sig_atomic_t running = 1;
static void stop(int signum) { (void)signum; running = 0; }

static void publish(MIDIEndpointRef source, const uint8_t bytes[3]) {
    MIDIPacketList packets;
    MIDIPacket *packet = MIDIPacketListInit(&packets);
    packet = MIDIPacketListAdd(&packets, sizeof(packets), packet, mach_absolute_time(), 3, bytes);
    if (!packet || MIDIReceived(source, &packets) != noErr)
        fprintf(stderr, "CoreMIDI send failed\n");
}

static int connect_brick(void) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(19876);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    struct timeval timeout = {.tv_sec = 1, .tv_usec = 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    return fd;
}

int main(void) {
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
    MIDIClientRef client = 0;
    MIDIEndpointRef source = 0;
    OSStatus status = MIDIClientCreate(CFSTR("GEN-BRICK bridge"), NULL, NULL, &client);
    if (status == noErr) status = MIDISourceCreate(client, CFSTR("GEN-BRICK"), &source);
    if (status != noErr) {
        fprintf(stderr, "Could not create CoreMIDI source: %d\n", (int)status);
        if (client) MIDIClientDispose(client);
        return 1;
    }
    puts("CoreMIDI source GEN-BRICK ready; waiting for Pak");
    fflush(stdout);
    while (running) {
        int fd = connect_brick();
        if (fd < 0) { sleep(1); continue; }
        int received = 0;
        int active_note[16];
        int used_channel[16] = {0};
        for (int channel = 0; channel < 16; ++channel) active_note[channel] = -1;
        uint8_t bytes[3];
        size_t used = 0;
        while (running) {
            ssize_t n = recv(fd, bytes + used, sizeof(bytes) - used, 0);
            if (n > 0) {
                used += (size_t)n;
                if (used == sizeof(bytes)) {
                    if (!received) { puts("Brick MIDI stream connected"); received = 1; }
                    publish(source, bytes);
                    const int channel = bytes[0] & 15;
                    const int kind = bytes[0] & 0xf0;
                    if (kind == 0x90 && bytes[2]) {
                        active_note[channel] = bytes[1];
                        used_channel[channel] = 1;
                    } else if (kind == 0x80 || (kind == 0x90 && !bytes[2])) {
                        if (active_note[channel] == bytes[1]) active_note[channel] = -1;
                    }
                    printf("%02X %02X %02X\n", bytes[0], bytes[1], bytes[2]);
                    fflush(stdout);
                    used = 0;
                }
            } else if (n == 0) break;
            else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) break;
        }
        close(fd);
        if (received) {
            for (int channel = 0; channel < 16; ++channel) {
                if (!used_channel[channel]) continue;
                if (active_note[channel] >= 0) {
                    const uint8_t off[] = {(uint8_t)(0x80 | channel), (uint8_t)active_note[channel], 0};
                    publish(source, off);
                }
                const uint8_t all_off[] = {(uint8_t)(0xB0 | channel), 123, 0};
                const uint8_t all_sound_off[] = {(uint8_t)(0xB0 | channel), 120, 0};
                publish(source, all_off);
                publish(source, all_sound_off);
            }
        }
        if (running) {
            if (received) puts("Brick disconnected; waiting for Pak");
            fflush(stdout);
            sleep(1);
        }
    }
    MIDIEndpointDispose(source);
    MIDIClientDispose(client);
    return 0;
}
