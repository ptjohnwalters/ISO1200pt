#include <Arduino.h>
#include <SPI.h>
#include <mcp2515.h>

#include <map>
#include "decoder.h"

#ifndef ENABLE_TX
#define ENABLE_TX 0
#endif
#if ENABLE_TX != 0
#error "This firmware is listen-only; ENABLE_TX must be 0"
#endif

namespace {
constexpr uint8_t CAN_CS = 5;
constexpr uint8_t CAN_INT = 4;
constexpr uint8_t SPI_SCK = 18;
constexpr uint8_t SPI_MISO = 19;
constexpr uint8_t SPI_MOSI = 23;
constexpr uint32_t SUMMARY_MS = 5000;
constexpr uint32_t ERROR_POLL_MS = 20;

MCP2515 can(CAN_CS);
volatile bool canInterrupt = false;
bool decodedView = true;
uint32_t listenStarted;
uint32_t lastPro600;
bool pro600Seen = false;
bool pro600Lost = false;

struct Stats {
  uint32_t last = 0;
  uint64_t count = 0;
  uint64_t intervalSum = 0;
};
// Key includes the EFF and RTR flags, so different frame formats stay distinct.
std::map<uint32_t, Stats> stats;
uint64_t flagCounts[8] = {};
uint8_t previousErrorFlags = 0;
uint32_t lastErrorPoll = 0;
uint32_t lastSummary = 0;

void IRAM_ATTR onCanInterrupt() {
  canInterrupt = true;
}

void halt(const char *message) {
  Serial.println(message);
  while (true) delay(1000);
}

void report(const char *message) {
  Serial.println(message);
}

void printFrame(const Frame &f, uint32_t now) {
  Serial.printf("%lu ms ID=0x%08lX %s%s DLC=%u DATA=",
                static_cast<unsigned long>(now), static_cast<unsigned long>(f.id),
                f.extended ? "EXT" : "STD", f.remote ? " RTR" : "", f.dlc);
  if (!f.remote) {
    for (uint8_t i = 0; i < f.dlc && i < 8; ++i) Serial.printf("%s%02X", i ? " " : "", f.data[i]);
  }
  Serial.println();
}

void handleFrame(const can_frame &raw, uint32_t now) {
  Frame f = {};
  f.extended = (raw.can_id & CAN_EFF_FLAG) != 0;
  f.remote = (raw.can_id & CAN_RTR_FLAG) != 0;
  f.id = raw.can_id & (f.extended ? CAN_EFF_MASK : CAN_SFF_MASK);
  f.dlc = raw.can_dlc;
  for (uint8_t i = 0; i < f.dlc && i < 8; ++i) f.data[i] = raw.data[i];

  auto inserted = stats.emplace(raw.can_id, Stats{});
  Stats &entry = inserted.first->second;
  if (entry.count) entry.intervalSum += static_cast<uint32_t>(now - entry.last);
  entry.last = now;
  ++entry.count;

  if (f.extended && (f.id & 0xFF) == 0x28) {
    lastPro600 = now;
    pro600Seen = true;
    if (pro600Lost) {
      Serial.println("PRO600 RESTORED");
      pro600Lost = false;
    }
  }
  printFrame(f, now);
  const Decoded decoded = decodeFrame(f);
  if (decoded.warning) Serial.printf("*** WARNING: %s ***\n", decoded.text.c_str());
  else if (decodedView && decoded.known) Serial.printf("  %s\n", decoded.text.c_str());
  if (!decoded.known && inserted.second) {
    Serial.printf("  UNKNOWN ID first seen: 0x%08lX %s%s\n",
                  static_cast<unsigned long>(f.id), f.extended ? "EXT" : "STD",
                  f.remote ? " RTR" : "");
  }
}

// Overflow bits are sticky and cleared after sampling; other bits count
// observed 0->1 transitions, not every frame or every poll.
void sampleErrors() {
  const uint8_t flags = can.getErrorFlags();
  const uint8_t overflow = MCP2515::EFLG_RX0OVR | MCP2515::EFLG_RX1OVR;
  const uint8_t newFlags = (flags & overflow) | (flags & ~overflow & ~previousErrorFlags);
  for (unsigned bit = 0; bit < 8; ++bit) {
    if (newFlags & (1U << bit)) ++flagCounts[bit];
  }
  previousErrorFlags = flags & ~overflow;
  if (flags & overflow) can.clearRXnOVRFlags();
  const uint8_t interrupts = can.getInterrupts();
  if (interrupts & MCP2515::CANINTF_ERRIF) can.clearERRIF();
  if (interrupts & MCP2515::CANINTF_MERRF) can.clearMERR();
}

void summary(uint32_t now) {
  Serial.printf("\n--- Summary at %lu ms: %u IDs ---\n",
                static_cast<unsigned long>(now), static_cast<unsigned>(stats.size()));
  for (const auto &item : stats) {
    const uint32_t key = item.first;
    const Stats &s = item.second;
    const bool extended = key & CAN_EFF_FLAG;
    Serial.printf("ID=0x%08lX %s%s last=%lu ms age=%lu ms count=%llu avg=",
                  static_cast<unsigned long>(key & (extended ? CAN_EFF_MASK : CAN_SFF_MASK)),
                  extended ? "EXT" : "STD", (key & CAN_RTR_FLAG) ? " RTR" : "",
                  static_cast<unsigned long>(s.last), static_cast<unsigned long>(now - s.last),
                  static_cast<unsigned long long>(s.count));
    if (s.count > 1) Serial.printf("%.2f ms\n", static_cast<double>(s.intervalSum) / (s.count - 1));
    else Serial.println("n/a");
  }
  static const char *const names[] = {"EWARN", "RXWAR", "TXWAR", "RXEP", "TXEP", "TXBO", "RX0OVR", "RX1OVR"};
  Serial.printf("EFLG current=0x%02X observed counts:", can.getErrorFlags());
  for (unsigned i = 0; i < 8; ++i) Serial.printf(" %s=%llu", names[i], static_cast<unsigned long long>(flagCounts[i]));
  Serial.println();
  if (pro600Lost) Serial.println("PRO600 LOST");
}

void serialCommands() {
  while (Serial.available()) {
    const int key = Serial.read();
    if (key == 'v' || key == 'V') {
      decodedView = !decodedView;
      Serial.printf("View: %s\n", decodedView ? "decoded" : "raw");
    } else if (key == 't' || key == 'T') {
      Serial.println("Running decoder selftest; CAN receive processing is paused");
      selftest(report);
    }
  }
}
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\nCAN mode: LISTEN ONLY (ENABLE_TX=0); no transmission or ACK");
  Serial.println("Commands: v = toggle raw/decoded, t = selftest");
  pinMode(CAN_INT, INPUT);
  SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI, CAN_CS);
  if (can.reset() != MCP2515::ERROR_OK) halt("ERROR: MCP2515 reset failed; halted");
  if (can.setBitrate(CAN_250KBPS, MCP_8MHZ) != MCP2515::ERROR_OK)
    halt("ERROR: MCP2515 bitrate setup failed; halted");
  if (can.setListenOnlyMode() != MCP2515::ERROR_OK)
    halt("ERROR: MCP2515 listen-only mode failed; halted");
  listenStarted = millis();
  lastSummary = listenStarted;
  lastErrorPoll = listenStarted;
  attachInterrupt(digitalPinToInterrupt(CAN_INT), onCanInterrupt, FALLING);
  Serial.println("Listening at 250 kbit/s, 8 MHz crystal");
}

