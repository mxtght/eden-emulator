# Documentation du projet

Point d'entrée du projet. Les règles de travail sont dans [`CLAUDE.md`](../CLAUDE.md), l'historique détaillé dans [`journal/`](journal/), les plans dans `plans/` (créé au premier plan).

## État actuel

L'environnement est en place : règles, hooks, tests et scripts de migration. Le projet lui-même n'est pas commencé ; son contenu reste à définir par le propriétaire.

Aucun dépôt distant n'est configuré : l'historique Git n'existe que sur ce poste.

## Architecture

- `.githooks/` : contrôles exécutés par Git à chaque commit. Fonctionnent quel que soit l'outil utilisé.
- `.claude/settings.json` et `.claude/hooks/` : réglages et contrôles des sessions de travail.
- `.claude/skills/` : skills copiés de dépôts tiers. Origine, licences et modifications : [`skills-tiers.md`](skills-tiers.md).
- `scripts/lancer-python.sh` : trouve Python 3.9+ pour tous les hooks ; bloque s'il est absent.
- `scripts/exporter.py`, `scripts/installer.py` : migration.
- `tests/` : tests automatisés, dans des dépôts jetables créés sous `Artefact/tests/` puis supprimés.

## Prérequis

| Outil | Minimum | Version utilisée | Remarque |
| --- | --- | --- | --- |
| Git | 2.30 | 2.56.1 | Windows : Git pour Windows, qui fournit aussi `sh` et GnuPG |
| Python | 3.9 | 3.12.10 | Bibliothèque standard seulement |
| GnuPG | 2.2 | 2.4.9 | macOS : `brew install gnupg` ; Linux : paquet `gnupg` |
| Claude Code | 2.1.295 | 2.1.358 | Minimum pour `onFailure` dans les hooks |

Vérifié sur Windows 11 seulement. macOS et Linux sont prévus mais non testés.

## Ce qu'un `git clone` ne récupère pas

| Élément | Comment le transporter |
| --- | --- |
| Contenu de `Secrets/` (sauf `README.md` et `.env.example`) | Archive d'export chiffrée |
| Contenu d'`Artefact/` (sauf `README.md`) | Archive d'export chiffrée, sans `Artefact/exports/` |
| Commits non poussés et autres branches locales | Les pousser, ou utiliser un bundle (ci-dessous) |
| `core.hooksPath` | Rétabli par `scripts/installer.py` |
| Identité Git | À configurer sur le nouveau poste |
| `.claude/settings.local.json`, `.claude/worktrees/` | Propres au poste, à ne pas transporter |

## Changer de poste

### Sur l'ancien poste

1. Vérifier que tout est commité, y compris dans les worktrees.
2. Dans un terminal, lancer l'export et choisir un mot de passe d'au moins 12 caractères :

   ```
   python scripts/exporter.py
   ```

3. Récupérer l'archive `Artefact/exports/export_....tar.gz.gpg`. Transmettre le mot de passe par un autre canal : sans lui, l'archive est irrécupérable.
4. Pousser les branches vers le dépôt distant. Sans dépôt distant, créer un bundle, qui se clone comme un dépôt :

   ```
   git bundle create Artefact/exports/depot.bundle --all
   ```

### Sur le nouveau poste

1. Installer les prérequis.
2. Cloner le dépôt distant, ou le bundle :

   ```
   git clone <adresse-ou-depot.bundle> <dossier>
   ```

3. Configurer l'identité Git (`user.name` et `user.email`).
4. Depuis le dossier cloné, restaurer l'archive :

   ```
   python scripts/installer.py --archive <chemin-de-l-archive>
   ```

5. Traiter les lignes `[À FAIRE]`, puis relancer. Le script n'écrase jamais un fichier existant sans confirmation.
6. Ouvrir une nouvelle session et accepter la confiance du dossier, sinon les hooks de session peuvent ne pas s'exécuter.

### Projet copié ou déplacé en entier

Lancer `python scripts/installer.py` depuis le dossier principal, pas depuis un worktree : les liens des worktrees sont réparés.

## Hooks : points à connaître

- Dans l'application de bureau, une session en worktree charge les hooks de session **du dossier principal**. Une modification de `.claude/` n'y prend effet qu'après fusion. En ligne de commande avec `--worktree`, ce sont ceux du worktree.
- Les hooks Git sont ceux de la branche extraite dans chaque worktree. Une branche antérieure à leur création n'est pas contrôlée.
- `git cherry-pick` et `git rebase` laissent passer un commit non conforme (constaté lors des tests) : relire leur résultat.
- Après une modification d'un hook, lancer `python tests/lancer.py`.

### Ce qu'aucun hook ne garantit

- La qualité et la sincérité du journal, le découpage des commits, le français des messages.
- L'absence de mention interdite dans le code, la documentation et les PR : seuls les messages de commit et l'identité sont contrôlés.
- Un secret sans forme reconnaissable, ou affiché dans une réponse ou un log.
- Un contournement indirect : commande cachée dans un script ou une variable, modification d'un hook par édition de fichier.
- La mise à jour de `CLAUDE.md` après une instruction durable : elle est rappelée, pas vérifiée.
- L'écriture des artefacts et des secrets dans le dossier principal plutôt que dans un worktree.
- Un second arrêt avec des modifications non commitées : `Stop` ne refuse qu'une fois par tour, pour éviter une boucle.
