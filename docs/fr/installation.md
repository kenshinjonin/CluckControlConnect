# Installation

[← README](../../README.fr.md) | [English](../en/installation.md)

## Matériel

| Pièce | Remarque |
|---|---|
| ESP32-WROOM-32 | AZ-Delivery DevKit v4 ou équivalent |
| Moteur DC 12 V ou vérin électrique | voir les [types de porte](settings.md#types-de-porte) |
| Pont en H L298N | |
| 2 fins de course | haut et bas ; optionnelles avec un vérin qui en a des internes et un INA219 |
| Bouton poussoir | |
| Alimentation | pour l'ESP32 et le moteur |
| Module DS3231 | recommandé : garde l'heure sans réseau |
| Convertisseur 12 V → 5 V, fusible | alimentation de l'ESP32, protection du 12 V |
| Module INA219 | optionnel : courant du moteur (3,2 A au plus) et tension d'alimentation |
| LED + 330 Ω, buzzer actif + 2N2222 + 1 kΩ | optionnels : alertes |

## Câblage

![Schéma de câblage](../img/wiring.fr.svg)

| Fonction | GPIO | Remarque |
|---|---|---|
| Bouton poussoir | 25 | contact vers GND, pull-up interne |
| EN moteur | 26 | |
| IN1 moteur | 27 | |
| IN2 moteur | 14 | |
| Fin de course haut | 32 | contact vers GND, pull-up interne |
| Fin de course bas | 33 | contact vers GND, pull-up interne |
| DS3231, INA219 | 21 (SDA), 22 (SCL) | INA219 : adresse 0x40, VIN+/VIN− en série sur le + d'alimentation du driver |
| Voyant d'alerte | 18 | vers GND par sa résistance |
| Buzzer d'alerte | 19 | par un transistor au-delà de 12 mA |

Le brochage se règle dans `src/config.cpp`. Les GPIO 6 à 11 sont réservés à la flash.

Retirer le cavalier ENA du L298N : l'ESP32 pilote cette entrée.

> 🔧 **Ajouter des résistances de 10 kΩ vers GND sur EN, IN1 et IN2, côté driver.** Pendant un reset, les broches de l'ESP32 flottent et le moteur peut démarrer seul ; le firmware ne peut pas l'empêcher.

## Compiler et téléverser

1. Cloner le dépôt :
   ```sh
   git clone https://github.com/kenshinjonin/CluckControlConnect.git
   ```
2. Copier `include/secrets_example.h` vers `include/secrets.h` : WiFi, broker MQTT, identifiants web, coordonnées GPS. Ce fichier est ignoré par git.
3. Hors de France, régler la règle de fuseau POSIX (`timezone`) dans `src/config.cpp`. Elle inclut l'heure d'été.
4. Débrancher le 12 V (ne jamais alimenter la carte à la fois par l'USB et la broche 5V), puis téléverser par USB :
   ```sh
   pio run -t upload
   ```

## Mise à jour OTA

Ouvrir `/update` sur l'interface web et envoyer `.pio/build/az-delivery-devkit-v4/firmware.bin`. La porte est arrêtée avant le redémarrage. Augmenter `FIRMWARE_VERSION` dans `include/config.h` à chaque version.

## Plusieurs poulaillers

Donner à chaque boîtier supplémentaire son identifiant (lettres minuscules, chiffres, `_`), qui préfixe ses topics MQTT et ses entités Home Assistant. Dans `platformio.ini` :

```ini
build_flags =
    -DCORE_DEBUG_LEVEL=0
    -DDEVICE_ID=\"poulailler2\"
```

## Sécurité réseau

- Les mots de passe WiFi, MQTT et web se lisent dans la flash par USB : utiliser un mot de passe web propre à ce boîtier.
- HTTP et MQTT (port 1883) ne sont pas chiffrés : utiliser un réseau IoT isolé.
- Limiter l'utilisateur MQTT à `poulailler/#` et `homeassistant/#`, en lecture et écriture.
- Connexion web : 5 échecs bloquent l'adresse IP pendant 5 minutes.
- Les commandes web ne sont acceptées que si la page est ouverte par l'adresse IP, pas par un nom d'hôte.

## Tests

```sh
pio test -e native
```

Sur un PC Linux, sans ESP32. `test_door` fait tourner le code du firmware face à une porte, un broker et une horloge simulés.
