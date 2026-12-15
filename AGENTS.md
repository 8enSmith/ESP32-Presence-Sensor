# AGENTS.md

Guidance for AI coding agents working in this repository.

## What this project is

Firmware that reads a Hi-Link **LD2410C** 24GHz mmWave human-presence radar on a
**Freenove ESP32-S3-WROOM** board. The ESP32 talks the LD2410 serial protocol over
UART1, logs occupancy state changes, drives an LED, and prints a 5-second
heartbeat with link-health counters. Verified working end to end (radar firmware
v2.44, ~50 report frames/s).

## Hardware

- **Board:** Freenove ESP32-S3-WROOM (ESP32-S3-WROOM-1 module).
  - USB-to-serial bridge: CH343, USB VID `1A86` PID `5673`. Appears on macOS as
    `/dev/cu.usbmodem5C93…`. Console output is UART0 (GPIO43/44) @115200 via
    `sdkconfig.freenove_esp32_s3_wroom`; auto-reset via DTR/RTS works with
    esptool/`pio run -t upload`.
  - Onboard LED: **GPIO 2** (active high). WS2812 on GPIO48 (unused).
  - Free GPIOs: 4–18, 21, 47.
- **Sensor:** LD2410C (the "C" variant; pin order is `TX RX OUT GND VCC`,
  different from the original LD2410/LD2410B). Requires **5V** supply
  (~200mA peak); UART is 3.3V TTL, no level shifting needed. Default baud is
  **256000** 8N1.
- **Wiring (current, verified):**

  | LD2410C | ESP32-S3 board   |
  | ------- | ---------------- |
  | VCC     | 5V               |
  | GND     | GND              |
  | TX      | GPIO 6 (board RX)|
  | RX      | GPIO 5 (board TX)|
  | OUT     | not connected    |

## Toolchain and commands

- Framework is **ESP-IDF** (`framework = espidf`, espressif32 platform 8.0.0,
  ESP-IDF 6.1.0) — **not** Arduino. Code is plain C; no C++ components.
- PlatformIO Core CLI: `pio` is on PATH via `~/.platformio/penv/bin` in
  `~/.zshrc`; if not found, use `~/.platformio/penv/bin/pio`.
- Build & flash:

  ```sh
  pio run -d . -t upload
  ```

- Monitor:

  ```sh
  pio device monitor
  ```

  `upload_port`/`monitor_port` are **hardcoded** in `platformio.ini` to
  `/dev/cu.usbmodem5C930694581` (this machine's CH343; the other usbmodem device
  is an LG monitor). Only one process can hold the serial port at a time.

- Quick remote log capture (used during bring-up, bypasses needing an open
  terminal):

  ```sh
  ~/.platformio/penv/bin/python - <<'EOF'
  import serial, time
  s = serial.Serial("/dev/cu.usbmodem5C930694581", 115200, timeout=0.3)
  s.reset_input_buffer()
  s.setDTR(False); s.setRTS(True); time.sleep(0.15); s.setRTS(False)  # reset
  end = time.time() + 10
  buf = b""
  while time.time() < end:
      buf += s.read(4096)
  print(buf.decode(errors="replace"))
  EOF
  ```

## Code layout

- `src/main.c` — app: UART1 init (pins/baud are `#define`s at top), boot
  handshake (0x00FF enable-config → 0x00A0 version query → 0x00FE end-config),
  presence state machine, LED on GPIO2, 5s heartbeat with `rx=`/`frames=`
  counters (distinguish "no signal" from "bad protocol": `rx=0` = silent line,
  `rx>0, frames=0` = baud/framing problem, `frames>0` = working).
- `src/ld2410.c` / `src/ld2410.h` — self-contained protocol parser/encoder,
  no ESP-IDF dependencies, testable standalone.
- `src/CMakeLists.txt` — `idf_component_register(... REQUIRES esp_driver_uart
  esp_driver_gpio)`.
- `sdkconfig.freenove_esp32_s3_wroom` — only console UART config; leave the
  radar UART alone (it is set up in code).
- `README.md` — wiring table and user-facing usage.

## LD2410 protocol (V1.02)

- Command frame (ESP → radar): `FD FC FB FA | len (2 LE) | cmd (2 LE) | value
  | 04 03 02 01`.
- Report frame (radar → ESP): `F4 F3 F2 F1 | len (2 LE) | [type][0xAA] payload
  | 0x55 0x00 | F8 F7 F6 F5`. Payload: moving-present flag, moving distance
  (u16 cm) + energy (u8), still-present flag, still distance (u16) + energy
  (u8), detection distance (u16), gate array (engineering mode only).
- ACK: same frame with `type = 0xB0`-style status; status byte `0x01` = OK.
  Version ACK (0x00A0) carries firmware version at payload+4.
- Radar streams ~50 target frames/s in normal mode and holds "no-one
  duration" (default 5s) before reporting empty.

## Gotchas

- The legacy UART API (`uart_driver_install`, `uart_set_pin`, `uart_read_bytes`)
  from `driver/uart.h` is used deliberately; it still exists in ESP-IDF 6.1.
  Component names for the new-style driver are `esp_driver_uart` /
  `esp_driver_gpio` (used in CMake REQUIRES).
- The radar is tolerant of nothing: TX/RX swap, 3V3 instead of 5V, or a loose
  header jumper all produce exactly `rx=0` forever. If heartbeat shows `rx=0`,
  check wiring before touching firmware.
- An internal pull-up on the RX pin reads HIGH at idle; use that probe to
  distinguish floating vs. driven lines during bring-up.
- Git repo initialised with a single root commit (`feat: LD2410C presence
  radar firmware for Freenove ESP32-S3-WROOM`); no remote configured.
- Code style: C, no explanatory comments unless requested; keep `#define`s at
  the top of `main.c` as the single place for pins/baud.
