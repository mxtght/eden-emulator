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
- Étape 5 : stockage local, chiffrement facultatif, Backblaze B2, OneDrive, raccordement à Eden et fenêtres. Essayés dans `eden.exe` avec de fausses sauvegardes et un faux Backblaze ([journal](journal/2026-12-30_0710_essai-fenetres.md)).

## En cours

- Étape 5 : validation vers `cloud-sync-test`.
- Installateur : scripts écrits (`scripts/creer_installateur.py`, `scripts/installateur.nsi`), jamais assemblés. NSIS doit être téléchargé avec l'accord du propriétaire, puis épinglé dans `scripts/outils.py`.

## À faire

- Essais réels : le propriétaire se connecte au compte OneDrive neutre et crée un compte Backblaze ; un vrai jeu sauvegarde pendant la partie ; écran de connexion Microsoft vu depuis un autre compte.
- Corriger `qt_review_lint.py --diff` sous Windows, avec un test, ou garder la commande de remplacement.
- Étape 6 : validation, fusion vers `cloud-sync-main`.

## Limites connues

- `clangd` trouve les définitions dans le code d'Eden, mais les références seulement dans le même fichier, et signale de fausses erreurs sur les modules C++ : confirmer avec une recherche de texte.
- Un seul objet manquant dans le cloud n'est pas détecté avant une restauration.
- Deux Eden ouverts sur les mêmes sauvegardes : risqué pendant une restauration.
- Un jeu lancé depuis le menu HOME émulé n'est pas comparé au cloud avant son ouverture.

## Blocages

Aucun.
