🇬🇧 **English version**

# CluckControl Connect
*CluckControl Connect – Automation and peace of mind for your chicken coop!*

<p align="center">
  <img src="CluckControlConnect.png" alt="CluckControl Connect" width="200"/>
</p>

## Overview

CluckControl Connect is an open source home automation system for automated chicken coop management: automatic door opening/closing based on sunrise/sunset, manual control, multiple safety layers, obstacle detection, remote supervision, Home Assistant integration, OTA updates... It drives rack, rope and linear actuator doors; the hardware is selected from the web interface or Home Assistant, without recompiling.

## Main Features

- **State-based sun scheduling**: the door is continuously kept in the expected state (open by day, closed by night). A missed event (reboot, network outage) is automatically caught up — the door will not stay open all night because of a missed minute.
- **Adjustable sunrise/sunset offsets**: opening and closing times can be shifted from −120 to +120 minutes from the web interface or Home Assistant (*Decalage ouverture* / *Decalage fermeture*). Hens go in at dusk rather than at astronomical sunset, so closing defaults to **+20 min**. Values are stored in NVS and survive reboots.
- **Earliest opening time**: the door never opens before the time set in the web interface or Home Assistant (*Pas d'ouverture avant*, `00:00` to `11:59`, `00:00` = disabled).
- **Automatic/manual mode**: in manual mode (confinement, absence, maintenance) only manual commands drive the door. The mode survives reboots; switch it from the web interface or Home Assistant.
- **Manual override**: a manual command (push button, web interface, MQTT/Home Assistant) that contradicts the automation suspends it until the next day/night transition. At night the override expires after 30 minutes (`nightRetryDelay`), so a forgotten OPEN or STOP does not leave the coop open until morning.
- **Safety layers**:
  - single-writer motor control: only one FreeRTOS task drives the H-bridge, MQTT and web commands go through a command queue — no race can reverse the motor while it runs;
  - enforced dead time (`motorReverseDeadTime`, 400 ms) before re-energising the motor, so a direction reversal never stacks inrush current on top of back-EMF;
  - motor automatically stopped when a limit switch is reached, or when it strains if a current sensor is installed;
  - maximum movement duration (*Duree max de course* setting, 22 s by default) with a `MOVEMENT_TIMEOUT` alert and a retry one minute later; after 3 consecutive failures a `DOOR_JAMMED` alert is raised: no further attempt by day, at most 3 more attempts 30 minutes apart at night;
  - when closing is blocked, the door reopens before the next attempt, to free a trapped hen. Without a current sensor, the motor pushes until the maximum duration expires; with one, it stops within a second (see *Hardware settings*);
  - a door that does not hold its position stops being driven after 5 automatic moves between two transitions (`DOOR_DRIFTING` alert);
  - detection of the impossible "both limit switches active" state (`LIMIT_SWITCH_FAULT` alert, movements refused while the fault persists);
  - push button acts as an emergency stop while the door is moving, and is edge-triggered so a stuck or shorted button cannot cycle the motor;
  - the automation freezes rather than acting on a bogus time if the RTC is missing or returns an implausible date, with a `TIME_UNKNOWN` alert after 5 minutes;
  - the motor task makes no network call: a stalled connection cannot delay the motor stop;
  - task watchdog (`esp_task_wdt`, 30 s): automatic reboot if a critical task freezes.
- **Full MQTT integration**: states, commands, Last Will Testament (`poulailler/status` online/offline), Home Assistant Discovery for all entities (door cover with real position, limit switches, button, RSSI, uptime, firmware version, effective opening/closing times, all settings, supply voltage and peak motor current, last event, alerts).
- **Secured web interface**: HTTP Basic authentication, per-IP failed-attempt limiting (an attacker only locks out their own address), anti-CSRF protection on door commands, settings and OTA updates.
- **Resilience**: the local automation keeps working even if WiFi or the MQTT broker is unreachable (non-blocking reconnections, full state republish once the broker is back).

## Required Hardware

- 1 × ESP32 (AZ-Delivery DevKit v4 or equivalent ESP32-WROOM-32)
- 1 × 12 V DC motor (rack or rope) or 12 V linear actuator
- 1 × L298N H-Bridge module
- 2 × Limit switches (top and bottom, lever type); optional with an actuator that has internal ones, provided an INA219 is installed
- 1 × Push button (manual control)
- 1 × Suitable power supply for the ESP32 and the motor
- 1 × DS3231 RTC module (optional but recommended for time accuracy)
- 1 × 2.4 GHz WiFi access
- Suitable wiring (wires, terminals; twisted pair recommended for the limit switches)
- (Optional) 1 × INA219 module (motor current and supply voltage)
- (Optional) 1 × LED with its resistor, 1 × active buzzer
- (Optional) 1 × Protective enclosure

### Wiring (default GPIO mapping)

| Function | GPIO | Note |
|---|---|---|
| Push button | 25 | internal pull-up, switch to GND |
| Motor Enable (EN) | 26 | |
| Motor IN1 | 27 | |
| Motor IN2 | 14 | |
| Upper limit switch | 32 | internal pull-up, switch to GND |
| Lower limit switch | 33 | internal pull-up, switch to GND |
| RTC DS3231 | 21 (SDA) / 22 (SCL) | default I²C bus |
| INA219 (optional) | 21 (SDA) / 22 (SCL) | address 0x40, VIN+/VIN− in series on the motor driver's positive supply |
| Alert LED (optional) | 18 | to GND through its resistor |
| Alert buzzer (optional) | 19 | active buzzer, through a transistor above 12 mA |

> ⚠️ GPIO 6–11 are reserved for the internal SPI flash and must never be used. The mapping can be changed in `src/config.cpp`.

> 🔧 **Strongly recommended: 10 kΩ pull-down resistors to GND on EN, IN1 and IN2, on the driver side.** During a reset (watchdog, OTA, brownout) the ESP32 pins revert to floating inputs for a few hundred milliseconds before the firmware puts the motor at rest. An H-bridge with floating inputs has undefined behaviour — three resistors eliminate a whole class of failures that firmware cannot cover.

## Hardware settings

Set from the web interface or Home Assistant, applied immediately and kept after a reboot. Settings that affect the motor are refused while the door is moving. MQTT topics: `poulailler/<id>` (state) and `poulailler/<id>/set`.

| Setting | `<id>` | Effect |
|---|---|---|
| Door type | `door_type` | see below |
| Max travel time (s) | `max_travel` | motor cut-off; set it slightly above the real travel time |
| Limit switches | `limit_switches` | can only be disabled with an actuator and the current sensor |
| INA219 current sensor | `current_sensor` | enables voltage, current and the two thresholds below |
| Obstacle threshold (mA) | `obstacle_current` | 0 = off |
| Low voltage threshold (mV) | `low_voltage` | `LOW_VOLTAGE` alert, 0 = off |
| Alert LED / buzzer | `alert_led`, `alert_buzzer` | LED blinks, buzzer beeps every 30 s while an alert is present |

Door types (`door_type` value):
- **Motor and rack** (`Moteur et cremaillere`, default): obstacle detected in both directions.
- **Motor and rope** (`Moteur et corde`): the door goes down by its own weight, an obstacle slackens the rope and the current does not rise. Closing is therefore only monitored by its duration, and the reopening time is extended by half to rewind the rope.
- **Electric actuator** (`Verin electrique`): can run without external limit switches if it has internal ones and the INA219 is enabled; the end of travel is seen when the current drops. Without a working sensor, no movement is started.

Obstacle threshold calibration: enable the sensor, run a few complete movements, read the peak current of the last movement, set the threshold about 50% above, then check with a cardboard box under the door. The INA219 measures up to 3.2 A.

## Alerts

Shown in the web interface and published on `poulailler/alert` (`-` when there is none). An alert disappears when its cause does.

| Alert | Meaning |
|---|---|
| `LIMIT_SWITCH_FAULT` | both limit switches active: short circuit or broken switch, movements refused |
| `DOOR_JAMMED` | 3 consecutive failed movements |
| `OBSTACLE_DETECTED` | motor current above the obstacle threshold, new attempt pending |
| `MOVEMENT_TIMEOUT` | end of travel not reached in time, new attempt pending |
| `DOOR_DRIFTING` | the door does not hold its position, automation stopped until the next transition |
| `CURRENT_SENSOR_FAULT` | INA219 enabled but not responding |
| `LOW_VOLTAGE` | supply below the threshold for 10 s |
| `TIME_UNKNOWN` | neither NTP nor RTC, automation frozen |

## Planned Hardware Evolutions

- **Modern motor driver** (DRV8871, TB6612FNG or BTS7960) to replace the L298N: much lower voltage drop (the L298N wastes ~2 V), less heat, current sensing available.
- **PWM soft start/stop** (ESP32 `ledc`) to reduce mechanical stress on the door and the motor.
- **Solar power** (panel + LiFePO4 battery + charge controller) for a fully autonomous coop.
- **Coop environment sensors** (BME280: temperature/humidity) and an optional light sensor as a plausibility cross-check of the computed sunrise/sunset.

## Installation

### Prerequisites
- [PlatformIO](https://platformio.org/) (VS Code extension or CLI)

### Deployment
1. Clone this repository:
   ```sh
   git clone https://github.com/kenshinjonin/CluckControlConnect.git
   ```
2. Copy `include/secrets_example.h` to `include/secrets.h` and fill in your WiFi, MQTT and web credentials, and your GPS coordinates (never commit `secrets.h`!). Outside France, set your POSIX timezone rule in `src/config.cpp` (`timezone`): it also handles daylight saving time.
3. Build and upload the firmware to the ESP32 using PlatformIO
4. Access the web interface via the ESP32's IP address
5. Set the door type, the max travel time and the installed hardware (see *Hardware settings*), then test opening, closing and a cardboard box under the door

## Usage

- Control and supervision via the secured web interface (live status, OPEN/CLOSE/STOP commands, settings, link to OTA update page); commands are only accepted when the page is opened by IP address
- Automatic integration into Home Assistant via MQTT Discovery
- MQTT commands on `poulailler/door/cmd`: `OPEN`, `CLOSE`, `STOP`
- Sunrise/sunset offsets in minutes on `poulailler/sunrise_offset/set` and `poulailler/sunset_offset/set` (also exposed as *number* entities in Home Assistant)
- Automatic mode on `poulailler/auto_mode/set` (`ON`/`OFF`), earliest opening time on `poulailler/min_opening/set` (`HH:MM`)
- OTA updates via `/update` (same credentials and anti-CSRF checks as door commands; the door is stopped before the reboot). Remember to bump `FIRMWARE_VERSION` in `include/config.h` — it is reported in the *Firmware* sensor and in the device info panel.
- Several coops on the same broker: build each extra board with `build_flags = -DDEVICE_ID=\"poulailler2\"` (lowercase, digits, `_`). It prefixes every MQTT topic and Home Assistant ID; the default `poulailler` keeps existing topics and entities.
- Tests run on the PC, no ESP32 needed: `pio test -e native`. `test_door` runs the real door, time and MQTT code against a simulated door, broker and clock (requires Linux).
- Network hardening (no code): the WiFi, MQTT and web passwords can be read from the flash by anyone with USB access to the coop, and HTTP Basic / MQTT on port 1883 travel unencrypted. Put the board on an isolated IoT SSID, restrict its MQTT user to `poulailler/#` and `homeassistant/#` (write access to `poulailler/door/cmd` is needed to clear retained commands), and use a web password unique to this device.

## Home Assistant: "door not closed after sunset" alert

Thanks to the Last Will Testament and the discovery based on the real door position, Home Assistant can reliably tell "closed" from "controller offline". Recommended safety automation:

1. Make sure the **MQTT integration** is configured in Home Assistant and points to the same broker as the ESP32.
2. After the first connection, the device **"Poulailler ESP32"** appears under *Settings → Devices & Services → MQTT*. Note the entity id of the door cover (`cover.porte_poulailler` or `cover.poulailler_esp32_porte_poulailler` depending on the Home Assistant version — check it in *Developer Tools → States*).
3. Create a new automation (*Settings → Automations → Create → Edit in YAML*) and paste:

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

Note: the `not closed` condition also matches the `unknown` state (door stopped half-way) and the `unavailable` state — you are alerted too if the ESP32 is down at that time. If the closing offset exceeds 40 minutes, increase the 45-minute delay accordingly. To be warned earlier about outages, add:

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

To receive the controller's alerts (jammed door, obstacle, low voltage...), adapting the entity id:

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

## License

This project is licensed under the MIT License. See the [LICENSE](LICENSE) file.

## Author
Kenshinjonin – 2025


---
***************************************************************
---


🇫🇷 **Version française**

# CluckControl Connect
*CluckControl Connect – Automatisation et sérénité pour votre poulailler !*

<p align="center">
  <img src="CluckControlConnect.png" alt="CluckControl Connect" width="200"/>
</p>

## Présentation

CluckControl Connect est un système domotique open source pour la gestion automatisée d'un poulailler : ouverture/fermeture de porte selon le lever/coucher du soleil, contrôle manuel, sécurités multiples, détection d'obstacle, supervision à distance, intégration Home Assistant, mises à jour OTA... Il pilote les portes à crémaillère, à corde et à vérin ; le matériel se choisit depuis l'interface web ou Home Assistant, sans recompiler.

## Fonctionnalités principales

- **Asservissement jour/nuit basé sur l'état** : la porte est maintenue en continu dans l'état attendu (ouverte le jour, fermée la nuit). Un événement manqué (reboot, coupure réseau) est rattrapé automatiquement — la porte ne restera pas ouverte toute la nuit pour une minute ratée.
- **Temporisations réglables autour du lever/coucher** : les horaires d'ouverture et de fermeture sont décalables de −120 à +120 minutes depuis l'interface web ou Home Assistant (*Decalage ouverture* / *Decalage fermeture*). Les poules rentrent à la tombée du jour et non au coucher astronomique : la fermeture est donc décalée de **+20 min** par défaut. Les valeurs sont conservées en NVS et survivent aux redémarrages.
- **Heure minimale d'ouverture** : la porte n'ouvre jamais avant l'heure réglée dans l'interface web ou Home Assistant (*Pas d'ouverture avant*, de `00:00` à `11:59`, `00:00` = désactivé).
- **Mode automatique/manuel** : en mode manuel (confinement, absence, entretien), seules les commandes manuelles pilotent la porte. Le mode survit aux redémarrages et se change depuis l'interface web ou Home Assistant.
- **Priorité manuelle** : une commande manuelle (bouton poussoir, interface web, MQTT/Home Assistant) qui contredit l'automatisme le suspend jusqu'à la prochaine transition jour/nuit. La nuit, cette priorité expire au bout de 30 minutes (`nightRetryDelay`) : un « ouvrir » ou un « stop » oublié ne laisse pas le poulailler ouvert jusqu'au matin.
- **Sécurités** :
  - pilotage moteur à écrivain unique : une seule tâche FreeRTOS commande le pont en H, les commandes MQTT et web passent par une file — aucune course ne peut inverser le moteur en pleine course ;
  - temps mort imposé (`motorReverseDeadTime`, 400 ms) avant toute réalimentation du moteur, pour ne jamais cumuler courant d'appel et force contre-électromotrice lors d'une inversion ;
  - arrêt automatique du moteur à l'atteinte d'une fin de course, ou quand il force si un capteur de courant est installé ;
  - durée maximale de mouvement (réglage *Duree max de course*, 22 s par défaut) avec alerte `MOVEMENT_TIMEOUT` et nouvelle tentative une minute plus tard ; après 3 échecs consécutifs, alerte `DOOR_JAMMED` : plus aucun essai le jour, au plus 3 essais supplémentaires espacés de 30 minutes la nuit ;
  - fermeture bloquée : la porte rouvre avant l'essai suivant, pour libérer une poule coincée. Sans capteur de courant, le moteur pousse jusqu'au terme de la durée maximale ; avec, il s'arrête en moins d'une seconde (voir *Réglages matériels*) ;
  - une porte qui ne tient pas sa position n'est plus pilotée après 5 mouvements automatiques entre deux transitions (alerte `DOOR_DRIFTING`) ;
  - détection de l'état impossible « deux fins de course actives » (alerte `LIMIT_SWITCH_FAULT`, mouvements refusés tant que la panne persiste) ;
  - le bouton poussoir sert d'arrêt d'urgence pendant un mouvement, et est déclenché sur front afin qu'un bouton collé ou un fil en court-circuit ne puisse pas faire cycler le moteur ;
  - l'automatisme se fige plutôt que d'agir sur une heure fantaisiste si la RTC est absente ou renvoie une date invraisemblable, avec une alerte `TIME_UNKNOWN` au bout de 5 minutes ;
  - la tâche du moteur ne fait aucun appel réseau : une connexion bloquée ne peut pas retarder l'arrêt du moteur ;
  - watchdog de tâches (`esp_task_wdt`, 30 s) : reboot automatique si une tâche critique se fige.
- **Intégration MQTT complète** : états, commandes, Last Will Testament (`poulailler/status` online/offline), Home Assistant Discovery pour toutes les entités (cover de porte avec position réelle, fins de course, bouton, RSSI, uptime, version du firmware, horaires effectifs d'ouverture/fermeture, tous les réglages, tension d'alimentation et courant max du moteur, dernier événement, alertes).
- **Interface web sécurisée** : authentification HTTP Basic, limitation des tentatives par adresse IP (un attaquant ne verrouille que sa propre adresse), protection anti-CSRF sur les commandes de porte, les réglages et les mises à jour OTA.
- **Résilience** : l'automatisme local continue de fonctionner même si le WiFi ou le broker MQTT est injoignable (reconnexions non bloquantes, republication complète des états au retour du broker).

## Matériel nécessaire

- 1 × ESP32 (AZ-Delivery DevKit v4 ou équivalent ESP32-WROOM-32)
- 1 × Moteur DC 12 V (crémaillère ou corde) ou vérin électrique 12 V
- 1 × Module pont en H L298N
- 2 × Capteurs de fin de course (haut et bas, type interrupteur à levier) ; optionnels avec un vérin qui en a des internes, si un INA219 est installé
- 1 × Bouton poussoir (contrôle manuel)
- 1 × Alimentation adaptée pour l'ESP32 et le moteur
- 1 × Module RTC DS3231 (optionnel mais recommandé pour la précision horaire)
- 1 × Accès WiFi 2,4 GHz
- Câblage adapté (fils, borniers ; paire torsadée recommandée pour les fins de course)
- (Optionnel) 1 × Module INA219 (courant du moteur et tension d'alimentation)
- (Optionnel) 1 × LED avec sa résistance, 1 × buzzer actif
- (Optionnel) 1 × Boîtier de protection

### Câblage (brochage par défaut)

| Fonction | GPIO | Remarque |
|---|---|---|
| Bouton poussoir | 25 | pull-up interne, contact vers GND |
| Enable moteur (EN) | 26 | |
| IN1 moteur | 27 | |
| IN2 moteur | 14 | |
| Fin de course haut | 32 | pull-up interne, contact vers GND |
| Fin de course bas | 33 | pull-up interne, contact vers GND |
| RTC DS3231 | 21 (SDA) / 22 (SCL) | bus I²C par défaut |
| INA219 (optionnel) | 21 (SDA) / 22 (SCL) | adresse 0x40, VIN+/VIN− en série sur le + d'alimentation du driver moteur |
| LED d'alerte (optionnelle) | 18 | vers GND par sa résistance |
| Buzzer d'alerte (optionnel) | 19 | buzzer actif, par un transistor au-delà de 12 mA |

> ⚠️ Les GPIO 6 à 11 sont réservés à la flash SPI interne et ne doivent jamais être utilisés. Le brochage est modifiable dans `src/config.cpp`.

> 🔧 **Vivement recommandé : résistances de tirage bas 10 kΩ vers GND sur EN, IN1 et IN2, côté driver.** Lors d'un reset (watchdog, OTA, brownout), les broches de l'ESP32 repassent en entrée flottante pendant quelques centaines de millisecondes avant que le firmware ne mette le moteur à l'arrêt. Un pont en H avec des entrées flottantes a un comportement indéfini — trois résistances suppriment toute une classe de pannes que le logiciel ne peut pas couvrir.

## Réglages matériels

Modifiables depuis l'interface web ou Home Assistant, appliqués immédiatement et conservés après un redémarrage. Ceux qui touchent au moteur sont refusés pendant un mouvement. Topics MQTT : `poulailler/<id>` (état) et `poulailler/<id>/set`.

| Réglage | `<id>` | Effet |
|---|---|---|
| Type de porte | `door_type` | voir ci-dessous |
| Durée max de course (s) | `max_travel` | coupure du moteur ; à régler un peu au-dessus de la course réelle |
| Fins de course | `limit_switches` | désactivables seulement avec un vérin et le capteur de courant |
| Capteur de courant INA219 | `current_sensor` | active la tension, le courant et les deux seuils suivants |
| Seuil obstacle (mA) | `obstacle_current` | 0 = inactif |
| Seuil tension basse (mV) | `low_voltage` | alerte `LOW_VOLTAGE`, 0 = inactif |
| Voyant / buzzer d'alerte | `alert_led`, `alert_buzzer` | le voyant clignote, le buzzer bipe toutes les 30 s tant qu'une alerte est présente |

Types de porte (valeur de `door_type`) :
- **Moteur et crémaillère** (`Moteur et cremaillere`, par défaut) : obstacle détecté dans les deux sens.
- **Moteur et corde** (`Moteur et corde`) : la porte descend par son poids, un obstacle détend la corde et le courant ne monte pas. La fermeture n'est donc surveillée que par sa durée, et la réouverture dispose de moitié plus de temps pour rembobiner la corde.
- **Vérin électrique** (`Verin electrique`) : peut se passer de fins de course externes s'il en a des internes et si l'INA219 est activé ; l'arrivée est vue à la chute du courant. Sans capteur en état de marche, aucun mouvement n'est lancé.

Réglage du seuil d'obstacle : activer le capteur, faire quelques courses complètes, relever le courant max du dernier mouvement, régler le seuil environ 50 % au-dessus, puis vérifier avec un carton sous la porte. L'INA219 mesure jusqu'à 3,2 A.

## Alertes

Affichées dans l'interface web et publiées sur `poulailler/alert` (`-` s'il n'y en a pas). Une alerte disparaît avec sa cause.

| Alerte | Signification |
|---|---|
| `LIMIT_SWITCH_FAULT` | deux fins de course actives : court-circuit ou interrupteur en panne, mouvements refusés |
| `DOOR_JAMMED` | 3 mouvements consécutifs en échec |
| `OBSTACLE_DETECTED` | courant du moteur au-dessus du seuil d'obstacle, nouvelle tentative prévue |
| `MOVEMENT_TIMEOUT` | bout de course non atteint à temps, nouvelle tentative prévue |
| `DOOR_DRIFTING` | la porte ne tient pas sa position, automatisme arrêté jusqu'à la prochaine transition |
| `CURRENT_SENSOR_FAULT` | INA219 activé mais muet |
| `LOW_VOLTAGE` | alimentation sous le seuil depuis 10 s |
| `TIME_UNKNOWN` | ni NTP ni RTC, automatisme figé |

## Évolutions matérielles envisagées

- **Driver moteur moderne** (DRV8871, TB6612FNG ou BTS7960) en remplacement du L298N : chute de tension bien plus faible (le L298N perd ~2 V), moins d'échauffement, mesure de courant disponible.
- **Démarrage/arrêt progressif en PWM** (`ledc` de l'ESP32) pour ménager la mécanique de la porte et le moteur.
- **Alimentation solaire** (panneau + batterie LiFePO4 + régulateur de charge) pour un poulailler totalement autonome.
- **Capteurs d'ambiance** (BME280 : température/humidité) et éventuellement un capteur de luminosité en recoupement de plausibilité du calcul lever/coucher.

## Installation

### Prérequis
- [PlatformIO](https://platformio.org/) (extension VS Code ou CLI)

### Déploiement
1. Clonez ce dépôt :
   ```sh
   git clone https://github.com/kenshinjonin/CluckControlConnect.git
   ```
2. Copiez `include/secrets_example.h` vers `include/secrets.h` et renseignez vos identifiants WiFi, MQTT et web, et vos coordonnées GPS (ne jamais versionner `secrets.h` !). Hors de France, réglez la règle de fuseau POSIX dans `src/config.cpp` (`timezone`) : elle gère aussi l'heure d'été.
3. Compilez et téléversez le firmware sur l'ESP32 via PlatformIO
4. Accédez à l'interface web via l'adresse IP de l'ESP32
5. Réglez le type de porte, la durée max de course et le matériel installé (voir *Réglages matériels*), puis testez l'ouverture, la fermeture et un carton sous la porte

## Utilisation

- Contrôle et supervision via l'interface web sécurisée (état en direct, commandes OUVRIR/FERMER/STOP, réglages, lien vers la page de mise à jour OTA) ; les commandes ne sont acceptées que si la page est ouverte par l'adresse IP
- Intégration automatique dans Home Assistant via MQTT Discovery
- Commandes MQTT sur `poulailler/door/cmd` : `OPEN`, `CLOSE`, `STOP`
- Décalages lever/coucher en minutes sur `poulailler/sunrise_offset/set` et `poulailler/sunset_offset/set` (également exposés comme entités *number* dans Home Assistant)
- Mode automatique sur `poulailler/auto_mode/set` (`ON`/`OFF`), heure minimale d'ouverture sur `poulailler/min_opening/set` (`HH:MM`)
- Mises à jour OTA via `/update` (mêmes identifiants et même protection anti-CSRF que les commandes ; la porte est arrêtée avant le redémarrage). Pensez à incrémenter `FIRMWARE_VERSION` dans `include/config.h` : la valeur est remontée dans le capteur *Firmware* et dans la fiche de l'appareil.
- Plusieurs poulaillers sur le même broker : compilez chaque boîtier supplémentaire avec `build_flags = -DDEVICE_ID=\"poulailler2\"` (minuscules, chiffres, `_`). Ce préfixe s'applique à tous les topics MQTT et identifiants Home Assistant ; la valeur par défaut `poulailler` conserve les topics et entités existants.
- Tests sur PC, sans ESP32 : `pio test -e native`. `test_door` fait tourner le vrai code de la porte, de l'heure et de MQTT face à une porte, un broker et une horloge simulés (Linux requis).
- Durcissement réseau (sans code) : les mots de passe WiFi, MQTT et web se lisent dans la flash par quiconque branche un câble USB au poulailler, et HTTP Basic / MQTT sur le port 1883 circulent en clair. Placez le boîtier sur un SSID IoT isolé, limitez son utilisateur MQTT à `poulailler/#` et `homeassistant/#` (l'écriture sur `poulailler/door/cmd` est nécessaire pour effacer les commandes retenues), et utilisez un mot de passe web propre à ce boîtier.

## Home Assistant : alerte « porte non fermée après le coucher »

Grâce au Last Will Testament et à la discovery basée sur la position réelle de la porte, Home Assistant distingue de façon fiable « fermée » de « contrôleur hors ligne ». Automatisation de sécurité recommandée :

1. Vérifiez que l'**intégration MQTT** est configurée dans Home Assistant et pointe vers le même broker que l'ESP32.
2. Après la première connexion, l'appareil **« Poulailler ESP32 »** apparaît dans *Paramètres → Appareils et services → MQTT*. Notez l'identifiant d'entité du cover de porte (`cover.porte_poulailler` ou `cover.poulailler_esp32_porte_poulailler` selon la version de Home Assistant — vérifiez dans *Outils de développement → États*).
3. Créez une nouvelle automatisation (*Paramètres → Automatisations → Créer → Modifier en YAML*) et collez :

```yaml
alias: "Poulailler – porte non fermée après le coucher"
description: "Alerte si la porte n'est pas fermée 45 min après le coucher du soleil"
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
  - service: notify.mobile_app_mon_telephone   # à adapter à votre service de notification
    data:
      title: "🐔 Poulailler"
      message: "La porte du poulailler n'est PAS fermée 45 minutes après le coucher du soleil !"
mode: single
```

Remarque : la condition « non fermée » couvre aussi l'état `unknown` (porte arrêtée à mi-course) et l'état `unavailable` — vous êtes donc alerté également si l'ESP32 est hors service à ce moment-là. Si le décalage de fermeture dépasse 40 minutes, augmentez d'autant le délai de 45 minutes. Pour être prévenu plus tôt d'une panne, ajoutez :

```yaml
alias: "Poulailler – contrôleur hors ligne"
trigger:
  - platform: state
    entity_id: cover.porte_poulailler
    to: "unavailable"
    for: "00:10:00"
action:
  - service: notify.mobile_app_mon_telephone
    data:
      message: "Le contrôleur du poulailler est hors ligne depuis 10 minutes."
mode: single
```

Pour recevoir les alertes du contrôleur (porte bloquée, obstacle, tension basse...), en adaptant l'identifiant d'entité :

```yaml
alias: "Poulailler – alerte du contrôleur"
trigger:
  - platform: state
    entity_id: sensor.poulailler_alerte
condition:
  - condition: template
    value_template: "{{ trigger.to_state.state not in ['-', 'unknown', 'unavailable'] }}"
action:
  - service: notify.mobile_app_mon_telephone
    data:
      message: "Alerte poulailler : {{ trigger.to_state.state }}"
mode: queued
```

## Licence

Ce projet est sous licence MIT. Voir le fichier [LICENSE](LICENSE).

## Auteur
Kenshinjonin – 2025

---
