# Référence d'Eden complète

- **Contexte** : Build Tools 2026 installés par le propriétaire.
- **Fait** : compilation d'Eden sans modification reprise après le redémarrage du PC, puis tests ; création de `Documentation/reference/tests.json`.
- **Résultat** : `eden.exe` s'assemble. L'échec précédent venait bien des outils 2022.
- **Vérifications** : 83 tests d'Eden et 68 tests des outils réussis ; aucun dossier personnel dans les programmes.
- **Doutes** : `eden.exe` n'a pas été lancé.
- **Suite** : toute publication de code sur `cloud-sync-dev` exige désormais un rapport de tests.
