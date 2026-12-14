# MCP2515 listen-only decoder

Standalone Arduino/PlatformIO firmware for passive observation of a 250 kbit/s
J1939/ISOBUS-style bus with an **8 MHz** MCP2515 crystal. It does not initialize
the MCP23017 or I2C. It never enters normal mode or sends a CAN frame; the
controller does not ACK bus traffic. `ENABLE_TX` defaults to 0 and setting it
to any other value fails the build. Startup halts if configuration or the
listen-only mode transition fails.

## Wiring

| MCP2515 | ESP32 |
|---|---|
| VCC | As required by the MCP2515 module |
| GND | GND |
| SCK | GPIO 18 |
| SO/MISO | GPIO 19 |
| SI/MOSI | GPIO 23 |
| CS | GPIO 5 |
| INT | GPIO 4 |
| CANH | CAN_H |
| CANL | CAN_L |

Verify the module's SPI and INT voltage levels are safe for the 3.3 V ESP32;
many 5 V modules need level shifting. Share ground. The bus must have exactly
two 120-ohm terminators at its physical ends; check approximately 60 ohms
between CANH and CANL with bus power removed. A listen-only node cannot replace
an active node needed to ACK traffic.

## Build and use

```sh
pio run -d can_test
pio run -d can_test -t upload
pio device monitor -b 115200
```

Press `v` to toggle raw/decoded views, or `t` to run decoder self-tests without
using CAN hardware. Both views print each received frame; decoded view adds
interpretations. Calibration commands always produce a warning. A newly seen
unknown ID is announced once per frame format in addition to its raw frames.
Address claim NAME bytes are shown in wire order. Decodings marked `[inf]` are
inferred, not confirmed; raw flag bytes are retained rather than assuming a
specific nonzero value means true.

Every five seconds, the summary prints lifetime average interarrival times,
last-seen timestamps and observed EFLG counts. Overflow bits are sticky:
counts are observations after each clearing, **not exact lost-frame counts**.
Other bits count observed rising transitions and can miss brief changes between
polls. `PRO600 LOST` appears when no extended frame from source `0x28` has
been seen for over five seconds, including after startup; a later frame
reports restoration.

Serial output, summaries and self-tests can block receive processing. At bus
loads above serial/processing capacity the two MCP2515 receive buffers can
overflow, so this is not guaranteed to capture every frame; monitor overflow
counts. Per-ID tracking uses RAM and grows with the number of distinct IDs.
Timestamps are ESP32 receive-processing times, not hardware bus timestamps;
millisecond age/period arithmetic handles one `millis()` wrap between samples.

Run the same hardware-independent self-test on a host:

```sh
g++ -std=c++11 -Wall -Wextra -Werror can_test/src/decoder.cpp can_test/test/decoder_test.cpp -o /tmp/can-decoder-test
/tmp/can-decoder-test
```
