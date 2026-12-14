#pragma once

#include <stdint.h>
#include <string>

struct Frame {
  uint32_t id;
  uint8_t dlc;
  uint8_t data[8];
  bool extended;
  bool remote;
};

struct Decoded {
  bool known;
  bool warning;
  std::string text;
};

// Pure decoding: never accesses the CAN controller or alters tracking state.
Decoded decodeFrame(const Frame &frame);
bool selftest(void (*report)(const char *));
