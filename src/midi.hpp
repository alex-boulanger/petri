#pragma once

#include <cstdint>
#include <string>

int midi_list();
int midi_test();
void midi_output_start();
void midi_output_poll();
void midi_output_stop();
int midi_output_kind(); // 0 disconnected, 1 ALSA USB, 2 Mac bridge, 3 desktop mock
std::string midi_output_name();
bool midi_output_send(uint8_t status, uint8_t data1, uint8_t data2);
