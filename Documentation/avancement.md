# Avancement

À lire avec [`CLAUDE.md`](../CLAUDE.md) pour reprendre le projet.

## Fait

- Environnement : règles, hooks, scripts de migration.
- Dépôt raccordé au fork : historique d'initialisation sauvegardé (`Artefact/archives/`, branche locale `archive/init`), commits reportés sur `cloud-sync-dev` avec l'adresse `noreply`.
- Étape 1 : garde-fous testés, trois branches `cloud-sync-*` publiées.
- Étape 3 : [conception](conception-cloud-sync.md) et skill `eden-save-sync`.
- Outils de compilation : `scripts/outils.py`, `scripts/compiler.py`.
- Skills tiers copiés dans `.claude/skills/` : `systematic-debugging`, `test-driven-development`, `verification-before-completion`, `qt-cpp-review` ([détails](skills-tiers.md)).

## En cours

- Étape 2 : [référence](reference/README.md). Tests d'Eden au vert ; il manque l'assemblage de `eden.exe`.
- Étape 4 : conception présentée au propriétaire, **en attente de sa validation**.

## À faire

- Étape 1 : vérifier `clangd` sur le code d'Eden (plugin activé).
- Corriger `qt_review_lint.py --diff` sous Windows, avec un test, ou garder la commande de remplacement.
- Étape 2 : après installation des Build Tools 2026, compiler entièrement puis créer `Documentation/reference/tests.json`.
- Après validation : reprendre ou réécrire le prototype local (branche locale `agent/stockage-local`, non fusionnée).
- Étapes 5 et 6 : développement par lots, validation, fusion vers `cloud-sync-main`.

## Blocages

- `eden.exe` : Visual Studio Build Tools 2026 à installer par le propriétaire (licence et droits d'administrateur).
- Aucun développement de la fonction avant la validation de la conception et le choix du service cloud.
