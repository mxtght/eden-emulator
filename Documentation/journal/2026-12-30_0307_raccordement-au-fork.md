# Raccordement au fork et règles du projet

- **Contexte** : le dépôt local ne contenait que l'initialisation, sans historique commun avec le fork.
- **But** : travailler sur l'historique d'Eden sans rien perdre ni publier de personnel, et fixer les règles durables avant de coder.
- **Fait** :
  - Historique local sauvegardé dans un bundle vérifié, `Artefact/archives/init_2026-12-30_*.bundle` (à conserver : seule copie de l'historique d'origine hors de ce dépôt), et dans la branche `archive/init`.
  - `origin` = fork, `upstream` = Eden avec URL de push neutralisée.
  - `cloud-sync-dev` créée depuis `origin/master`, puis six commits reportés un par un avec l'adresse `noreply`. Le commit vide de sens `init` (un `.gitignore` contenant `.git`) n'est pas reporté.
  - Règles 5 à 10 ajoutées à `CLAUDE.md`, création de `Documentation/avancement.md`.
- **Décisions** : `* text=auto` n'est pas repris dans `.gitattributes`, car il changerait les fins de ligne de tout Eden ; LF est imposé seulement à nos dossiers. Le report se fait dans un worktree, car l'application charge les hooks du dossier principal.
- **Échec corrigé** : lors d'un premier report, Git Bash a converti `archive/init:.gitignore` en chemin Windows et nos exclusions manquaient. Report refait avec `MSYS_NO_PATHCONV=1`, avant toute publication.
- **Fichiers** : `.gitignore`, `.gitattributes`, `CLAUDE.md`, `Documentation/avancement.md`.
- **Résultat** : contenu identique à `archive/init`, hors les deux fichiers fusionnés avec ceux d'Eden.
- **Vérifications** : bundle vérifié par Git ; chaque commit reporté contrôlé (auteur, message, contenu) : aucun e-mail, chemin ou nom personnel ; exclusions vérifiées avec `git check-ignore`.
- **Doutes** : aucun.
- **Suite** : garde-fous, à tester avant toute publication.
