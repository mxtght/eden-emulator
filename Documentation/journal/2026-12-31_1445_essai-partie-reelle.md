# Essai réel : longue partie avec la synchronisation

- **Contexte** : zip `8920a37afc`, Backblaze B2, cache graphique de l'ancien Eden mis de côté. Le propriétaire confirme que le jeu se lance.
- **But** : contrôler la synchronisation pendant une vraie partie (étape 3 des essais).
- **Fait** : lecture seule du journal d'Eden, du dossier `cloud_sync` et des rapports de plantage de Windows.
- **Résultat, plantage au lancement** : cause confirmée, le jeu démarre avec un cache neuf.
- **Résultat, synchronisation** : 24 versions créées et envoyées pendant la partie, aucune en attente. Avec la version initiale, 25 versions. Délai entre l'enregistrement de la version et la confirmation d'envoi : 1,8 à 4,0 s pendant la partie. Les fichiers actuels de la sauvegarde sont identiques à ceux conservés dans les versions.
- **Découverte, arrêt brutal** : Windows signale un arrêt d'Eden à 7 h 38, après plus de 5 h 30 d'ouverture : `ucrtbase.dll`, `0xc0000409`, paramètre 7, soit un appel à `abort()`. Dernière sauvegarde du jeu à 3 h 23, déjà envoyée : aucune version perdue.
- **Cause de cet arrêt : inconnue.** Éléments relevés :
  - la même signature existe dans un rapport du 26 décembre, avec l'ancien Eden du propriétaire, sans Cloud Sync. Elle est commune à tout `abort()` : c'est un indice, pas une preuve ;
  - la partie précédente, avec Cloud Sync, s'est fermée normalement ;
  - pas de vidage mémoire conservé, et la fin du journal d'Eden n'a pas été écrite ;
  - le PC est passé en veille 23 s après, à la demande d'un programme : l'arrêt a pu avoir lieu à la fermeture du jeu.
- **Fichiers touchés** : documentation seulement.
- **Doutes** : la confirmation d'envoi est celle enregistrée par Eden ; le contenu du bucket n'a pas été relu. Fluidité à confirmer par le propriétaire. Les fils de `SyncManager` n'interceptent pas les exceptions : une exception imprévue y provoquerait aussi un `abort()`. Rien n'indique que ce soit le cas ici.
- **Suite** : demander au propriétaire ce qui s'est passé à 7 h 38 ; si l'arrêt se reproduit, obtenir un vidage mémoire. Étudier l'interception des exceptions dans ces fils au prochain lot. Reprendre les essais à l'étape 4.
