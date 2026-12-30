# Garde-fous de publication et verrou de validation

- **Contexte** : le fork est public, une publication est définitive, et les agents publient et fusionnent seuls.
- **But** : que rien de personnel, de secret ou de non validé ne puisse partir, sans dépendre de la bonne volonté des agents.
- **Fait** :
  - `commit-msg` et `pre-commit` refusent les adresses e-mail, chemins et noms propres au poste, et exigent l'adresse `noreply`. `pre-commit` appelle aussi `hooks/pre-commit` d'Eden. Les commits venant d'Eden sont exemptés, et les lignes déjà publiques d'Eden ignorées.
  - `pre-push` limite la destination au fork et aux quatre branches, refuse suppression, push forcé et tag, vérifie `master` auprès du vrai dépôt d'Eden, et relit chaque commit publié. Il rattrape ainsi ce que `cherry-pick` et `rebase` laissent passer.
  - `scripts/valider.py` compile, teste et écrit un rapport lié au SHA et à la branche cible, dans `Artefact/validations/` du dossier principal.
- **Décisions** :
  - Le rapport est scellé par une empreinte à clé (`Secrets/validation.key`, créée automatiquement). Une modification à la main est détectée.
  - Pour `cloud-sync-dev`, le contenu est comparé, pas seulement le SHA : un commit de fusion au contenu identique à la branche testée n'impose pas de recompiler.
  - Les noms de session, de poste et d'e-mail sont lus à l'exécution, jamais écrits dans le dépôt.
  - Le lanceur ne démarre plus Python qu'une fois par hook, au lieu de deux.
- **Fichiers** : `.githooks/`, `scripts/validation.py`, `scripts/valider.py`, `scripts/lancer-python.sh`, `tests/`, `Secrets/README.md`, `Artefact/README.md`.
- **Résultat** : garde-fous écrits et testés.
- **Vérifications** : suite complète, 61 tests, 0 échec (92 s ; une première exécution avait 2 échecs, venant de tests à adapter).
- **Doutes** : la clé de scellement est lisible par un programme lancé sur ce poste. Le sceau arrête une modification à la main, pas un contournement délibéré par un script écrit pour cela.
- **Suite** : restriction au fork, puis publication.
