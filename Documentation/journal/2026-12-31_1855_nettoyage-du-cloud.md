# Nettoyage du cloud à plusieurs PC et réglages communs

- **Contexte** : rétention de 10 versions par jeu, validée par le propriétaire. Le stockage local et les services savaient déjà retirer une version ou un exemplaire.
- **But** : supprimer les anciennes versions du cloud sans jamais retirer un fichier dont un autre PC a besoin.
- **Fait** :
  - `CloudCleaner` : archivage, puis suppression au moins 10 minutes plus tard, après un nouveau relevé.
  - `CloudTransfer` : lit et envoie les archives, réutilise un fichier du cloud seulement d'après une liste de moins d'une minute, contrôle les envois de plus de 5 minutes avant de les confirmer.
  - `SafetyClock` : chronomètre qui compte aussi la mise en veille, indépendant de la date du PC.
  - `SharedLimits` : réglages communs, gardés en local pour fonctionner hors ligne.
- **Fichiers** : `src/cloud_sync/` (`cloud_cleaner`, `safety_clock`, `shared_limits`, `cloud_transfer`, `version_store`, `retention`), `src/tests/cloud_sync/cloud_cleaner.cpp`, conception.
- **Tests adaptés** : l'essai d'envoi interrompu autorise un appel réseau de plus par reprise, car l'envoi consulte maintenant le cloud avant de réutiliser un fichier ; ses contrôles sont inchangés. Le faux service lent retarde aussi `ListObjects`, qui remplace `List`.
- **Vérifications** :
  - Suite rapide (clang-cl) : 138 tests réussis avant le durcissement du test aléatoire, relancée en entier après, avec le même résultat.
  - Contrôle des tests eux-mêmes, sur des copies affaiblies : sans l'attente de 10 minutes, deux tests échouent ; sans le contrôle des envois lents, le test dédié échoue. Le premier test aléatoire ne voyait aucune des deux erreurs : il a été durci et détecte la première.
  - Vrai Backblaze, bucket d'essai, avec et sans chiffrement : retrait d'un exemplaire, retrait répété, nouvel exemplaire conservé, taille exacte (149 assertions).
- **Doutes** : le test aléatoire durci (42 tirages réussis sur le vrai code) ne détecte pas l'absence du contrôle des envois lents, même sur 30 tirages : seul le test dédié la couvre. le nettoyage complet n'a pas encore tourné sur un vrai service. OneDrive réel non essayé.
- **Suite** : raccorder à `SyncManager`, puis quota, blocage et interface.
