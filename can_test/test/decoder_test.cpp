#include "../src/decoder.h"

#include <assert.h>
#include <string>

static std::string result;
static void capture(const char *line) { result += std::string(line) + '\n'; }
static bool has(const char *text) { return result.find(text) != std::string::npos; }
static void run(const Frame &frame, bool details = true) {
  result.clear();
  decodeFrame(frame, details, capture);
}

int main() {
  run({0x10FF3428, 2, {1, 3}, false});
  assert(has("Fold") && has("Rotate Bar"));
  run({0x10FF3428, 2, {2, 7}, false});
  assert(has("Unfold") && has("Retract Tongue"));
  run({0x10FF3428, 2, {3, 0xC5}, false});
  assert(has("Bar Raise Limited") && has("Outer Markers Auto") &&
         has("left marker") && has("right marker") && !has("Bar Raise Full"));
  run({0x10FF3428, 1, {3}, false});
  assert(has("truncated"));
  run({0x10FF70C8, 2, {1, 1}, false});
  assert(has("echo") && has("Extend Tongue"));

  run({0x14FF3728, 5, {2, 0, 0xE9, 0x03, 1}, false});
  assert(has("vac") && has("raw=1001") && has("4.02 inH2O") && has("auto-off=0x01"));
  run({0x14FF3728, 5, {3, 0, 0xFF, 0xFF, 0}, false});
  assert(has("bulk") && has("393210 [inf]"));
  run({0x14FF3728, 5, {2, 0, 0, 0, 0}, false});
  assert(has("vac") && has("off"));
  run({0x14FF3728, 4, {2, 0, 1, 0}, false});
  assert(has("truncated"));

  for (uint8_t command : {uint8_t(7), uint8_t(8), uint8_t(9), uint8_t(0x0B)}) {
    run({0x10FF3928, 1, {command}, false}, false);
    assert(has("WARNING"));
  }
  run({0x10FF3928, 0, {}, false});
  assert(!has("WARNING") && has("truncated"));
  run({0x10FF3928, 1, {7}, true});
  assert(result.empty());
  run({0x18EEFF28, 8, {0, 1, 2, 3, 4, 5, 6, 7}, false});
  assert(has("source=0x28") && has("00 01 02 03 04 05 06 07"));
  run({0x18EEFF28, 7, {}, false});
  assert(has("truncated"));
  assert(isKnownId(0x18EEFFAA) && isTrackOnlyId(0x18FF2BC8));
  assert(!isKnownId(0x18EEFE28) && !isTrackOnlyId(0x10FF3428));
  result.clear();
  selftest(capture);
  assert(has("synthetic frames") && has("WARNING") && has("end decoder selftest"));
}
