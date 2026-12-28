# ESP32 Presence Sensor

![esp32, sensor and display schematic](image.png)

Reads the Hi-Link **LD2410C** 24GHz mmWave human presence radar on a **Freenove
ESP32-S3-WROOM** board using PlatformIO + ESP-IDF.

## Wiring

LD2410C module pins (check the silkscreen; the C variant orders them
`TX RX OUT GND VCC`):

| LD2410C pin | Freenove ESP32-S3-WROOM pin                |
| ----------- | ------------------------------------------ |
| VCC (5V)    | `5V` (bottom pin, left header)             |
| GND         | `GND` (bottom pin, right header)           |
| TX          | `GPIO 6` (left header, 3rd GPIO pin)       |
| RX          | `GPIO 5` (left header, 2nd GPIO pin)       |
| OUT         | not connected (optional)                   |

The radar UART is 3.3V TTL, so no level shifting is needed. Power draw is up to
~200mA peak, which the board's 5V rail supplies fine over USB.

The onboard LED on `GPIO 2` lights up while the room is occupied.

### OLED display (optional)

A 0.96" SSD1306 128x64 I2C OLED shows the presence status. I2C pins are
software-configurable on the ESP32-S3; the firmware uses GPIO 8/9:

| OLED pin | Freenove ESP32-S3-WROOM pin |
| -------- | --------------------------- |
| VCC      | `3V3`                       |
| GND      | `GND`                       |
| SDA      | `GPIO 8`                    |
| SCL      | `GPIO 9`                    |

Power the display from 3V3 (logic levels stay matched). If no display is
found at boot the firmware logs a warning and carries on without it.

## Build, flash, monitor

```sh
pio run -t upload
pio device monitor
```

`platformio.ini` pins the upload/monitor port to the board's CH343 USB serial
port; adjust `upload_port`/`monitor_port` if your port differs.

## Simulate with Wokwi

The repo includes a [Wokwi](https://wokwi.com) circuit, so you can run the
firmware without hardware using the Wokwi for VS Code extension:

1. Build the firmware with `pio run`.
2. Open `diagram.json` to see the circuit, or press F1 and run
   **Wokwi: Start Simulator**.

`wokwi.toml` loads `firmware.bin` and `firmware.elf` from
`.pio/build/freenove_esp32_s3_wroom/`, and Wokwi reloads them after each
rebuild.

The diagram differs from the real build in two places:

- Wokwi has no Freenove board, so the diagram uses an ESP32-S3-DevKitC-1. It
  has the same ESP32-S3-WROOM-1 module, but its header layout is different.
- The DevKitC-1 has no LED on `GPIO 2`, so an external LED and 220Ω resistor
  labelled "Onboard LED" stand in for the Freenove's onboard LED.

### Simulated radar

Wokwi has no LD2410C part, so `chips/` holds a custom part, "LD2410C presence
sensor", that acts like the radar. It answers the firmware's boot handshake,
reports radar firmware 2.44, and sends a presence report every 20 ms. Its `OUT`
pin goes high while a target is present.

While the simulation runs, click the sensor to show its controls:

| Control              | Values                 |
| -------------------- | ---------------------- |
| Moving target        | 0 = none, 1 = present  |
| Moving distance (cm) | 0–600                  |
| Moving energy        | 0–100                  |
| Still target         | 0 = none, 1 = present  |
| Still distance (cm)  | 0–600                  |
| Still energy         | 0–100                  |

Unlike the real radar, presence clears as soon as both targets are set to 0.
There is no 5-second "no-one duration" hold.

After editing `chips/ld2410c.chip.c`, rebuild the part with the
[Wokwi CLI](https://github.com/wokwi/wokwi-cli):

```sh
wokwi-cli chip compile chips/ld2410c.chip.c -o chips/ld2410c.chip.wasm
```

## Output

On boot the firmware reads the radar's firmware version and then reports:

- `presence: occupied/empty (...)` whenever the detected state changes, with
  moving/still target energy and distance per target
- `heartbeat: occupied/empty` every 5 seconds as a liveness indicator

With an SSD1306 OLED attached, the display shows the radar firmware version,
an inverted `OCCUPIED`/`EMPTY`/`NO DATA` banner, moving/still distance and
energy, detection distance, and the `rx`/`frames` link counters. It refreshes
on state changes and on each heartbeat.

### Display fields

- `MOV` — moving target: distance (cm) to the nearest target the radar
  classifies as moving, plus its signal energy (0–100; a relative
  signal-strength metric, not a calibrated unit).
- `STL` — still target: the same pair for a target that is present but not
  moving, detected from micro-movements such as breathing.
- `DET` — detection distance: the radar's distance to its currently active
  detected target (moving or still, whichever is active); reads 0 when
  nothing is detected.

The `OCCUPIED`/`EMPTY` banner is derived from the radar's presence flags, not
from the distances above. When a channel has no target its distance/energy
fields can read 0 or hold stale values, so treat the flags as the source of
truth.

## Changing pins or baud rate

All wiring constants are `#define`s at the top of `src/main.c`
(`PRESENCE_UART_TX_PIN`, `PRESENCE_UART_RX_PIN`, `PRESENCE_UART_BAUD`,
`PRESENCE_LED_PIN`, `PRESENCE_OLED_SDA_PIN`, `PRESENCE_OLED_SCL_PIN`). The
radar's factory default baud rate is 256000.

## Licence

This project is released under the [MIT License](LICENSE).

`chips/wokwi-api.h` is Wokwi's custom chip API header, included here so the
simulated radar compiles. It is an unmodified copy of the file in
[wokwi-cli](https://github.com/wokwi/wokwi-cli), copyright (c) 2023 Uri Shaked,
and is also under the
[MIT License](https://github.com/wokwi/wokwi-cli/blob/main/LICENSE).
