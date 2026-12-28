# AGENTS.md

Guidance for AI coding agents working in this repository.

## What this project is

Firmware that reads a Hi-Link **LD2410C** 24GHz mmWave human-presence radar on a
**Freenove ESP32-S3-WROOM** board. The ESP32 talks the LD2410 serial protocol over
UART1, logs occupancy state changes, drives an LED, prints a 5-second
heartbeat with link-health counters, and shows status on a 0.96" SSD1306 OLED.
Verified working end to end (radar firmware v2.44, ~50 report frames/s, OLED
found at 0x3C). The repo also has a Wokwi simulation of the circuit, with a
custom chip that emulates the radar (see "Wokwi simulation" below).

## Hardware

- **Board:** Freenove ESP32-S3-WROOM (ESP32-S3-WROOM-1 module).
  - USB-to-serial bridge: CH343, USB VID `1A86` PID `5673`. Appears on macOS as
    `/dev/cu.usbmodem5C93…`. Console output is UART0 (GPIO43/44) @115200 via
    `sdkconfig.freenove_esp32_s3_wroom`; auto-reset via DTR/RTS works with
    esptool/`pio run -t upload`.
  - Onboard LED: **GPIO 2** (active high). WS2812 on GPIO48 (unused).
  - Free GPIOs: 4, 7, 10–18, 21, 47 (GPIO 8/9 are OLED I2C).
- **Sensor:** LD2410C (the "C" variant; pin order is `TX RX OUT GND VCC`,
  different from the original LD2410/LD2410B). Requires **5V** supply
  (~200mA peak); UART is 3.3V TTL, no level shifting needed. Default baud is
  **256000** 8N1.
- **OLED (optional, verified working):** 0.96" SSD1306 128x64 I2C on **GPIO 8
  (SDA) / GPIO 9 (SCL)**, powered from 3V3. Detected at address 0x3C (0x3D is
  probed as fallback). Output is rotated 180° via
  `esp_lcd_panel_mirror(panel, true, true)` (controller-level SEG remap + COM
  scan flip; framebuffer coordinates are unaffected). Missing or unresponsive
  display is non-fatal: firmware logs a warning and runs on.
- **Wiring (current, verified):**

  | LD2410C | ESP32-S3 board   |
  | ------- | ---------------- |
  | VCC     | 5V               |
  | GND     | GND              |
  | TX      | GPIO 6 (board RX)|
  | RX      | GPIO 5 (board TX)|
  | OUT     | not connected    |

  | SSD1306 OLED | ESP32-S3 board |
  | ------------ | -------------- |
  | VCC          | 3V3            |
  | GND          | GND            |
  | SDA          | GPIO 8         |
  | SCL          | GPIO 9         |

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

- Wokwi: VS Code extension `wokwi.wokwi-vscode` 5.0.0 runs the simulation
  (F1 → "Wokwi: Start Simulator"; build with `pio run` first). `wokwi-cli`
  0.29.1 is at `~/bin/wokwi-cli` and is used to compile the custom chip:

  ```sh
  wokwi-cli chip compile chips/ld2410c.chip.c -o chips/ld2410c.chip.wasm
  ```

  On first use the CLI installed WASI-SDK under `~/.wokwi/`. `wokwi-cli`
  simulation runs on Wokwi's servers (it uploads the firmware and needs a
  `WOKWI_CLI_TOKEN`), unlike chip compilation, which is local.

## Code layout

- `src/main.c` — app: UART1 init (pins/baud are `#define`s at top), boot
  handshake (0x00FF enable-config → 0x00A0 version query → 0x00FE end-config),
  presence state machine, LED on GPIO2, 5s heartbeat with `rx=`/`frames=`
  counters (distinguish "no signal" from "bad protocol": `rx=0` = silent line,
  `rx>0, frames=0` = baud/framing problem, `frames>0` = working), and OLED
  status screen redrawn on state change, version arrival, and each heartbeat.
- `src/ld2410.c` / `src/ld2410.h` — self-contained protocol parser/encoder.
  Its only ESP-IDF dependency is `esp_log.h` (`ESP_LOGW`); stub that header to
  build it on the host for testing.
- `src/ssd1306.c` / `src/ssd1306.h` — SSD1306 wrapper: I2C master bus +
  `esp_lcd` panel driver, 128x64 framebuffer, 5x7 text drawing (normal and
  inverted), 180° rotation via `esp_lcd_panel_mirror`. All drawing functions
  are no-ops safe before init.
- `src/font5x7.h` — generated 5x7 font (printable ASCII). Regenerate with
  `python3 tools/gen_font.py` after editing glyph art in that script;
  `--preview` prints the glyphs as ASCII art for review.
