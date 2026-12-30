# Réorganisation des branches et retrait des réglages internes

- **Contexte** : demande du propriétaire. Le dossier `.claude` était visible sur GitHub, et la branche par défaut était la copie d'Eden : les commits du propriétaire n'y comptaient pas.
- **But** : une branche `main` à lui, qu'une mise à jour d'Eden ne peut pas casser, et un dépôt sans fichiers internes.

## Décisions

- `master` devient `eden-main`, copie exacte d'Eden. `main` remplace `cloud-sync-main` : version fiable, releases, branche par défaut. `cloud-sync-dev` et `cloud-sync-test` partent de `main`.
- Une mise à jour d'Eden passe par `cloud-sync-dev` et `cloud-sync-test` avant `main`, qui ne reçoit que du contenu validé.
- `.claude/` et `CLAUDE.md` sont retirés de tous nos commits, avec l'accord du propriétaire, et ignorés par Git. Aucun fork ni PR n'existait. Les anciens commits peuvent rester accessibles un moment sur GitHub par leur identifiant.

## Ce qui a été fait

- Sauvegarde complète de l'historique avant réécriture, vérifiée : `Artefact/archives/2026-12-30_avant-reorganisation.bundle`, à conserver.
- Hooks Git : nouveaux noms de branches ; `.claude/` et `CLAUDE.md` refusés au commit et à la publication.
- Export et installation : les réglages internes voyagent dans l'archive chiffrée. Leur absence est signalée, ainsi qu'une version de worktree non recopiée dans le dossier principal.
- `.worktreeinclude` les copie dans les nouveaux worktrees. Le contrôle des commandes refuse leur suppression.

## Fichiers

`.githooks/`, `scripts/{validation,commun,exporter,installer,compiler,creer_installateur}.py`, `tests/`, `.gitignore`, `.worktreeinclude`, documentation.

- **Vérifications** : tests des outils adaptés et relancés.
- **Doutes** : les identifiants de commits cités dans les entrées précédentes du journal sont ceux d'avant la réécriture. La correspondance est dans `Artefact/archives/2026-12-30_correspondance-commits.txt`, à conserver. La copie par `.worktreeinclude` n'a pas été essayée avec un vrai nouveau worktree.
- **Suite** : réécriture, contrôle, publication, validation complète.
