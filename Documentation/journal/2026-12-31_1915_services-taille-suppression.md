# Services cloud : tailles, place totale et suppression d'un exemplaire

- **Contexte** : deuxième bloc de la rétention.
- **But** : mesurer la place prise et pouvoir retirer un fichier sans risque pour les autres PC.
- **Fait**
  - Interface des services : `ListObjects` (taille et exemplaire), `Remove`, `Renew` (renvoi qui crée toujours un nouvel exemplaire), `MeasureUsage`.
  - Backblaze : `b2_list_file_versions` et `b2_delete_file_version`, donc tous les exemplaires comptent dans la place.
  - OneDrive : suppression conditionnée à l'étiquette de version (`If-Match`), taille du dossier donnée par le service.
- **Trou trouvé dans la conception** : sur OneDrive, renvoyer un fichier déjà présent ne créait pas de nouvel exemplaire. Une suppression décidée avant le renvoi l'aurait effacé. D'où `Renew`, qui remplace le fichier et change son étiquette.
- **Fichiers touchés** : `src/cloud_sync/` (services, chiffrement, interface), faux services et tests.
- **Vérifications** : 128 tests du moteur réussis avec clang-cl, avec et sans chiffrement, listes sur plusieurs pages, suppression refusée faute de droit.
- **Doutes** : comportement réel d'`If-Match` à la suppression sur OneDrive personnel, et de la taille du dossier juste après un envoi. À essayer.
- **Suite** : essai sur le vrai Backblaze, puis nettoyage en deux relevés.
