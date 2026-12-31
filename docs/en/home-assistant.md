# Home Assistant and MQTT

[← README](../../README.md) | [Français](../fr/home-assistant.md)

## Setup

1. Configure the MQTT integration in Home Assistant with the same broker as the ESP32.
2. The device **Poulailler ESP32** appears under *Settings → Devices & services → MQTT*.

Entities: door, all [settings](settings.md#settings), alert, last event, opening and closing times, limit switches, button, WiFi signal, uptime, firmware. Supply voltage and peak motor current are added when the INA219 sensor is enabled.

A door stopped half-way is `unknown`, a controller without connection is `unavailable`.

## Automations

Entity ids depend on the Home Assistant version (`cover.porte_poulailler` or `cover.poulailler_esp32_porte_poulailler`): check them in *Developer tools → States*. Replace the notification service with yours.

Door not closed after sunset. Also covers an offline controller. Keep the 45 minutes above the closing offset:

```yaml
alias: "Coop – door not closed after sunset"
description: "Alert if the door is not closed 45 min after sunset"
trigger:
  - platform: sun
    event: sunset
    offset: "00:45:00"
condition:
  - condition: not
    conditions:
      - condition: state
        entity_id: cover.porte_poulailler
        state: "closed"
action:
  - service: notify.mobile_app_my_phone   # adapt to your notify service
    data:
      title: "🐔 Chicken coop"
      message: "The coop door is NOT closed 45 minutes after sunset!"
mode: single
```

Controller offline:

```yaml
alias: "Coop – controller offline"
trigger:
  - platform: state
    entity_id: cover.porte_poulailler
    to: "unavailable"
    for: "00:10:00"
action:
  - service: notify.mobile_app_my_phone
    data:
      message: "The coop controller has been offline for 10 minutes."
mode: single
```

Controller alert:

```yaml
alias: "Coop – controller alert"
trigger:
  - platform: state
    entity_id: sensor.poulailler_alerte
condition:
  - condition: template
    value_template: "{{ trigger.to_state.state not in ['-', 'unknown', 'unavailable'] }}"
action:
  - service: notify.mobile_app_my_phone
    data:
      message: "Coop alert: {{ trigger.to_state.state }}"
mode: queued
```

## MQTT topics

`poulailler` is the default `DEVICE_ID`. States are retained.

| Topic | Content |
|---|---|
| `poulailler/door/cmd` | command: `OPEN`, `CLOSE`, `STOP` |
| `poulailler/<id>/set` | command: new value of a [setting](settings.md#settings) |
| `poulailler/<id>` | current value of a setting |
| `poulailler/door/position` | `OPEN`, `CLOSED`, `OPENING`, `CLOSING`, `UNKNOWN` |
| `poulailler/alert` | [alert](settings.md#alerts), `-` if none |
| `poulailler/door/last_event` | `OPEN`, `CLOSE`, `STOP` |
| `poulailler/sunrise`, `poulailler/sunset` | effective opening and closing times |
| `poulailler/door/limit_switch_upper`, `poulailler/door/limit_switch_lower`, `poulailler/button/state` | `ON`, `OFF` |
| `poulailler/voltage`, `poulailler/peak_current` | mV, mA (INA219) |
| `poulailler/wifi/rssi`, `poulailler/uptime`, `poulailler/firmware` | dBm, seconds, version |
| `poulailler/status` | `online`, `offline` |
