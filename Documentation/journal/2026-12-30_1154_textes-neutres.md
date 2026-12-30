# Textes de l'interface : neutres, à l'infinitif

- **Contexte** : le propriétaire a vu une fenêtre pendant un essai. Les textes le tutoyaient, ce qui ne convient pas à un logiciel.
- **But** : des textes impersonnels, avec les consignes à l'infinitif.
- **Fait** :
  - environ 55 textes français réécrits ;
  - règle ajoutée à `CLAUDE.md` (règle 9) ;
  - test automatique `tests/test_textes.py` : refuse « tu », « vous », leurs possessifs et les consignes à l'impératif les plus courantes. Il a trouvé un oubli dès son premier lancement.
- **Anglais** : inchangé. « You » et « your » y sont l'usage des logiciels, Eden compris.
- **Fichiers** : `src/yuzu/cloud_sync/translations/cloud_sync_fr.ts`, `CLAUDE.md`, `tests/test_textes.py`.

## Essai des fenêtres de la version par dossier

Faux cloud, fausses sauvegardes, petit jeu d'essai, sur `69991df118` (175 tests d'Eden et 74 tests d'outils réussis) :

- passage à la nouvelle version : aucune question, le dossier est retenu ;
- sauvegardes copiées sur un autre dossier, sans changement : aucune question ;
- partie avancée sur ce dossier, dossier perdu, retour à l'ancien : Eden propose la plus récente, ses fichiers sont remis en place ;
- partie modifiée avant qu'Eden ait vu le nouveau dossier : les deux sauvegardes sont proposées ;
- vraies données d'Eden : aucun fichier modifié.

Un Eden d'essai a dû être arrêté de force : deux copies avaient été lancées ensemble par erreur, l'autre attendait une réponse. Ce n'était pas un défaut.

- **Doutes** : le cas sans Internet est couvert par les tests du moteur, pas encore vu à l'écran. Le test des textes ne connaît pas tous les verbes.
- **Suite** : recompilation, vérification des textes à l'écran, validation, relecture.
