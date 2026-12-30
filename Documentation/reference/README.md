# Référence : Eden sans modification

Base : commit `b0af491727` de `master`, Windows 11, clang-cl 23.1.7, MSVC 14.44.

| Élément | Résultat |
| --- | --- |
| Compilation du code | Réussie |
| `tests.exe`, `eden-cli.exe`, `eden-room.exe` | Assemblés |
| `eden.exe` | **Échec** : Qt fourni par Eden compilé avec MSVC 2026, plus récent que les outils du poste |
| Tests d'Eden | 83 réussis, 0 échoué, 0 ignoré. Trois exécutions, dont deux avec des données isolées |

Aucun test d'Eden ne bénéficie donc de l'exception aux 100 %.

`tests.json`, lu par le verrou de validation, sera créé quand `eden.exe` sera aussi assemblé. Jusque-là, aucun code d'Eden ne peut être publié.
