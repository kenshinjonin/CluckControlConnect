# CluckControl Connect

[English](README.md) | **Français**

<p align="center">
  <img src="CluckControlConnect.png" alt="CluckControl Connect" width="200"/>
</p>

Firmware ESP32 pour porte automatique de poulailler : ouverture au lever du soleil, fermeture après le coucher, supervision par interface web et Home Assistant.

## Fonctionnalités

- **Horaires solaires** calculés localement, décalages réglables, heure minimale d'ouverture. Un événement manqué (redémarrage, coupure) est rattrapé.
- **Types de porte** : moteur et crémaillère, moteur et corde, vérin électrique.
- **Commande manuelle** : bouton poussoir, interface web, Home Assistant.
- **Sécurités** : fins de course, durée maximale de course, réouverture si la fermeture bloque, nombre d'essais limité, watchdog.
- **Matériel optionnel** : capteur de courant INA219 (détection d'obstacle, tension d'alimentation), voyant et buzzer d'alerte, horloge DS3231.
- **Home Assistant** par MQTT Discovery : porte, réglages, alertes.
- **Fonctionne sans réseau** une fois l'heure connue.
- **Mises à jour OTA** depuis l'interface web.

## Démarrage rapide

1. Câbler le [matériel](docs/fr/installation.md#matériel).
2. Copier `include/secrets_example.h` vers `include/secrets.h` et le remplir.
3. Compiler et téléverser avec [PlatformIO](https://platformio.org/) : `pio run -t upload`
4. Ouvrir `http://<adresse IP de l'ESP32>` et régler le [type de porte et le matériel installé](docs/fr/settings.md).
5. Tester l'ouverture, la fermeture et un carton sous la porte.

![Portes à crémaillère, à corde et à vérin](docs/img/door-types.fr.svg)

## Documentation

| Page | Contenu |
|---|---|
| [Installation](docs/fr/installation.md) | pièces, câblage, compilation, OTA, sécurité réseau, tests |
| [Fonctionnement et réglages](docs/fr/settings.md) | comportement de la porte, réglages, seuil d'obstacle, alertes |
| [Home Assistant et MQTT](docs/fr/home-assistant.md) | entités, topics, automatisations prêtes à coller |

## Licence

[MIT](LICENSE) – Kenshinjonin
