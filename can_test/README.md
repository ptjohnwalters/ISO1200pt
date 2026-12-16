# ESP32 listen-only CAN decoder

Standalone PlatformIO project for an ESP32 `esp32dev` and an 8 MHz MCP2515,
using the PlatformIO Registry library `autowp/autowp-mcp2515` (the autowp
arduino-mcp2515 library), pinned to 1.3.1.

**Listen-only safety:** the firmware makes no CAN transmit calls and requests
the MCP2515's listen-only mode, which also disables acknowledgements. `ENABLE_TX`
defaults to 0; setting it to any other value is a compile-time error. It halts
if reset, bitrate setup, or entering listen-only mode fails. Verify the wiring
and operating mode on a bench before connecting to machinery. A listen-only
node cannot provide the acknowledgements needed by a bus with no other active
receiver.

Connect VSPI SCK=18, MISO=19, MOSI=23, CS=5; the SPI clock is 1 MHz. INT is
not connected. Provide compatible power and voltage level shifting, common
ground, CANH/CANL, and proper bus termination.

From the repository root:

```sh
pio run -d can_test -e esp32dev
pio run -d can_test -e esp32dev -t upload
pio device monitor -b 115200
```

By default, known decoded frames print on data or DLC changes, periodic IDs are
tracked only, and each unknown extended ID prints once. `r` toggles printing
every frame, `d` toggles decoded details, and `t` feeds synthetic samples to
the decoder without CAN hardware or modifying live tracking. The `t` key also
works when CAN initialization has failed and the receiver is halted. Calibration
commands always generate warnings. Decodes labeled `[inf]` are inferred and
must not be treated as verified behavior.

Every five seconds the summary shows cumulative per-ID counts, last-seen age,
and the latest observed interarrival period, plus MCP2515 EFLG counts. Overflow
counts are observations of sticky RX overflow bits, not exact lost-frame
counts; other flags count observed rising edges. Short-lived flags between polls
may be missed. PRO600 is declared lost after more than five seconds without
source 0x28, including after startup before the first frame; it is reported
restored when traffic resumes.

Serial output, particularly raw mode, selftest, and large summaries, can exceed
the receive rate and cause overflow. Tracking uses RAM proportional to the
number of distinct extended IDs seen; restart the device to clear it. Periods
are measured at reception in milliseconds and can be affected by processing
and serial delays. Standard CAN frames are ignored. If the library encounters
an invalid DLC, the firmware clears pending receive interrupts to avoid
blocking, potentially discarding the other buffered frame as well.

The hardware-independent decoder tests can also run on a host:

```sh
g++ -std=c++11 -Wall -Wextra -Werror can_test/test/decoder_test.cpp can_test/src/decoder.cpp -o /tmp/can-decoder-test
/tmp/can-decoder-test
```
