# Protection de la copie des sauvegardes : une règle unique

- **Contexte** : quatrième relecture de `992bae068d`. Code : avis positif, trois défauts mineurs. Sécurité : aucun défaut dans `src/`, mais avis négatif pour le hook de protection. Le principe annoncé n'était pas appliqué par toutes les branches.
- **Cause** : chaque famille de commandes décidait seule si une cible inconnue comptait.
- **Fait** :
  - `ecritures` décrit ce que la commande écrit ou supprime, puis une seule règle décide, pour toutes les familles ;
  - les parents cités par un chemin relatif sont reconnus ;
  - les options de destination respectent la casse (`-t` n'est pas `-T`) ;
  - copier la copie ailleurs est accepté, même en miroir ;
  - `git stash --all` est refusé, car il retire du disque les fichiers ignorés ;
  - dans Eden, la relecture des sauvegardes ne démarre plus quand une question est ouverte, même si l'autre fenêtre vient de se fermer.
- **Fichiers** : `.claude/hooks/garde_sauvegardes.py`, `.claude/hooks/pre_tool_use.py`, `tests/test_garde_sauvegardes.py`, `src/yuzu/cloud_sync/controller.cpp`.
- **Vérifications** : 74 tests d'outils réussis. Le nouveau fichier contient 46 commandes à refuser et 28 à accepter ; l'ancien hook se trompait sur 40 des 74.
- **Doutes** : un programme absent des listes, ou un script, échappe à l'analyse ; l'en-tête du module le dit. Le cas des fenêtres n'a pas de test automatique et n'a pas été rejoué.
- **En attente du propriétaire** : verrou par les droits de fichiers Windows, seconde copie hors du PC, téléchargement de NSIS.
- **Suite** : compilation complète, validation, cinquième relecture.
