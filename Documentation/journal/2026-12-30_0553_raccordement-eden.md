# Raccordement à Eden et historique

- **Contexte** : la synchronisation doit suivre les jeux.
- **Fait** :
  - `save_sync.{h,cpp}` relie les services de fichiers d'Eden au gestionnaire : ouverture, écritures, validation (`Commit`, y compris groupée) et arrêt du jeu.
  - Chaque écriture d'une sauvegarde suivie est vidée sur le disque, sinon l'instantané raterait des données.
  - Historique, export d'une version et délai d'envoi mesuré.
- **Défauts trouvés et corrigés** :
  - Un antivirus qui lisait le verrou faisait croire à un autre Eden : le verrou porte désormais sur un octet, pas sur l'ouverture du fichier. Reproduit par un test avant correction. C'est la cause probable, non prouvée, d'un échec de test apparu une fois.
  - Un renommage gêné par un antivirus échouait : il est retenté pendant une seconde environ.
  - Avec le chiffrement, un nouveau PC ne pouvait pas lister les jeux sauvegardés : ajout de l'index `keys/`.
- **Vérifications** : 61 cas réussis dans la suite rapide. La compilation avec Eden est en cours.
- **Doutes** : un jeu lancé depuis le menu HOME émulé n'est pas contrôlé avant son ouverture ; une divergence serait alors traitée comme un conflit au lancement suivant.
- **Suite** : interface.
