# Référence : Eden sans modification

Base : commit `b0af491727` de `eden-main` (alors nommée `master`), Windows 11, clang-cl 23.1.7, Visual Studio Build Tools 2026.

| Élément | Résultat |
| --- | --- |
| Compilation du code | Réussie |
| `eden.exe`, `tests.exe`, `eden-cli.exe`, `eden-room.exe` | Assemblés, sans dossier personnel à l'intérieur |
| Tests d'Eden | 83 réussis, 0 échoué, 0 ignoré, avec des données isolées |

Aucun test d'Eden ne bénéficie donc de l'exception aux 100 %.

Les tests `CoreTiming*` se figent parfois avec ce même programme : 21 exécutions sur 7336 ([preuve](../journal/2026-12-30_2145_test-eden-fige.md)). Une suite figée reste un échec.

`tests.json` donne le nombre minimal de tests réussis exigé par le verrou de validation, nos tests compris. Il n'est pas limité à la référence d'Eden : le relever quand des tests sont ajoutés.
