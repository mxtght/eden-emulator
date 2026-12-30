# Corrections après la deuxième relecture

- **Contexte** : `99fb354152` refusé. Un défaut important dans les fenêtres, un dans le hook de protection (voir l'entrée précédente), le reste mineur.
- **But** : tout corriger, sans rien reporter.
- **Fait** :
  - un jeu lancé sans la synchro est signalé tant qu'il tourne, puis sa progression est enregistrée ;
  - fermer Eden attend la fin de la relecture des sauvegardes, et prévient si elle échoue ;
  - la relecture s'arrête au lancement d'un jeu et reprend après, pour ne pas le ralentir ;
  - un conflit réglé porte toujours la bonne origine ; plus de 64 versions concurrentes peuvent être réunies ;
  - une sauvegarde liée vers un autre disque est refusée avec un message clair ;
  - un nom de fichier local qui n'est pas du texte est signalé au lieu de provoquer une exception ;
  - la touche Entrée ne répond jamais « oui » à un avertissement.
- **Fichiers** : `src/cloud_sync/`, `src/yuzu/cloud_sync/`, `src/tests/cloud_sync/sync_manager.cpp`, `Documentation/avancement.md`.
- **Vérifications** : suite rapide 81 cas réussis. Scénario du relecteur rejoué avec deux fenêtres sur le même faux PC : avertissement pendant la partie, puis trois objets envoyés à la fermeture. Lancement normal rejoué. Vraies données d'Eden inchangées.
- **Non testé** : lien vers un autre disque (un seul disque utilisable pour l'essai) ; durée de la relecture avec de très grosses sauvegardes ; fenêtres sans test automatique.
- **Suite** : validation officielle, puis troisième relecture.
