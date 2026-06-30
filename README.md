# AC Control Fujitsu MQTT

ESP8266 firmware that controls a Fujitsu air conditioner over IR, using the
[IRremoteESP8266](https://github.com/crankyoldgit/IRremoteESP8266) library and
MQTT as the control interface. Includes Home Assistant auto-discovery
(`homeassistant/climate/...`).

## Project structure (PlatformIO)

```
.
├── platformio.ini
├── include/
│   ├── secrets.h.example   # credentials template (tracked)
│   └── secrets.h           # real credentials (gitignored, create locally)
├── src/
│   └── ac_control_fujitsu_mqtt.ino
└── .vscode/                # VS Code config (generated/managed by the PlatformIO extension)
```

## Hardware

- ESP8266 (NodeMCU v2 or similar)
- IR LED on GPIO0
- Status LED on GPIO2 (onboard LED)

## Configuration

1. Copy the credentials template:

   ```
   cp include/secrets.h.example include/secrets.h
   ```

2. Edit `include/secrets.h` with your WiFi SSID/password and MQTT broker
   details. This file is gitignored — never commit real credentials.

3. Adjust `MODEL` in `src/ac_control_fujitsu_mqtt.ino` if your unit uses a
   different Fujitsu model supported by `ir_Fujitsu.h`.

## Build / Upload

Via PlatformIO (VS Code extension or CLI):

```
pio run -e nodemcuv2 -t upload
pio device monitor
```

## MQTT topics

| Topic         | Direction | Values                          |
|---------------|-----------|----------------------------------|
| `ac/power`    | command   | `on` / `off`                     |
| `ac/temp`     | command   | integer (°C)                     |
| `ac/mode`     | command   | `auto` / `cool` / `heat` / `off` |
| `ac/fan`      | command   | `auto` / `min` / `med` / `max`   |
| `ac/swing`    | command   | `on` / `off`                     |
| `ac/state`    | state     | JSON `{power, temp, mode, fan}`  |
| `ac/broadcast`| state     | free text (status + IP)          |

The firmware also publishes the Home Assistant auto-discovery config to
`homeassistant/climate/ac_fujitsu/config` on broker connect.

## Debug

Serial monitor at 115200 baud (`pio device monitor`) shows WiFi/MQTT
connection logs and every IR command sent.
