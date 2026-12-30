# Outils et script de compilation

- **Contexte** : étape 2, compiler Eden sans modification pour obtenir une référence.
- **But** : une commande unique, reproductible sur un autre poste.
- **Fait** : `scripts/outils.py` installe CMake, Ninja, ccache et glslang dans `Artefact/outils/`, à des versions figées et avec contrôle des empreintes. `scripts/compiler.py` prépare l'environnement Visual Studio, configure, compile et lance les suites de tests. L'installateur ne signale plus comme manquant un secret recréé automatiquement. Règles, prérequis et tableau des hooks mis à jour.
- **Fichiers** : `scripts/outils.py`, `scripts/compiler.py`, `scripts/installer.py`, `scripts/commun.py`, `tests/test_migration.py`, `CLAUDE.md`, `Documentation/README.md`, `Artefact/README.md`, `Secrets/README.md`.
- **Échecs** : la première configuration a échoué, faute de `glslangValidator`. Le garde-fou a refusé la lecture du dépôt GitHub de glslang, absent des dépendances de `cpmfile.json`. Il n'a pas été assoupli : l'outil vient des paquets officiels MSYS2, une source documentée par Eden (`docs/Deps.md`).
- **Décision** : pas de SDK Vulkan complet. Seul `glslangValidator` est exigé à la configuration ; le SDK demande un installeur et l'acceptation d'une licence.
- **Vérifications** : installation des outils essayée dans un dossier vide, puis relancée sans effet. Sept tests de migration réussis. Configuration d'Eden réussie, compilation en cours au moment d'écrire cette entrée.
- **Doutes** : MSYS2 peut retirer d'anciennes versions de son miroir ; il faudra alors mettre à jour version et empreinte. La version minimale de `gh` n'est pas établi.
- **Suite** : résultat de la compilation, référence des tests, skill `eden-build`.
