# Avancement

À lire avec [`CLAUDE.md`](../CLAUDE.md) pour reprendre le projet.

## Fait

- Environnement : règles, hooks, scripts de migration.
- Dépôt raccordé au fork : historique d'initialisation sauvegardé (`Artefact/archives/`, branche locale `archive/init`), commits reportés sur `cloud-sync-dev` avec l'adresse `noreply`.
- Étape 1 : garde-fous testés, trois branches `cloud-sync-*` publiées.
- Étape 3 : [conception](conception-cloud-sync.md) et skill `eden-save-sync`.
- Outils de compilation : `scripts/outils.py`, `scripts/compiler.py`.
- Skills tiers copiés dans `.claude/skills/` : `systematic-debugging`, `test-driven-development`, `verification-before-completion`, `qt-cpp-review` ([détails](skills-tiers.md)).
- Étape 2 : [référence](reference/README.md). Eden sans modification compile entièrement, `eden.exe` compris, et tous ses tests passent.
- Étape 4 : conception validée par le propriétaire, application OneDrive inscrite.

## En cours

- Étape 5, branche locale `agent/stockage-local` : stockage, chiffrement, Backblaze B2, OneDrive et service faits ; raccordement à Eden en cours, puis interface et installateur.

## À faire

- Étape 1 : vérifier `clangd` sur le code d'Eden (plugin activé).
- Corriger `qt_review_lint.py --diff` sous Windows, avec un test, ou garder la commande de remplacement.
- Essais réels : le propriétaire se connecte au compte OneDrive neutre et crée un compte Backblaze.
- Étape 6 : validation, fusion vers `cloud-sync-main`.

## Blocages

Aucun.
