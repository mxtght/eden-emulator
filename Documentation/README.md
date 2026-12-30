# Documentation du projet

Point d'entrée du projet. Les règles de travail sont dans `CLAUDE.md` (sur le poste seulement), l'historique détaillé dans [`journal/`](journal/), les plans dans `plans/` (créé au premier plan).

## État actuel

Le projet ajoute à Eden une synchronisation des sauvegardes dans le cloud. L'avancement est dans [`avancement.md`](avancement.md), la conception dans [`conception-cloud-sync.md`](conception-cloud-sync.md).

Dépôt distant : [`mxtght/eden-emulator`](https://github.com/mxtght/eden-emulator), public. Les branches de travail et `archive/init` restent locales.

| Branche publiée | Rôle |
| --- | --- |
| `eden-main` | Copie exacte d'Eden |
| `main` | Version fiable et releases, branche par défaut, basée sur `eden-main` |
| `cloud-sync-dev`, `cloud-sync-test` | Intégration, puis version candidate, parties de `main` |

Une mise à jour d'Eden passe par `eden-main`, `cloud-sync-dev`, `cloud-sync-test`, puis `main`.

## Architecture

- `.githooks/` : contrôles exécutés par Git à chaque commit. Fonctionnent quel que soit l'outil utilisé.
- `.claude/settings.json` et `.claude/hooks/` : réglages et contrôles des sessions de travail. Comme `CLAUDE.md`, présents sur le poste seulement.
- `.claude/skills/` : skills copiés de dépôts tiers. Origine, licences et modifications : [`skills-tiers.md`](skills-tiers.md).
- `scripts/lancer-python.sh` : trouve Python 3.9+ pour tous les hooks ; bloque s'il est absent.
- `scripts/exporter.py`, `scripts/installer.py` : migration.
- `scripts/outils.py`, `scripts/compiler.py` : outils de compilation, compilation et tests d'Eden.
- `scripts/creer_zip.py` : zip Windows amd64 v3, comme ceux d'Eden, gardé en local dans `Artefact/versions/`.
- `scripts/vie_privee.py` : contrôle des données personnelles, commun aux hooks et à la compilation.
- `scripts/valider.py`, `scripts/validation.py` : verrou de validation.
- `src/cloud_sync/`, `src/tests/cloud_sync/` : la fonction et ses tests. Le reste vient d'Eden.
- `tests/` : tests automatisés, dans des dépôts jetables créés sous `Artefact/tests/` puis supprimés.

## Prérequis

| Outil | Minimum | Version utilisée | Remarque |
| --- | --- | --- | --- |
| Git | 2.30 | 2.56.1 | Windows : Git pour Windows, qui fournit aussi `sh` et GnuPG |
| Python | 3.9 | 3.12.10 | Bibliothèque standard seulement |
| GnuPG | 2.2 | 2.4.9 | macOS : `brew install gnupg` ; Linux : paquet `gnupg` |
| GitHub CLI (`gh`) | non établi | 2.108.0 | Connexion à refaire sur chaque poste : `gh auth login` |
| Visual Studio Build Tools | 2026 | 2026 (MSVC 14.52) | Charge « Desktop development with C++ ». La version 2022 (MSVC 14.44) compile tout sauf `eden.exe` |
| LLVM | 23 | 23.1.7 | `clang-cl` et `clangd`, dans `C:\Program Files\LLVM` ou le PATH |
| CMake, Ninja, glslang | — | figées dans `scripts/outils.py` | Installés dans `Artefact/outils/` par ce script |
| MSYS2 UCRT64 et profil PGO d'Eden | — | 20261216 et `v112126` | Pour le zip seulement, dans `Artefact/outils/` : [installation](journal/2026-12-30_2305_zip-nightly.md) |
| Claude Code | 2.1.295 | 2.1.358 | Minimum pour `onFailure` dans les hooks |

Vérifié sur Windows 11 seulement. macOS et Linux sont prévus mais non testés.

## Ce qu'un `git clone` ne récupère pas

| Élément | Comment le transporter |
| --- | --- |
| Contenu de `Secrets/` (sauf `README.md` et `.env.example`) | Archive d'export chiffrée |
| Contenu d'`Artefact/` (sauf `README.md`) | Archive d'export chiffrée, sans `Artefact/exports/` |
| `CLAUDE.md`, `.claude/settings.json`, `.claude/hooks/`, `.claude/skills/` | Archive d'export chiffrée. Sans eux, les contrôles de session ne tournent pas |
| Commits non poussés et autres branches locales | Les pousser, ou utiliser un bundle (ci-dessous) |
| `core.hooksPath` | Rétabli par `scripts/installer.py` |
| Identité Git | À configurer sur le nouveau poste, avec l'adresse `noreply` de GitHub |
| Connexion GitHub | Reste dans le trousseau de l'OS : relancer `gh auth login` |
| `build/`, `.cache/cpm/`, `Artefact/outils/` | Recréés par `scripts/outils.py` et `scripts/compiler.py` |
| Verrou de `Artefact/sauvegardes-eden/` | Droits de fichiers propres au poste : à remettre (ci-dessous) |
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
   git clone --branch cloud-sync-dev <adresse-ou-depot.bundle> <dossier>
   ```

   `cloud-sync-dev` contient les scripts les plus récents. Ceux de `main` peuvent refuser une archive créée par une version plus récente.

3. Configurer l'identité Git (`user.name` et `user.email`).
4. Depuis le dossier cloné, restaurer l'archive :

   ```
   python scripts/installer.py --archive <chemin-de-l-archive>
   ```

5. Traiter les lignes `[À FAIRE]`, puis relancer. Le script n'écrase jamais un fichier existant sans confirmation.
6. Ouvrir une nouvelle session et accepter la confiance du dossier, sinon les hooks de session peuvent ne pas s'exécuter.

### Projet copié ou déplacé en entier

Lancer `python scripts/installer.py` depuis le dossier principal, pas depuis un worktree : les liens des worktrees sont réparés.

## Verrou de la copie des vraies sauvegardes

Les droits de fichiers de Windows interdisent à tous les comptes de modifier, supprimer, renommer ou ajouter un fichier dans `Artefact/sauvegardes-eden/`. Lire et copier ailleurs restent possibles. Ce verrou ne dépend pas des commandes, contrairement aux hooks. Il ne protège ni d'une panne du disque, ni de quelqu'un qui le retire.

Poser le verrou, depuis le dossier principal (à refaire après un changement de poste) :

```powershell
icacls "Artefact\sauvegardes-eden" /deny "*S-1-1-0:(OI)(CI)(DE,DC,WD,AD,WEA,WA)"
```

Le retirer, par exemple pour ajouter une nouvelle copie. Seul le propriétaire le décide :

```powershell
icacls "Artefact\sauvegardes-eden" /remove:d "*S-1-1-0"
```

## Hooks : points à connaître

- Dans l'application de bureau, une session en worktree charge les hooks de session **du dossier principal**. Une modification de `.claude/` n'y prend effet qu'une fois recopiée dans le dossier principal. En ligne de commande avec `--worktree`, ce sont ceux du worktree.
- Les hooks Git sont ceux de la branche extraite dans chaque worktree. Une branche antérieure à leur création n'est pas contrôlée.
- `git cherry-pick` et `git rebase` laissent passer un commit non conforme (constaté lors des tests). `pre-push` le refuse ensuite avant publication.
- `.claude/` et `CLAUDE.md` ne sont plus suivis par Git. Extraire un ancien commit qui les contient (`archive/init`) les remplacerait, puis les supprimerait au retour : consulter ces commits avec `git show`.
- Après une modification d'un hook, lancer `python tests/lancer.py`.

### Ce qu'aucun hook ne garantit

- La qualité et la sincérité du journal, le découpage des commits, le français des messages.
- L'absence de mention interdite dans le code, la documentation et les PR : seuls les messages de commit et l'identité sont contrôlés.
- Une donnée personnelle absente de `Secrets/donnees-personnelles.txt` et sans forme reconnaissable, ou visible dans une image.
- Un secret sans forme reconnaissable, ou affiché dans une réponse ou un log.
- Un contournement indirect : commande cachée dans un script ou une variable, modification d'un hook par édition de fichier.
- La mise à jour de `CLAUDE.md` après une instruction durable : elle est rappelée, pas vérifiée.
- L'écriture des artefacts et des secrets dans le dossier principal plutôt que dans un worktree.
- Un second arrêt avec des modifications non commitées : `Stop` ne refuse qu'une fois par tour, pour éviter une boucle.
