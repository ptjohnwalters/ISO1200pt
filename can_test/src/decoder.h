#pragma once

#include <stdint.h>

// This representation and decoder do not depend on Arduino or CAN hardware.
struct Frame {
  uint32_t id;
  uint8_t length;
  uint8_t data[8];
  bool remote;
};

using LineOutput = void (*)(const char *);

bool isKnownId(uint32_t id);
bool isTrackOnlyId(uint32_t id);
bool isAddressClaim(uint32_t id);
void decodeFrame(const Frame &frame, bool details, LineOutput output);
void selftest(LineOutput output);
