# Structure du projet

- **Contexte** : dépôt limité à un `.gitignore` et à un premier commit. Poste Windows 11, Git 2.56.1 (Git Bash), PowerShell 5.1, Python 3.12.10, GnuPG 2.4.9 fourni avec Git. Node.js, `jq`, `gh`, `age` et 7-Zip sont absents.
- **But** : que tout ce qui concerne le projet reste dans son dossier et soit transportable.
- **Fait** : création de `Documentation/`, `Secrets/` et `Artefact/` avec leurs README, règles d'exclusion Git, `.worktreeinclude` et fins de ligne.
- **Décisions** : LF forcé pour les scripts, car `core.autocrlf=true` sur ce poste casserait les scripts `sh`. L'inventaire des secrets est un tableau à colonnes fixes, pour être lu par le script d'installation.
- **Fichiers** : `.gitignore`, `.gitattributes`, `.worktreeinclude`, `Secrets/README.md`, `Secrets/.env.example`, `Artefact/README.md`, `Documentation/README.md`.
- **Résultat** : structure en place.
- **Vérifications** : `git check-ignore` ignore `Secrets/.env`, `Secrets/sous/cle.pem`, `Artefact/logs/a.log`, `Artefact/vrac.txt` et `.claude/worktrees/` ; il laisse passer les trois exceptions et `.claude/settings.json`.
- **Doutes** : les secrets nécessaires à l'exécution ne sont pas encore connus ; `.worktreeinclude` ne prévoit que `Secrets/.env`.
- **Suite** : hooks Git.
