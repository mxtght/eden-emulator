# Essais de 037557a90b, et contrôle des programmes plus rapide

- **Tests** : compilation reconfigurée, 178 tests d'Eden et 79 d'outils réussis.
- **Fenêtres** : sauvegardes déplacées vers un autre dossier, deux avancées, puis retour au premier dossier avec les fichiers recopiés. Aucune question, bonne partie chargée, tout est dans le cloud.
- **Installateur** `0.1.0-essai2` : installation, mise à jour, refus, lancement et désinstallation réussis. Le titre affiche la bonne révision.
- **Contrôle des programmes** : la recherche de données personnelles prenait plusieurs minutes par compilation. Elle ne lance plus la recherche détaillée quand le premier mot d'un terme est absent, et retire les accents d'un seul coup. Six fois plus rapide sur `eden-room.exe`.
- **Preuve que rien n'est affaibli** : mêmes réponses que l'ancienne version sur les 640 caractères concernés, 6 000 contenus tirés au hasard (2 261 propres, 3 739 fautifs) et `eden-room.exe`.
- **Fichiers** : `scripts/vie_privee.py`.
- **Doutes** : le cas du menu HOME émulé est testé dans le moteur, pas à l'écran.
- **Suite** : validation, relecture limitée aux changements, version candidate.
