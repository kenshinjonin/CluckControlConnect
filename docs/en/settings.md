# Operation and settings

[← README](../../README.md) | [Français](../fr/settings.md)

## Door behaviour

| Situation | Behaviour |
|---|---|
| Day / night | the door is kept open / closed; the state is checked every 30 s |
| Manual command against the schedule | kept until the next day/night transition; at night, 30 minutes at most |
| Manual mode | only manual commands drive the door |
| Button | opens or closes; stops the door while it is moving |
| Closing blocked | the door reopens, new attempt one minute later |
| 3 failures in a row | `DOOR_JAMMED`: no more attempts by day, up to 3 more at night, 30 minutes apart |
| Door that does not hold its position | stopped after 5 automatic moves between two transitions |
| Time unknown | automation frozen, manual commands available |

Delays and limits are set in `src/config.cpp`.

![Closing, stop on obstacle, reopening, new attempt](../img/obstacle.en.svg)

## Settings

Changed from the web interface or Home Assistant, applied immediately, kept after a reboot.

| Setting (label) | `<id>` | Values | Default |
|---|---|---|---|
| Automatic mode (*Mode automatique*) | `auto_mode` | `ON`, `OFF` | `ON` |
| Earliest opening (*Pas d'ouverture avant*) | `min_opening` | `00:00` (off) to `11:59` | `00:00` |
| Opening offset from sunrise (*Decalage ouverture*) | `sunrise_offset` | −120 to 120 min | 0 |
| Closing offset from sunset (*Decalage fermeture*) | `sunset_offset` | −120 to 120 min | 20 |
| Door type (*Type de porte*) 🔒 | `door_type` | see below | rack |
| Max travel time (*Duree max de course*) 🔒 | `max_travel` | 5 to 120 s | 22 |
| Limit switches (*Fins de course*) 🔒 | `limit_switches` | `ON`, `OFF` | `ON` |
| INA219 sensor (*Capteur de courant INA219*) 🔒 | `current_sensor` | `ON`, `OFF` | `OFF` |
| Obstacle threshold (*Seuil obstacle*) | `obstacle_current` | 0 (off) to 3000 mA | 0 |
| Low voltage threshold (*Seuil tension basse*) | `low_voltage` | 0 (off) to 26000 mV | 11000 |
| Alert LED (*Voyant d'alerte*) | `alert_led` | `ON`, `OFF` | `OFF` |
| Alert buzzer (*Buzzer d'alerte*) | `alert_buzzer` | `ON`, `OFF` | `OFF` |

- 🔒 Refused while the door is moving.
- Set the max travel time slightly above the real one: beyond it, the motor is cut off.
- Both thresholds need the INA219 sensor.

## Door types

![Rack, rope and linear actuator doors](../img/door-types.en.svg)

| Type | `door_type` value | Obstacle seen by the current | Limit switches |
|---|---|---|---|
| Motor and rack | `Moteur et cremaillere` | both directions | required |
| Motor and rope | `Moteur et corde` | opening only | required |
| Linear actuator | `Verin electrique` | both directions | optional with the INA219 sensor |

- **Rope**: an obstacle slackens the rope, the current does not rise. Closing is only monitored by its duration. Reopening is allowed 50% more time, to rewind the rope.
- **Actuator without external limit switches**: it needs internal ones; the end of travel is seen when the current drops. No movement starts if the sensor does not respond.

## Obstacle threshold

Without it, a blocked motor pushes until the max travel time expires.

1. Enable the INA219 sensor.
2. Run three complete movements.
3. Read the peak current of the last movement on the web interface.
4. Set the threshold about 50% above.
5. Check with a cardboard box under the door.

## Alerts

Shown on the web interface and in Home Assistant. An alert clears when its cause does.

| Alert | Meaning |
|---|---|
| `LIMIT_SWITCH_FAULT` | both limit switches active: short circuit or broken switch, movements refused |
| `DOOR_JAMMED` | 3 failed movements in a row |
| `OBSTACLE_DETECTED` | motor current above the threshold |
| `MOVEMENT_TIMEOUT` | end of travel not reached in time |
| `DOOR_DRIFTING` | the door does not hold its position, automation stopped until the next transition |
| `CURRENT_SENSOR_FAULT` | INA219 enabled but not responding |
| `LOW_VOLTAGE` | supply below the threshold for 10 s |
| `TIME_UNKNOWN` | no valid time from NTP or DS3231 for 5 minutes |
