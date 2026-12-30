# Restriction au fork et verrou de fusion

- **Contexte** : la connexion GitHub du propriétaire couvre tous ses dépôts ; les agents n'ont le droit d'agir que sur le fork.
- **But** : bloquer toute écriture ailleurs, et toute fusion non validée.
- **Fait** :
  - `PreToolUse` analyse `gh`, `gh api`, GraphQL, `git push`, les remotes, les appels HTTP directs et les outils MCP. Une écriture sans cible certaine est refusée.
  - `gh pr merge` exige `--merge` et `--match-head-commit`, un rapport positif pour ce SHA et cette cible, le rapport publié dans la PR, une cible sans changement propre et, vers `cloud-sync-main`, un tag local de retour en arrière.
  - L'identité des agents qui modifient du code est notée ; ils ne peuvent pas rendre d'avis de relecture.
  - `GH_REPO` défini dans `.claude/settings.json`. L'installation configure les remotes et l'usage de la connexion `gh` par Git.
- **Décisions** :
  - Listes d'autorisation plutôt que d'interdiction : une commande `gh` non prévue est refusée.
  - Les autres dépôts du propriétaire ne sont pas lisibles non plus. Les dépendances lisibles viennent de `cpmfile.json`.
  - Les écritures par `gh api` sur les références et les contenus sont refusées, car elles contourneraient `pre-push`.
- **Fichiers** : `.claude/hooks/garde_github.py`, `.claude/hooks/pre_tool_use.py`, `.claude/settings.json`, `scripts/installer.py`, `tests/`.
- **Résultat** : garde-fous testés ; refus couverts : rapport absent, test en échec, relecture négative, sécurité négative, commit ajouté après validation, rapport modifié à la main, push direct vers `cloud-sync-main`, GitHub injoignable. Un cas entièrement valide passe.
- **Vérifications** : suite complète, 61 tests, 0 échec, avec un faux `gh` et sans réseau.
- **Doutes** : une fusion faite à la main dans un navigateur, ou par un script écrit pour contourner, n'est pas vue. L'auteur d'un code écrit par une commande shell sans redirection n'est pas toujours identifié.
- **Suite** : publication des branches.
