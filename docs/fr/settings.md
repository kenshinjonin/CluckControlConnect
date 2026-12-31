# Fonctionnement et réglages

[← README](../../README.fr.md) | [English](../en/settings.md)

## Comportement de la porte

| Situation | Comportement |
|---|---|
| Jour / nuit | la porte est maintenue ouverte / fermée ; l'état est vérifié toutes les 30 s |
| Commande manuelle contraire à l'horaire | gardée jusqu'à la prochaine transition jour/nuit ; la nuit, 30 minutes au plus |
| Mode manuel | seules les commandes manuelles pilotent la porte |
| Bouton | ouvre ou ferme ; arrête la porte pendant un mouvement |
| Fermeture bloquée | la porte rouvre, nouvel essai une minute plus tard |
| 3 échecs de suite | `DOOR_JAMMED` : plus d'essai le jour, 3 de plus au maximum la nuit, espacés de 30 minutes |
| Porte qui ne tient pas sa position | arrêt après 5 mouvements automatiques entre deux transitions |
| Heure inconnue | automatisme figé, commandes manuelles disponibles |

Les délais et limites se règlent dans `src/config.cpp`.

![Fermeture, arrêt sur obstacle, réouverture, nouvel essai](../img/obstacle.fr.svg)

## Réglages

Modifiables depuis l'interface web ou Home Assistant, appliqués immédiatement, conservés après un redémarrage.

| Réglage | `<id>` | Valeurs | Défaut |
|---|---|---|---|
| Mode automatique | `auto_mode` | `ON`, `OFF` | `ON` |
| Pas d'ouverture avant | `min_opening` | `00:00` (inactif) à `11:59` | `00:00` |
| Décalage ouverture (depuis le lever) | `sunrise_offset` | −120 à 120 min | 0 |
| Décalage fermeture (depuis le coucher) | `sunset_offset` | −120 à 120 min | 20 |
| Type de porte 🔒 | `door_type` | voir ci-dessous | crémaillère |
| Durée max de course 🔒 | `max_travel` | 5 à 120 s | 22 |
| Fins de course 🔒 | `limit_switches` | `ON`, `OFF` | `ON` |
| Capteur de courant INA219 🔒 | `current_sensor` | `ON`, `OFF` | `OFF` |
| Seuil obstacle | `obstacle_current` | 0 (inactif) à 3000 mA | 0 |
| Seuil tension basse | `low_voltage` | 0 (inactif) à 26000 mV | 11000 |
| Voyant d'alerte | `alert_led` | `ON`, `OFF` | `OFF` |
| Buzzer d'alerte | `alert_buzzer` | `ON`, `OFF` | `OFF` |

- 🔒 Refusé pendant un mouvement de la porte.
- Régler la durée max un peu au-dessus de la course réelle : au-delà, le moteur est coupé.
- Les deux seuils demandent le capteur INA219.

## Types de porte

![Portes à crémaillère, à corde et à vérin](../img/door-types.fr.svg)

| Type | Valeur de `door_type` | Obstacle vu par le courant | Fins de course |
|---|---|---|---|
| Moteur et crémaillère | `Moteur et cremaillere` | dans les deux sens | obligatoires |
| Moteur et corde | `Moteur et corde` | à l'ouverture seulement | obligatoires |
| Vérin électrique | `Verin electrique` | dans les deux sens | optionnelles avec le capteur INA219 |

- **Corde** : un obstacle détend la corde, le courant ne monte pas. La fermeture n'est surveillée que par sa durée. La réouverture dispose de 50 % de temps en plus, pour rembobiner la corde.
- **Vérin sans fin de course externe** : il doit en avoir des internes ; l'arrivée est vue à la chute du courant. Aucun mouvement ne démarre si le capteur ne répond pas.

## Seuil d'obstacle

Sans lui, un moteur bloqué pousse jusqu'à la fin de la durée max de course.

1. Activer le capteur INA219.
2. Faire trois courses complètes.
3. Relever le courant max du dernier mouvement sur l'interface web.
4. Régler le seuil environ 50 % au-dessus.
5. Vérifier avec un carton sous la porte.

## Alertes

Affichées sur l'interface web et dans Home Assistant. Une alerte disparaît avec sa cause.

| Alerte | Signification |
|---|---|
| `LIMIT_SWITCH_FAULT` | deux fins de course actives : court-circuit ou interrupteur en panne, mouvements refusés |
| `DOOR_JAMMED` | 3 mouvements de suite en échec |
| `OBSTACLE_DETECTED` | courant du moteur au-dessus du seuil |
| `MOVEMENT_TIMEOUT` | bout de course non atteint à temps |
| `DOOR_DRIFTING` | la porte ne tient pas sa position, automatisme arrêté jusqu'à la prochaine transition |
| `CURRENT_SENSOR_FAULT` | INA219 activé mais muet |
| `LOW_VOLTAGE` | alimentation sous le seuil depuis 10 s |
| `TIME_UNKNOWN` | pas d'heure valide par NTP ou DS3231 depuis 5 minutes |