- `src/CMakeLists.txt` — `idf_component_register(... REQUIRES esp_driver_uart
  esp_driver_gpio esp_driver_i2c esp_lcd)`.
- `sdkconfig.freenove_esp32_s3_wroom` — only console UART config; leave the
  radar UART alone (it is set up in code).
- `README.md` — wiring table and user-facing usage.
- `diagram.json` — Wokwi circuit. `wokwi.toml` — points Wokwi at
  `.pio/build/freenove_esp32_s3_wroom/firmware.bin`/`.elf` and registers the
  `ld2410c` chip.
- `chips/ld2410c.chip.c` — Wokwi custom chip emulating the LD2410C (see below).
  `chips/ld2410c.chip.json` defines its display name ("LD2410C presence
  sensor"), pins and controls. `chips/ld2410c.chip.wasm` is the compiled chip
  and must be rebuilt after editing the C file. `chips/wokwi-api.h` is Wokwi's
  chip API header, vendored so the C file compiles and indexes in the IDE.

## LD2410 protocol (V1.02)

- Command frame (ESP → radar): `FD FC FB FA | len (2 LE) | cmd (2 LE) | value
  | 04 03 02 01`.
- Report frame (radar → ESP): `F4 F3 F2 F1 | len (2 LE) | [type][0xAA] payload
  | 0x55 0x00 | F8 F7 F6 F5`. Payload: moving-present flag, moving distance
  (u16 cm) + energy (u8), still-present flag, still distance (u16) + energy
  (u8), detection distance (u16), gate array (engineering mode only).
- ACK (radar → ESP): command framing, body `cmd | 0x0100 (2 LE) | status (2
  LE, 0 = success) | data`. `decode_ack` treats `body[1] == 0x01` (the high
  byte of the ACK command word) as OK and does not read the status word.
  Enable-config ACK data is protocol `01 00` + buffer size `40 00`. Version
  ACK (0x01A0) data is type `00 01`, minor, major, build (u32 LE);
  `ld2410_version_from_ack` prints it as `major.MINOR` + build hex (e.g.
  `2.44…`).
- Radar streams ~50 target frames/s in normal mode and holds "no-one
  duration" (default 5s) before reporting empty.

## Wokwi simulation

- `diagram.json` uses `board-esp32-s3-devkitc-1` as a stand-in (Wokwi has no
  Freenove board; same WROOM-1 module, different header layout). Its pin
  names are `"5"`, `"6"`, `"8"`, `"9"`, `"5V"`, `"3V3.1"`, `"GND.1"`… The
  DevKitC-1 has no GPIO2 LED, so an external `wokwi-led` (label "Onboard
  LED") + 220Ω resistor stands in for the Freenove onboard LED; keep them.
- The OLED part (`board-ssd1306`) is unrotated: ESP-IDF's SSD1306 init sends
  `A0`/`C0`, and the firmware's `esp_lcd_panel_mirror(true, true)` switches to
  `A1`/`C8`, which is the standard upright orientation in Wokwi.
- The chip (`chip-ld2410c`) ACKs 0x00FF/0x00A0/0x00FE (other commands in
  config mode get status 1; commands outside config mode other than 0x00FF
  are ignored). It reports version 2.44 build `0x24073110` (made up), sends a
  13-byte report every 20 ms (paused between enable-config and end-config),
  and drives `OUT` high while a target is present. It has no no-one-duration
  hold. All TX goes through one queue gated on `write_done`, because
  `uart_write` drops data while a previous write is in flight.
- Controls are `range` (presence toggles are 0–1 sliders), not `boolean`:
  Wokwi does not document how a boolean control reaches `attr_read`. Each
  control `id` must match the `attr_init_float` name.
- Testing the chip: build `chips/ld2410c.chip.c` natively with mocks of the
  Wokwi calls it uses, link the real `src/ld2410.c` (stub `esp_log.h`), and
  feed the chip's UART output through `ld2410_feed`. The compiled `.wasm` can
  also be driven from Node with mock `env` imports (`chipInit`, callbacks via
  `__indirect_function_table`).
- The diagram editor only draws the chip if both `ld2410c.chip.wasm` and
  `ld2410c.chip.json` exist. Wokwi adds "Breakout" after the chip's display
  name.
- For PlatformIO + `espidf`, point `wokwi.toml` at `firmware.bin` (app-only;
  Wokwi supplies bootloader and partition table). Don't use the generated
  `flasher_args.json`: it names `idf.py` output files that PlatformIO doesn't
  write.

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
- Git: single branch `main`, remote `origin` is the public repo
  https://github.com/8enSmith/presence-sensor. Commit messages follow
  Conventional Commits (`feat:`, `fix:`, `refactor:`, …).
- Code style: C, no explanatory comments unless requested; keep `#define`s at
  the top of `main.c` as the single place for pins/baud.
