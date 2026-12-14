#include "decoder.h"

#include <stdio.h>

namespace {
std::string hexByte(uint8_t value) {
  char buf[5];
  snprintf(buf, sizeof(buf), "%02X", value);
  return buf;
}

const char *functionName(uint8_t mode, uint8_t function) {
  if (function == 0) return "none selected";
  if (function == 9) return "Inner Marker";
  if (mode == 1) {
    switch (function) {
      case 1: return "Extend Tongue";
      case 2: return "Set Tongue Lock";
      case 3: return "Rotate Bar";
      case 4: return "Set Rotate Lock";
    }
  } else if (mode == 2) {
    switch (function) {
      case 5: return "Rotate Bar";
      case 6: return "Set Rotate Lock";
      case 7: return "Retract Tongue";
      case 8: return "Set Tongue Lock";
    }
  }
  return "unknown";
}

std::string modeFunction(uint8_t mode, uint8_t function) {
  static const char *const modes[] = {"Off", "Fold", "Unfold", "Plant"};
  std::string result = "mode=";
  result += mode < 4 ? modes[mode] : "unknown";
  result += " (0x" + hexByte(mode) + ") function=0x" + hexByte(function);
  if (mode == 3) {
    result += " mask [inf]:";
    if (!function) result += " none";
    if (function & 0x01) result += " Bar Raise Limited;";
    if (function & 0x02) result += " Bar Raise Full;";
    if (function & 0x04) result += " Outer Markers Auto;";
    if (function & 0x08) result += " Outer Markers Manual;";
    if (function & 0x40) result += " left marker;";
    if (function & 0x80) result += " right marker;";
    if (function & 0x30) result += " unknown bits=0x" + hexByte(function & 0x30);
  } else if (mode == 1 || mode == 2 || function == 0) {
    result += " ";
    result += functionName(mode, function);
  }
  return result;
}

uint16_t le16(const uint8_t *bytes) {
  return static_cast<uint16_t>(bytes[0]) | (static_cast<uint16_t>(bytes[1]) << 8);
}

Decoded shortFrame() { return {true, false, "malformed: insufficient DLC"}; }
}

Decoded decodeFrame(const Frame &f) {
  if (!f.extended || f.remote) return {false, false, ""};
  if ((f.id & 0x1FFFFF00UL) == 0x18EEFF00UL) {
    if (f.dlc < 8) return shortFrame();
    std::string text = "Address claim source=0x" + hexByte(f.id & 0xFF) + " NAME=";
    for (unsigned i = 0; i < 8; ++i) {
      if (i) text += " ";
      text += hexByte(f.data[i]);
    }
    return {true, false, text};
  }
  switch (f.id) {
    case 0x10FF3428:
    case 0x10FF70C8:
      if (f.dlc < 2) return shortFrame();
      return {true, false, (f.id == 0x10FF70C8 ? "echo: " : "") +
                           modeFunction(f.data[0], f.data[1])};
    case 0x14FF3728: {
      if (f.dlc < 5) return shortFrame();
      uint16_t raw = le16(&f.data[2]);
      std::string text = "setpoint item=0x" + hexByte(f.data[0]);
      char buf[100];
      if (f.data[0] == 2) {
        snprintf(buf, sizeof(buf), " vac raw=%u %s%.2f inH2O [obs]", raw,
                 raw == 0 ? "off " : "", raw / 249.09);
      } else if (f.data[0] == 3) {
        snprintf(buf, sizeof(buf), " bulk raw=%u %s%lu [inf]", raw,
                 raw == 0 ? "off " : "", static_cast<unsigned long>(raw) * 6UL);
      } else {
        snprintf(buf, sizeof(buf), " unknown raw=%u%s", raw, raw == 0 ? " off" : "");
      }
      text += buf;
      text += " headland auto-off byte=0x" + hexByte(f.data[4]) + " [inf]";
      return {true, false, text};
    }
    case 0x10FF3928: {
      if (f.dlc < 1) return {true, true, "calibration command malformed: insufficient DLC"};
      const char *command = "unknown";
      switch (f.data[0]) {
        case 0x07: command = "start plant cal"; break;
        case 0x08: command = "wing drop cal"; break;
        case 0x09: command = "limited raise cal"; break;
        case 0x0B: command = "stop plant cal"; break;
      }
      return {true, true, "calibration command 0x" + hexByte(f.data[0]) + " " + command + " [obs]"};
    }
    case 0x10FF41C8: return {true, false, "calibration reply from 0xC8"};
    case 0x1CFF2F28: return {true, false, "periodic 50 ms from 0x28"};
    case 0x18FF3228: return {true, false, "periodic 500 ms from 0x28"};
    case 0x18FF3528:
      if (f.dlc < 2) return shortFrame();
      return {true, false, "periodic 1 s counter=" + std::to_string(le16(f.data))};
    case 0x10FF31C8: return {true, false, "periodic 50 ms from 0xC8"};
    case 0x18FF2BC8:
    case 0x18FF33A0:
      if (f.dlc < 1) return shortFrame();
      return {true, false, "status byte0=0x" + hexByte(f.data[0]) +
          (f.data[0] == 0 ? " normal" : f.data[0] == 2 ? " Pro 600 timeout [inf]" : " unknown")};
    case 0x0CD0FF26: return {true, false, "periodic 4 s from 0x26"};
    case 0x1CE6FF26: return {true, false, "periodic 1 s from 0x26"};
    case 0x18FF71A0:
    case 0x18FF71C8:
      return {true, false, "observed once ~10 s after Pro 600 frames stop [obs]"};
    default: return {false, false, ""};
  }
}

