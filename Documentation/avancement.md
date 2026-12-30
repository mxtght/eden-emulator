# Avancement

À lire avec [`CLAUDE.md`](../CLAUDE.md) pour reprendre le projet.

## Fait

- Environnement : règles, hooks, scripts de migration.
- Dépôt raccordé au fork : historique d'initialisation sauvegardé (`Artefact/archives/`, branche locale `archive/init`), commits reportés sur `cloud-sync-dev` avec l'adresse `noreply`.
- Skills tiers copiés dans `.claude/skills/` : `systematic-debugging`, `test-driven-development`, `verification-before-completion`, `qt-cpp-review` ([détails](skills-tiers.md)).

## En cours

- Étape 1 : garde-fous (pre-push, restriction au fork, verrou de validation), puis publication des trois branches.

## À faire

- Étape 1 : vérifier `clangd` sur le code d'Eden (plugin activé).
- Corriger `qt_review_lint.py --diff` sous Windows, avec un test, ou garder la commande de remplacement.
- Étape 2 : compilation de référence, tests existants, skill `eden-build`.
- Partie locale de la [conception](conception-cloud-sync.md) : instantané, versions, restauration, file d'attente.
- Étape 4 : point d'arrêt, choix du service cloud par le propriétaire.
- Étapes 5 et 6 : développement par lots, validation, fusion vers `cloud-sync-main`.

## Blocages

- Aucun.
