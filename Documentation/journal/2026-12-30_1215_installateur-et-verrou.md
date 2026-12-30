# Verrou de la copie, NSIS et premier installateur

- **Contexte** : le propriétaire a accepté le verrou de `Artefact/sauvegardes-eden/` et le téléchargement de NSIS.

## Verrou

- Droits de fichiers Windows : modifier, supprimer, renommer et ajouter sont interdits à tous les comptes. Commandes dans `Documentation/README.md`.
- Essayé d'abord sur un dossier factice : quatre écritures refusées, lecture possible, retrait propre.
- Sur la vraie copie : 17 fichiers, empreintes identiques avant et après, aucun élément sans verrou.
- Limites : ne protège ni d'une panne du disque, ni de quelqu'un qui retire le verrou. À refaire après un changement de poste.

## NSIS 3.13

- `nsis-3.13.zip`, 2 363 925 octets, page officielle SourceForge. Taille et empreinte MD5 identiques à celles publiées. SHA-256 figée dans `scripts/outils.py`, qui l'installe dans `Artefact/outils/nsis/`.
- Copie d'origine : `Artefact/telechargements/nsis/`, à conserver si la page disparaît.
- `scripts/outils.py` attend maintenant que l'antivirus relâche les fichiers extraits : le premier essai avait échoué pour cette raison.

## Installateur

- Fabriqué : `Eden-Cloud-Sync-0.1.0-essai1`, 27 Mo, pour essai seulement.
- Essayé dans un dossier d'essai :
  - installation : 25 fichiers, menu Démarrer et liste des programmes ;
  - lancement avec un PATH réduit à Windows : toutes les bibliothèques viennent de Windows ou du dossier installé ;
  - mise à jour : un fichier de l'utilisateur est gardé ;
  - mise à jour pendant qu'Eden tourne : refusée, programme intact ;
  - dossier déjà occupé : refusé ;
  - désinstallation : seuls les fichiers de l'utilisateur restent.
- **Erreur** : au premier essai, le chemin contenait une espace et a été ignoré. Eden Cloud Sync s'est installé à son emplacement normal, puis a été désinstallé. L'Eden officiel et ses données n'ont pas changé.
- **Défaut corrigé** : le titre affichait une ancienne révision. L'installateur refuse maintenant un programme qui n'affiche pas le commit livré, et une version finale doit venir de `cloud-sync-main`.
- **Rectification** : l'installateur tutoyait dans deux messages, alors que j'avais annoncé le contraire. Corrigé et ajouté au test des textes.

## Suivi

- **Fenêtres** : sauvegarde disparue et cloud absent. Eden prévient, propose la copie du PC, fichiers identiques. Textes vus à l'écran.
- **Fichiers** : `scripts/`, `tests/test_installateur.py`, `tests/test_textes.py`, `Documentation/`, `Artefact/README.md`.
- **Doutes** : pas essayé sur un Windows sans outil de développement ; fenêtres de l'installateur non vues, essais en mode silencieux seulement. Le registre et le menu Démarrer ont été lus depuis l'application, qui peut en montrer une copie privée.
- **Suite** : validation, relecture, version candidate.