void loop() {
  serialCommands();
  noInterrupts();
  const bool signaled = canInterrupt;
  canInterrupt = false;
  interrupts();
  if (signaled || digitalRead(CAN_INT) == LOW) {
    // Bound each batch so commands and diagnostics are serviced under load.
    for (unsigned i = 0; i < 32; ++i) {
      can_frame frame = {};
      const MCP2515::ERROR result = can.readMessage(&frame);
      if (result == MCP2515::ERROR_NOMSG) break;
      if (result != MCP2515::ERROR_OK) {
        Serial.printf("ERROR: MCP2515 read failed (%d)\n", static_cast<int>(result));
        halt("ERROR: receive processing halted");
      }
      handleFrame(frame, millis());
    }
  }
  const uint32_t now = millis();
  if (static_cast<uint32_t>(now - lastErrorPoll) >= ERROR_POLL_MS) {
    sampleErrors();
    lastErrorPoll = now;
  }
  if (!pro600Lost && static_cast<uint32_t>(now - (pro600Seen ? lastPro600 : listenStarted)) > 5000) {
    pro600Lost = true;
    Serial.println("PRO600 LOST");
  }
  if (static_cast<uint32_t>(now - lastSummary) >= SUMMARY_MS) {
    summary(now);
    lastSummary = now;
  }
}
