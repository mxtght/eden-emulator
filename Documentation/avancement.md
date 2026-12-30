# Avancement

À lire avec [`CLAUDE.md`](../CLAUDE.md) pour reprendre le projet.

## Fait

- Environnement : règles, hooks, scripts de migration.
- Dépôt raccordé au fork : historique d'initialisation sauvegardé (`Artefact/archives/`, branche locale `archive/init`), commits reportés sur `cloud-sync-dev` avec l'adresse `noreply`.

## En cours

- Étape 1 : garde-fous (pre-push, restriction au fork, verrou de validation), puis publication des trois branches.

## À faire

- Étape 1 : plugin `clangd-lsp` et skills copiés.
- Étape 2 : compilation de référence, tests existants, skill `eden-build`.
- Étape 3 : étude du chemin d'une sauvegarde, conception, skill `eden-save-sync`.
- Étape 4 : point d'arrêt, choix du service cloud par le propriétaire.
- Étapes 5 et 6 : développement par lots, validation, fusion vers `cloud-sync-main`.

## Blocages

- Aucun.
