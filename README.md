# CluckControl Connect

**English** | [Français](README.fr.md)

<p align="center">
  <img src="CluckControlConnect.png" alt="CluckControl Connect" width="200"/>
</p>

ESP32 firmware for an automatic chicken coop door: opens at sunrise, closes after sunset, supervised from a web interface and Home Assistant.

## Features

- **Sun scheduling** computed locally, adjustable offsets, earliest opening time. A missed event (reboot, outage) is caught up.
- **Door types**: motor and rack, motor and rope, linear actuator.
- **Manual control**: push button, web interface, Home Assistant.
- **Safety**: limit switches, maximum travel time, reopening on a blocked closing, limited retries, watchdog.
- **Optional hardware**: INA219 current sensor (obstacle detection, supply voltage), alert LED, buzzer, DS3231 clock.
- **Home Assistant** through MQTT Discovery: door, settings, alerts.
- **Works without network** once the time is known.
- **OTA updates** from the web interface.

## Quick start

1. Wire the [hardware](docs/en/installation.md#hardware).
2. Copy `include/secrets_example.h` to `include/secrets.h` and fill it in.
3. Build and upload with [PlatformIO](https://platformio.org/): `pio run -t upload`
4. Open `http://<ESP32 IP address>` and set the [door type and installed hardware](docs/en/settings.md).
5. Test opening, closing and a cardboard box under the door.

![Rack, rope and linear actuator doors](docs/img/door-types.en.svg)

## Documentation

| Page | Content |
|---|---|
| [Installation](docs/en/installation.md) | parts, wiring, build, OTA, network security, tests |
| [Operation and settings](docs/en/settings.md) | door behaviour, settings, obstacle calibration, alerts |
| [Home Assistant and MQTT](docs/en/home-assistant.md) | entities, topics, ready-to-paste automations |

## License

[MIT](LICENSE) – Kenshinjonin
