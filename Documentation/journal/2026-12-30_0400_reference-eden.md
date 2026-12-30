# Référence de compilation et de tests

- **Contexte** : étape 2, Eden sans modification.
- **Fait** : compilation complète, exécution des tests, création du skill `eden-build`.
- **Résultat** : tout compile, 83 tests sur 83 réussis. L'assemblage de `eden.exe` échoue : six fonctions `__std_*` manquent. Le Qt fourni par Eden porte la mention « MSVC 2026 » et la bibliothèque C++ installée (14.44) ne contient pas les quatre fonctions recherchées.
- **Décision** : demander l'installation des Build Tools 2026 plutôt que remplacer Qt, pour garder exactement les dépendances d'Eden.
- **Incident** : la première exécution des tests a écrit dans le vrai dossier de données d'Eden. Seul `sdmc/FsAccessLog.txt`, un journal de débogage, a changé ; il est maintenant vide et son contenu antérieur n'est pas connu. Aucune sauvegarde touchée. `compiler.py` isole désormais les données ; vérifié : aucun fichier du vrai dossier modifié lors des exécutions suivantes.
- **Piste abandonnée** : ccache, sans aucun effet (1880 appels sur 1880 refusés) à cause des modules C++. Retiré.
- **Fichiers** : `scripts/compiler.py`, `scripts/outils.py`, `.claude/skills/eden-build/`, `Documentation/`, `Artefact/README.md`.
- **Doutes** : que les Build Tools 2026 suffisent reste à vérifier. Isolement prévu sous Windows seulement ; ailleurs, le script refuse de lancer les tests.
- **Suite** : installation par le propriétaire, reconfiguration, `tests.json`, vérification de `clangd`.
