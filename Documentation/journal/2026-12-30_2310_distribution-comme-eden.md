# Distribuer comme Eden : nom, zips, stable et nightly

- **Contexte** : pendant l'essai de l'installateur, le propriétaire a refusé le nom « Eden Cloud Sync » et toute différence avec la distribution d'Eden.
- **But** : reprendre exactement ce que fait Eden, seulement pour Windows amd64/x86_64 v3, en stable et en nightly.

## Décisions du propriétaire

- Le logiciel s'appelle « Eden ». « Cloud Sync » ne désigne que la fonction.
- Une version compilée stable et une nightly en permanence, uniquement pour Windows amd64 v3.
- Seul le code est publié sur GitHub. Les zips restent en local, dans `Artefact/`.
- Aucun installateur : un zip comme ceux d'Eden, en commençant par la nightly.

## Ce que fait Eden (dépôt d'Eden et `Eden-CI/Workflow`, lus en ligne)

| | Stable | Nightly |
| --- | --- | --- |
| Source | tag, par exemple `v0.2.1` | dernier commit de `master`, chaque jour à 18 h UTC s'il a changé |
| Archive | `Eden-Windows-v0.2.1-amd64-clang-pgo.zip` | `Eden-Windows-<commit sur 10 caractères>-amd64-clang-pgo.zip` |
| Tag de publication | `v0.2.1` | `v<heure Unix>.<commit>` |
| Particularité | fichier `GIT-RELEASE` | `NIGHTLY_BUILD=ON` |

- Contenu du zip stable : `eden.exe`, `eden-cli.exe`, `LICENSE.txt`, `LICENSES/`, `README.md`. Aucune DLL.
- Compilation v3 : MSYS2 UCRT64, `clang` et `lld`, `YUZU_STATIC_BUILD=ON`, `-march=x86-64-v3 -mtune=generic -O3`, `ENABLE_UPDATE_CHECKER=ON`, `BUILD_ID=amd64`. La variante PGO ajoute le profil `eden.profdata` publié par `Eden-CI/PGO`.
- Aucun installateur n'est publié pour Windows. `dist/installer.nsi` existe, au nom « Eden », sans être appelé par les scripts lus.

## Découvertes

- **La stable et la nightly ont un code très différent.** `v0.2.1` n'a aucun module C++, `eden-main` en a 136, et Cloud Sync en utilise quatre. Report simulé avec `git merge-tree` : conflits dans sept fichiers, sans compter les adaptations. Cloud Sync demande donc un portage propre à la stable.
- **Mises à jour intégrées** : le réglage est actif par défaut et tourné vers les serveurs d'Eden. Sans changement, une mise à jour peut installer un Eden sans Cloud Sync.
- **GitHub** : `eden-emulator/Releases` et `Eden-CI/Nightly` sont bloqués après une plainte DMCA. Eden publie sur ses propres serveurs.

## Suite

- Remplacer `scripts/installateur.nsi` et `scripts/creer_installateur.py` par la fabrication des zips.
- Installer MSYS2 dans `Artefact/outils/`, après accord du propriétaire pour le téléchargement.
- Fabriquer d'abord la nightly, puis porter Cloud Sync sur `v0.2.1`.
- Compiler avec `ENABLE_UPDATE_CHECKER=OFF`, option prévue par Eden : les zips n'étant pas publiés, une mise à jour intégrée ne pourrait qu'installer un Eden sans Cloud Sync. Seul écart avec les options d'Eden.

- **Fichiers touchés** : `CLAUDE.md` (règles), ce journal, `Documentation/avancement.md`.
- **Vérifications** : contenu du zip officiel `v0.2.1` listé sans l'exécuter ; noms de la nightly lus dans son `release.json`.
- **Doutes** : compilation MSYS2 non essayée ; ampleur du portage non mesurée ; flux de la stable non lu.
