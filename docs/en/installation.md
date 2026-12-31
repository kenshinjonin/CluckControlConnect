# Installation

[← README](../../README.md) | [Français](../fr/installation.md)

## Hardware

| Part | Note |
|---|---|
| ESP32-WROOM-32 | AZ-Delivery DevKit v4 or equivalent |
| 12 V DC motor or linear actuator | see [door types](settings.md#door-types) |
| L298N H-bridge | |
| 2 limit switches | top and bottom; optional with an actuator that has internal ones and an INA219 |
| Push button | |
| Power supply | for the ESP32 and the motor |
| DS3231 module | recommended: keeps the time without network |
| 12 V → 5 V step-down converter, fuse | ESP32 supply, protection of the 12 V line |
| INA219 module | optional: motor current (up to 3.2 A) and supply voltage |
| LED + 330 Ω, active buzzer + 2N2222 + 1 kΩ | optional: alerts |

## Wiring

![Wiring diagram](../img/wiring.en.svg)

| Function | GPIO | Note |
|---|---|---|
| Push button | 25 | switch to GND, internal pull-up |
| Motor EN | 26 | |
| Motor IN1 | 27 | |
| Motor IN2 | 14 | |
| Upper limit switch | 32 | switch to GND, internal pull-up |
| Lower limit switch | 33 | switch to GND, internal pull-up |
| DS3231, INA219 | 21 (SDA), 22 (SCL) | INA219: address 0x40, VIN+/VIN− in series on the driver's positive supply |
| Alert LED | 18 | to GND through its resistor |
| Alert buzzer | 19 | through a transistor above 12 mA |

Pins are set in `src/config.cpp`. GPIO 6 to 11 are reserved for the flash.

Remove the ENA jumper from the L298N: the ESP32 drives this input.

> 🔧 **Add 10 kΩ pull-down resistors to GND on EN, IN1 and IN2, on the driver side.** During a reset the ESP32 pins float and the motor can start on its own; the firmware cannot prevent it.

## Build and upload

1. Clone the repository:
   ```sh
   git clone https://github.com/kenshinjonin/CluckControlConnect.git
   ```
2. Copy `include/secrets_example.h` to `include/secrets.h`: WiFi, MQTT broker, web login, GPS coordinates. This file is ignored by git.
3. Outside France, set the POSIX timezone rule (`timezone`) in `src/config.cpp`. It includes daylight saving time.
4. Disconnect the 12 V supply (never power the board from USB and the 5V pin at the same time), then upload over USB:
   ```sh
   pio run -t upload
   ```

## OTA update

Open `/update` on the web interface and send `.pio/build/az-delivery-devkit-v4/firmware.bin`. The door is stopped before the reboot. Increase `FIRMWARE_VERSION` in `include/config.h` for each version.

## Several coops

Give each extra board its own identifier (lowercase letters, digits, `_`), which prefixes its MQTT topics and Home Assistant entities. In `platformio.ini`:

```ini
build_flags =
    -DCORE_DEBUG_LEVEL=0
    -DDEVICE_ID=\"poulailler2\"
```

## Network security

- The WiFi, MQTT and web passwords can be read from the flash over USB: use a web password unique to this device.
- HTTP and MQTT (port 1883) are not encrypted: use an isolated IoT network.
- Restrict the MQTT user to `poulailler/#` and `homeassistant/#`, read and write.
- Web login: 5 failed attempts block the IP address for 5 minutes.
- Web commands are only accepted when the page is opened by IP address, not by host name.

## Tests

```sh
pio test -e native
```

Runs on a Linux PC, without an ESP32. `test_door` runs the firmware code against a simulated door, broker and clock.
