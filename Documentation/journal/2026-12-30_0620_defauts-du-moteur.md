# Défauts du moteur trouvés par une relecture indépendante

- **Contexte** : relecture du raccordement et de l'interface par un relecteur qui n'a pas écrit le code.
- **Fait** :
  - versions illisibles dans le cloud : signalées au lieu d'être ignorées ;
  - fichiers disparus du cloud : détectés au lancement et dans l'historique, puis renvoyés ;
  - avant tout envoi, et en cas d'anomalie, vérification que le dossier cloud est bien celui de la connexion. Une mauvaise clé ou un dossier vidé passait pour un succès ;
  - remplacement d'une sauvegarde : nouvelle vérification juste avant l'échange, un jeu pouvant démarrer pendant le téléchargement ;
  - historique et copie : ne bloquent plus l'enregistrement d'un jeu en cours pendant les échanges réseau ;
  - conflit : la sauvegarde locale est toujours indiquée, même si les autres en descendent ;
  - une erreur n'est plus effacée par le succès d'une autre sauvegarde ;
  - `RecordSave` et `ListSavesToSync` : toutes les sauvegardes du PC sont envoyées à la connexion ;
  - `NOMINMAX` et imports de modules manquants, vus à la compilation complète.
- **Fichiers** : `src/cloud_sync/`, `src/core/hle/service/filesystem/save_sync.{h,cpp}`, tests associés.
- **Vérifications** : un test par défaut. Suite rapide du moteur : 68 tests, 3823 assertions, tous réussis.
- **Doutes** : la disparition d'un seul bloc dans le cloud, alors que sa version y est encore, n'est pas détectée. Deux Eden ouverts sur les mêmes données : celui qui n'a pas la synchronisation peut jouer pendant une restauration faite dans l'autre.
- **Suite** : compilation complète.
