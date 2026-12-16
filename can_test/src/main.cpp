#include <Arduino.h>
#include <SPI.h>
#include <mcp2515.h>

#include <map>
#include <string.h>

#include "decoder.h"

#ifndef ENABLE_TX
#define ENABLE_TX 0
#endif
#if ENABLE_TX != 0
#error "This firmware is listen-only; ENABLE_TX must be 0"
#endif

static MCP2515 canController(5, 1000000, &SPI);
static bool rawView = false;
static bool decodedView = true;
static uint32_t lastPro600;
static bool pro600Lost = false;
static uint32_t lastSummary;
static uint32_t lastErrorPoll;
static uint8_t previousErrorFlags;
static uint32_t flagCounts[8] = {};
static uint32_t readErrors = 0;

struct IdState {
  Frame last;
  uint32_t lastSeen;
  uint32_t period;
  uint32_t count;
};
static std::map<uint32_t, IdState> ids;

static void printLine(const char *line) { Serial.println(line); }
static void serialInput();

static void halt(const char *message) {
  Serial.println(message);
  Serial.println("CAN halted; t=decoder selftest");
  while (true) {
    serialInput();
    delay(10);
  }
}

static void printFrame(const Frame &frame) {
  Serial.printf("ID=%08lX SA=%02lX DLC=%u",
                static_cast<unsigned long>(frame.id),
                static_cast<unsigned long>(frame.id & 0xFF), frame.length);
  if (frame.remote) Serial.print(" RTR");
  else {
    for (uint8_t i = 0; i < frame.length; ++i) Serial.printf(" %02X", frame.data[i]);
  }
  Serial.println();
}

static bool changed(const Frame &a, const Frame &b) {
  return a.length != b.length || a.remote != b.remote ||
         (!a.remote && memcmp(a.data, b.data, a.length) != 0);
}

static void processFrame(const Frame &frame, uint32_t now) {
  if ((frame.id & 0xFF) == 0x28) {
    lastPro600 = now;
    if (pro600Lost) {
      Serial.println("PRO600 traffic restored");
      pro600Lost = false;
    }
  }
  auto found = ids.find(frame.id);
  const bool first = found == ids.end();
  bool different = true;
  if (first) {
    ids.emplace(frame.id, IdState{frame, now, 0, 1});
  } else {
    IdState &state = found->second;
    different = changed(frame, state.last);
    state.period = now - state.lastSeen;
    state.lastSeen = now;
    state.last = frame;
    ++state.count;
  }

  const bool known = isKnownId(frame.id);
  const bool show = rawView || (known && !isTrackOnlyId(frame.id) && different) ||
                    (!known && first);
  if (show) {
    if (!known && first) Serial.print("UNKNOWN ");
    printFrame(frame);
  }
  // Calibration warnings are unconditional, even for unchanged frames.
  decodeFrame(frame, show && decodedView && known, printLine);
}

static void pollErrors() {
  const uint8_t flags = canController.getErrorFlags();
  // Overflow bits are sticky and cleared after sampling; each observation can
  // represent multiple lost frames. Other flags count observed rising edges.
  const uint8_t asserted = flags & ~previousErrorFlags;
  for (uint8_t bit = 0; bit < 8; ++bit) {
    if (asserted & (1U << bit)) ++flagCounts[bit];
  }
  previousErrorFlags = flags & 0x3F;
  if (flags & (MCP2515::EFLG_RX0OVR | MCP2515::EFLG_RX1OVR)) {
    canController.clearRXnOVRFlags();
  }
}

