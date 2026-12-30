# Installateur essayé sur un Windows neuf

- **Contexte** : version candidate dans `cloud-sync-test`. Il restait à essayer l'installateur sur un Windows sans outil de développement.
- **But** : vérifier qu'Eden s'installe et démarre sans rien d'autre.

## Ce qui a été fait

- Installateur `Eden-Cloud-Sync-0.1.0-essai4`, fabriqué depuis `f11f22349a` (même code que la version candidate). SHA-256 : `4069a736e643716e53e3474dd3b3869be4feb02642a6d59a57244517f28d42a1`.
- Sur le poste, dans un dossier d'essai : installation, refus d'un second dossier, mise à jour et désinstallation réussis.
- Dans Windows Sandbox (Windows 11 Entreprise 10.0.26100), sans Visual Studio ni bibliothèque `msvcp140` ou `vcruntime140` :
  - installation silencieuse : code 0, 25 fichiers ;
  - `eden.exe` toujours en marche après 15 s, 87 bibliothèques chargées, toutes venant de Windows ou du dossier installé ;
  - désinstallation : `eden.exe` retiré.

## Échec et contournement

L'affichage du bac à sable se coupe à chaque ouverture, avec ou sans carte graphique partagée, avec ou sans réseau. Son journal montre `dwm.exe`, un composant de Windows, qui plante en boucle avant l'installation d'Eden. L'essai a donc été lancé sans session d'utilisateur, avec le compte système.

## Copie avant l'essai réel

Avec l'accord du propriétaire, Eden fermé : 15 fichiers (sauvegardes, profils, réglages, temps de jeu) copiés dans `Artefact/copies-avant-essai/2026-12-30_2245/`, identiques aux originaux et à la première copie par empreinte SHA-256. Copie verrouillée, écriture refusée vérifiée. Les originaux ont seulement été lus.

## Fichiers

Scripts, configurations et résultats : `Artefact/tests/bac_a_sable/`, à garder pour refaire l'essai.

- **Vérifications** : résultats lus dans `sortie/sans_fenetre.txt`.
- **Doutes** : fenêtres d'Eden et de l'installateur non vues sur un Windows neuf ; installation faite par le compte système, pas par un compte ordinaire ; code de retour d'`eden-cli.exe` non relevé.
- **Suite** : essai réel avec le propriétaire. Refaire l'essai avec fenêtres quand le bac à sable s'affichera.
