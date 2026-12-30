# Vérification finale de l'environnement

- **Contexte** : tous les éléments de l'environnement sont en place.
- **But** : vérifier l'ensemble en conditions réelles, puis nettoyer.
- **Fait** : suite complète, sessions réelles en ligne de commande, procédure par bundle.
- **Fichiers** : `Documentation/README.md` (précision sur `cherry-pick` et `rebase`).
- **Résultat et vérifications** :

| Élément | Cas accepté | Cas refusé | Worktree | Session réelle |
| --- | --- | --- | --- | --- |
| `commit-msg`, `pre-commit` | oui | oui | oui | commits de cette mise en place |
| `pre-merge-commit` | oui | oui | fusion d'une branche de worktree | non |
| `SessionStart` | oui | valeur incorrecte rétablie | oui | oui |
| `UserPromptSubmit` | oui | sans objet | non | oui |
| `PreToolUse` | oui | oui | oui | refus de `git commit -n` |
| `Stop` | oui | oui | oui | refus, puis fin au second arrêt |
| `SubagentStop` | oui | oui | oui | refus, puis fin au second arrêt |
| Export et installation | oui | oui | export depuis un worktree | sans objet |

  Suite complète : 29 tests, 0 échec, 45 s. Clone depuis un bundle puis installation : code 0, aucun point à traiter.
- **Découverte** : `git cherry-pick` et `git rebase` n'ont pas refusé un commit non conforme.
- **Nettoyage** : dépôts jetables, faux secrets, faux artefacts, archives et fichiers témoins supprimés. Aucun artefact conservé.
- **Doutes** : non testés : macOS, Linux, saisie masquée du mot de passe, confirmation d'écrasement, copie par `.worktreeinclude`, chargement des hooks dans l'application de bureau (possible seulement après fusion).
- **Suite** : fusionner dans la branche principale, ouvrir une nouvelle session, configurer un dépôt distant, puis définir le projet.
