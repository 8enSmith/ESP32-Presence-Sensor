# presence-sensor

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

## Build, flash, monitor

```sh
pio run -t upload
pio device monitor
```

`platformio.ini` pins the upload/monitor port to the board's CH343 USB serial
port; adjust `upload_port`/`monitor_port` if your port differs.

## Output

On boot the firmware reads the radar's firmware version and then reports:

- `presence: occupied/empty (...)` whenever the detected state changes, with
  moving/still target energy and distance per target
- `heartbeat: occupied/empty` every 5 seconds as a liveness indicator

## Changing pins or baud rate

All wiring constants are `#define`s at the top of `src/main.c`
(`PRESENCE_UART_TX_PIN`, `PRESENCE_UART_RX_PIN`, `PRESENCE_UART_BAUD`,
`PRESENCE_LED_PIN`). The radar's factory default baud rate is 256000.