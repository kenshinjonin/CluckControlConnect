# Home Assistant et MQTT

[← README](../../README.fr.md) | [English](../en/home-assistant.md)

## Mise en place

1. Configurer l'intégration MQTT de Home Assistant sur le même broker que l'ESP32.
2. L'appareil **Poulailler ESP32** apparaît dans *Paramètres → Appareils et services → MQTT*.

Entités : porte, tous les [réglages](settings.md#réglages), alerte, dernier événement, heures d'ouverture et de fermeture, fins de course, bouton, signal WiFi, durée de fonctionnement, firmware. La tension d'alimentation et le courant max du moteur s'ajoutent quand le capteur INA219 est activé.

Une porte arrêtée à mi-course est `unknown`, un contrôleur sans connexion est `unavailable`.

## Automatisations

Les identifiants d'entités dépendent de la version de Home Assistant (`cover.porte_poulailler` ou `cover.poulailler_esp32_porte_poulailler`) : les vérifier dans *Outils de développement → États*. Remplacer le service de notification par le sien.

Porte non fermée après le coucher. Couvre aussi un contrôleur hors ligne. Garder les 45 minutes au-dessus du décalage de fermeture :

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

Contrôleur hors ligne :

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

Alerte du contrôleur :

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

## Topics MQTT

`poulailler` est le `DEVICE_ID` par défaut. Les états sont retenus.

| Topic | Contenu |
|---|---|
| `poulailler/door/cmd` | commande : `OPEN`, `CLOSE`, `STOP` |
| `poulailler/<id>/set` | commande : nouvelle valeur d'un [réglage](settings.md#réglages) |
| `poulailler/<id>` | valeur en vigueur d'un réglage |
| `poulailler/door/position` | `OPEN`, `CLOSED`, `OPENING`, `CLOSING`, `UNKNOWN` |
| `poulailler/alert` | [alerte](settings.md#alertes), `-` si aucune |
| `poulailler/door/last_event` | `OPEN`, `CLOSE`, `STOP` |
| `poulailler/sunrise`, `poulailler/sunset` | heures effectives d'ouverture et de fermeture |
| `poulailler/door/limit_switch_upper`, `poulailler/door/limit_switch_lower`, `poulailler/button/state` | `ON`, `OFF` |
| `poulailler/voltage`, `poulailler/peak_current` | mV, mA (INA219) |
| `poulailler/wifi/rssi`, `poulailler/uptime`, `poulailler/firmware` | dBm, secondes, version |
| `poulailler/status` | `online`, `offline` |