bool selftest(void (*report)(const char *)) {
  struct Case { Frame frame; const char *expected; bool known; bool warning; };
  const Case cases[] = {
    {{0x10FF3428, 2, {1, 1}, true, false}, "Fold (0x01) function=0x01 Extend Tongue", true, false},
    {{0x10FF3428, 2, {0, 0}, true, false}, "Off (0x00) function=0x00 none selected", true, false},
    {{0x10FF3428, 2, {1, 2}, true, false}, "Set Tongue Lock", true, false},
    {{0x10FF3428, 2, {1, 3}, true, false}, "Rotate Bar", true, false},
    {{0x10FF3428, 2, {1, 4}, true, false}, "Set Rotate Lock", true, false},
    {{0x10FF3428, 2, {1, 9}, true, false}, "Inner Marker", true, false},
    {{0x10FF3428, 2, {2, 5}, true, false}, "Rotate Bar", true, false},
    {{0x10FF3428, 2, {2, 6}, true, false}, "Set Rotate Lock", true, false},
    {{0x10FF3428, 2, {2, 7}, true, false}, "Retract Tongue", true, false},
    {{0x10FF3428, 2, {2, 8}, true, false}, "Set Tongue Lock", true, false},
    {{0x10FF3428, 2, {2, 9}, true, false}, "Inner Marker", true, false},
    {{0x10FF3428, 2, {3, 0xC5}, true, false}, "left marker; right marker;", true, false},
    {{0x10FF3428, 2, {3, 0x3F}, true, false}, "Outer Markers Manual; unknown bits=0x30", true, false},
    {{0x14FF3728, 5, {2, 0, 0xE9, 0x03, 1}, true, false}, "4.02 inH2O [obs]", true, false},
    {{0x14FF3728, 5, {3, 0, 10, 0, 0}, true, false}, "bulk raw=10 60 [inf]", true, false},
    {{0x14FF3728, 5, {2, 0, 0, 0, 0}, true, false}, "off 0.00", true, false},
    {{0x10FF3928, 1, {7}, true, false}, "start plant cal", true, true},
    {{0x10FF3928, 1, {8}, true, false}, "wing drop cal", true, true},
    {{0x10FF3928, 1, {9}, true, false}, "limited raise cal", true, true},
    {{0x10FF3928, 1, {11}, true, false}, "stop plant cal", true, true},
    {{0x10FF3928, 0, {}, true, false}, "insufficient DLC", true, true},
    {{0x10FF70C8, 2, {1, 4}, true, false}, "echo:", true, false},
    {{0x18FF3528, 2, {0x34, 0x12}, true, false}, "counter=4660", true, false},
    {{0x18FF33A0, 1, {2}, true, false}, "timeout [inf]", true, false},
    {{0x18EEFF28, 8, {0, 1, 2, 3, 4, 5, 6, 7}, true, false}, "NAME=00 01 02 03 04 05 06 07", true, false},
    {{0x10FF3428, 1, {1}, true, false}, "insufficient DLC", true, false},
    {{0x12345678, 0, {}, true, false}, "", false, false},
    {{0x10FF3428, 2, {1, 1}, false, false}, "", false, false},
    {{0x10FF3428, 2, {1, 1}, true, true}, "", false, false},
  };
  bool passed = true;
  for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    Decoded got = decodeFrame(cases[i].frame);
    if (got.known != cases[i].known || got.warning != cases[i].warning ||
        got.text.find(cases[i].expected) == std::string::npos) {
      char message[80];
      snprintf(message, sizeof(message), "SELFTEST FAIL case %u", i);
      report(message);
      passed = false;
    }
  }
  report(passed ? "SELFTEST PASS" : "SELFTEST FAILED");
  return passed;
}
