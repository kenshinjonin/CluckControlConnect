# Évolutions envisagées

- Driver moteur DRV8871, TB6612FNG ou BTS7960 à la place du L298N : moins de pertes et d'échauffement.
- Démarrage et arrêt progressifs en PWM (`ledc`).
- Alimentation solaire : panneau, batterie LiFePO4, régulateur de charge.
- Capteur BME280 (température, humidité) et capteur de luminosité pour recouper le calcul du lever et du coucher.