static void summary(uint32_t now) {
  Serial.printf("--- 5s summary: %u IDs; read errors=%lu ---\n",
                static_cast<unsigned>(ids.size()), static_cast<unsigned long>(readErrors));
  Serial.printf("EFLG observations: RX0OVR=%lu RX1OVR=%lu TXBO=%lu TXEP=%lu RXEP=%lu TXWAR=%lu RXWAR=%lu EWARN=%lu\n",
                static_cast<unsigned long>(flagCounts[6]), static_cast<unsigned long>(flagCounts[7]),
                static_cast<unsigned long>(flagCounts[5]), static_cast<unsigned long>(flagCounts[4]),
                static_cast<unsigned long>(flagCounts[3]), static_cast<unsigned long>(flagCounts[2]),
                static_cast<unsigned long>(flagCounts[1]), static_cast<unsigned long>(flagCounts[0]));
  for (const auto &entry : ids) {
    const IdState &state = entry.second;
    Serial.printf("  %08lX count=%lu age=%lums period=",
                  static_cast<unsigned long>(entry.first),
                  static_cast<unsigned long>(state.count),
                  static_cast<unsigned long>(now - state.lastSeen));
    if (state.count > 1) Serial.printf("%lums", static_cast<unsigned long>(state.period));
    else Serial.print("n/a");
    if ((entry.first == 0x18FF2BC8 || entry.first == 0x18FF33A0) &&
        !state.last.remote && state.last.length >= 1 && state.last.data[0] == 2) {
      Serial.print(" Pro 600 timeout [inf]");
    }
    if (entry.first == 0x18FF3528 && !state.last.remote) {
      Serial.print(" last data:");
      for (uint8_t i = 0; i < state.last.length; ++i) Serial.printf(" %02X", state.last.data[i]);
    }
    Serial.println();
  }
}

static void serialInput() {
  while (Serial.available()) {
    switch (Serial.read()) {
      case 'r':
        rawView = !rawView;
        Serial.printf("Raw view %s\n", rawView ? "on" : "off");
        break;
      case 'd':
        decodedView = !decodedView;
        Serial.printf("Decoded view %s\n", decodedView ? "on" : "off");
        break;
      case 't':
        selftest(printLine);
        break;
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\nCAN decoder: LISTEN ONLY (ENABLE_TX=0); no CAN transmission");
  SPI.begin(18, 19, 23, 5);
  if (canController.reset() != MCP2515::ERROR_OK) halt("ERROR: MCP2515 reset failed; halted");
  if (canController.setBitrate(CAN_250KBPS, MCP_8MHZ) != MCP2515::ERROR_OK)
    halt("ERROR: MCP2515 250 kbit/s, 8 MHz bitrate setup failed; halted");
  if (canController.setListenOnlyMode() != MCP2515::ERROR_OK)
    halt("ERROR: MCP2515 listen-only mode failed; halted");
  lastSummary = lastPro600 = lastErrorPoll = millis();
  Serial.println("Listening; r=raw, d=decoded, t=selftest");
}

void loop() {
  serialInput();
  for (unsigned i = 0; i < 32; ++i) {
    struct can_frame incoming = {};
    const MCP2515::ERROR result = canController.readMessage(&incoming);
    if (result == MCP2515::ERROR_NOMSG) break;
    if (result != MCP2515::ERROR_OK) {
      // The library leaves an invalid-DLC frame pending. Discard pending
      // receive interrupts to prevent that frame from blocking polling.
      ++readErrors;
      canController.clearInterrupts();
      break;
    }
    if (!(incoming.can_id & CAN_EFF_FLAG) || (incoming.can_id & CAN_ERR_FLAG) ||
        incoming.can_dlc > 8) continue;
    Frame frame = {};
    frame.id = incoming.can_id & CAN_EFF_MASK;
    frame.length = incoming.can_dlc;
    frame.remote = (incoming.can_id & CAN_RTR_FLAG) != 0;
    if (!frame.remote) memcpy(frame.data, incoming.data, frame.length);
    processFrame(frame, millis());
  }
  const uint32_t now = millis();
  if (now - lastErrorPoll >= 50) {
    lastErrorPoll = now;
    pollErrors();
  }
  if (!pro600Lost && now - lastPro600 > 5000) {
    Serial.println("*** PRO600 LOST: no source 0x28 traffic for over 5 seconds ***");
    pro600Lost = true;
  }
  if (now - lastSummary >= 5000) {
    lastSummary = now;
    summary(now);
  }
  delay(1);
}
