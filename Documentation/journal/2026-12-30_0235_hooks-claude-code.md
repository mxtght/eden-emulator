# Réglages et hooks Claude Code

- **Contexte** : les hooks Git peuvent être contournés par une option de commande ; un tour peut se terminer avec du travail non commité.
- **But** : bloquer les contournements évidents et garder l'état du projet dans le dépôt.
- **Fait** : `.claude/settings.json` (attribution vide, mémoire automatique désactivée, plans dans `Documentation/plans/`, worktrees créés depuis `HEAD`) et hooks `SessionStart`, `UserPromptSubmit`, `PreToolUse`, `Stop`, `SubagentStop`.
- **Décisions** :
  - `PreToolUse` découpe réellement la ligne de commande. Une simple recherche de texte aurait refusé un message de commit qui cite `--no-verify`.
  - Une commande illisible n'est bloquée que si elle évoque Git ou les hooks : les autres échouent d'elles-mêmes. Une entrée JSON illisible est toujours bloquée.
  - `|| exit 2` dans les commandes : un script ou un Python introuvable bloque aussi. `onFailure: block` couvre le dépassement de délai de `PreToolUse`.
  - `Stop` ne refuse qu'une fois par tour (`stop_hook_active`).
- **Découverte** : d'après la doc officielle, une session en worktree ouverte dans l'application de bureau charge les réglages et les hooks du dossier principal. En ligne de commande avec `--worktree`, ce sont ceux du worktree.
- **Fichiers** : `.claude/settings.json`, `.claude/hooks/`, `tests/test_hooks_claude.py`.
- **Résultat** : hooks écrits et testés.
- **Vérifications** : 11 tests réussis, avec la commande exacte de `settings.json`, depuis le dossier principal et un worktree. Une relecture a révélé un faux positif (suppression sous `.claude/worktrees/` refusée), corrigé et couvert par un test.
- **Doutes** : une commande construite dans une variable, un script intermédiaire ou un autre langage échappe à l'analyse.
- **Suite** : essai dans une session réelle, puis `CLAUDE.md`.
