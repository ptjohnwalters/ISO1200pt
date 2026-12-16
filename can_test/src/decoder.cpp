#include "decoder.h"

#include <stdio.h>

bool isAddressClaim(uint32_t id) {
  return (id & 0x1FFFFF00UL) == 0x18EEFF00UL;
}

bool isTrackOnlyId(uint32_t id) {
  switch (id) {
    case 0x1CFF2F28: case 0x18FF3228: case 0x18FF3528:
    case 0x10FF31C8: case 0x18FF2BC8: case 0x18FF33A0:
    case 0x0CD0FF26: case 0x1CE6FF26:
      return true;
    default:
      return false;
  }
}

bool isKnownId(uint32_t id) {
  return isAddressClaim(id) || isTrackOnlyId(id) ||
         id == 0x10FF3428 || id == 0x14FF3728 ||
         id == 0x10FF3928 || id == 0x10FF70C8;
}

static void decodeMode(uint8_t mode, uint8_t function, LineOutput output) {
  char line[96];
  const char *name = "Unknown";
  switch (mode) {
    case 0: name = "Off"; break;
    case 1: name = "Fold"; break;
    case 2: name = "Unfold"; break;
    case 3: name = "Plant"; break;
  }
  snprintf(line, sizeof(line), "  mode=%s (0x%02X) function=0x%02X",
           name, mode, function);
  output(line);

  if (mode == 3) {
    struct MaskName { uint8_t mask; const char *name; };
    static const MaskName masks[] = {
      {0x01, "Bar Raise Limited"}, {0x02, "Bar Raise Full"},
      {0x04, "Outer Markers Auto"}, {0x08, "Outer Markers Manual"},
      {0x40, "left marker"}, {0x80, "right marker"}
    };
    if (function == 0) output("  Plant functions: none [inf]");
    for (const auto &item : masks) {
      if (function & item.mask) {
        snprintf(line, sizeof(line), "  %s [inf]", item.name);
        output(line);
      }
    }
    if (function & 0x30) {
      snprintf(line, sizeof(line), "  Unknown plant mask bits 0x%02X [inf]", function & 0x30);
      output(line);
    }
    return;
  }

  const char *functionName = nullptr;
  if (function == 0) functionName = "none";
  else if (mode == 1) {
    switch (function) {
      case 1: functionName = "Extend Tongue"; break;
      case 2: functionName = "Set Tongue Lock"; break;
      case 3: functionName = "Rotate Bar"; break;
      case 4: functionName = "Set Rotate Lock"; break;
      case 9: functionName = "Inner Marker"; break;
    }
  } else if (mode == 2) {
    switch (function) {
      case 5: functionName = "Rotate Bar"; break;
      case 6: functionName = "Set Rotate Lock"; break;
      case 7: functionName = "Retract Tongue"; break;
      case 8: functionName = "Set Tongue Lock"; break;
      case 9: functionName = "Inner Marker"; break;
    }
  }
  if (functionName) {
    snprintf(line, sizeof(line), "  function: %s", functionName);
    output(line);
  }
}

// Always report recognized calibration commands, even when decoded view is off.
void decodeFrame(const Frame &frame, bool details, LineOutput output) {
  if (frame.remote || frame.length > 8) return;
  char line[128];
  if (frame.id == 0x10FF3928 && frame.length >= 1) {
    const char *command = nullptr;
    switch (frame.data[0]) {
      case 0x07: command = "start plant cal"; break;
      case 0x08: command = "wing drop cal"; break;
      case 0x09: command = "limited raise cal"; break;
      case 0x0B: command = "stop plant cal"; break;
    }
    if (command) {
      snprintf(line, sizeof(line), "*** WARNING: calibration command: %s ***", command);
      output(line);
    }
  }
  if (!details) return;
  switch (frame.id) {
    case 0x10FF3428:
    case 0x10FF70C8:
      if (frame.length < 2) { output("  truncated mode/function frame"); return; }
      if (frame.id == 0x10FF70C8) output("  echo of 10FF3428:");
      decodeMode(frame.data[0], frame.data[1], output);
      return;
    case 0x14FF3728: {
      if (frame.length < 5) { output("  truncated fan setpoint frame"); return; }
      const uint16_t raw = frame.data[2] | (uint16_t(frame.data[3]) << 8);
      const char *type = frame.data[0] == 2 ? "vac" : frame.data[0] == 3 ? "bulk" : "unknown";
      snprintf(line, sizeof(line), "  fan type=%s (0x%02X) raw=%u headland auto-off=0x%02X [inf]",
               type, frame.data[0], raw, frame.data[4]);
      output(line);
      if (raw == 0) output("  setpoint: off");
      else if (frame.data[0] == 2) {
        snprintf(line, sizeof(line), "  vac setpoint: %.2f inH2O", raw / 249.09);
        output(line);
      } else if (frame.data[0] == 3) {
        snprintf(line, sizeof(line), "  bulk setpoint: %lu [inf]", static_cast<unsigned long>(raw) * 6);
        output(line);
      }
      return;
    }
    case 0x10FF3928:
      if (frame.length < 1) output("  truncated calibration frame");
      else {
        snprintf(line, sizeof(line), "  calibration command=0x%02X", frame.data[0]);
        output(line);
      }
      return;
    default:
      if (isAddressClaim(frame.id)) {
        if (frame.length != 8) { output("  truncated address claim NAME"); return; }
        snprintf(line, sizeof(line),
                 "  address claim source=0x%02lX NAME=%02X %02X %02X %02X %02X %02X %02X %02X (wire order)",
                 static_cast<unsigned long>(frame.id & 0xFF),
                 frame.data[0], frame.data[1], frame.data[2], frame.data[3],
                 frame.data[4], frame.data[5], frame.data[6], frame.data[7]);
        output(line);
      }
  }
}

void selftest(LineOutput output) {
  output("--- decoder selftest (synthetic frames; no CAN I/O) ---");
  const Frame samples[] = {
    {0x10FF3428, 2, {1, 3}, false},
    {0x10FF3428, 2, {3, 0xC5}, false},
    {0x14FF3728, 5, {2, 0, 0xE9, 0x03, 1}, false},
    {0x14FF3728, 5, {3, 0, 10, 0, 0}, false},
    {0x10FF3928, 1, {7}, false},
    {0x10FF70C8, 2, {2, 7}, false},
    {0x18EEFF28, 8, {0, 1, 2, 3, 4, 5, 6, 7}, false}
  };
  for (const auto &frame : samples) {
    char line[32];
    snprintf(line, sizeof(line), "sample ID=%08lX", static_cast<unsigned long>(frame.id));
    output(line);
    decodeFrame(frame, true, output);
  }
  output("--- end decoder selftest ---");
}
