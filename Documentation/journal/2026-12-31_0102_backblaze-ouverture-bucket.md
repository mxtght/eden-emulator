# Backblaze B2 : ouverture du bucket refusée

- **Contexte** : premier essai du propriétaire avec le zip `e27c4bb38c`. Après la connexion, « La demande a été refusée par le service cloud » dès l'ouverture du bucket : impossible de créer un dossier Eden.
- **But** : pouvoir parcourir un bucket depuis sa racine.
- **Cause** : à la racine, Eden envoyait `prefix=` sans valeur à `b2_list_file_names`. Backblaze répond `400 bad_request`, « bad query string ». Reproduit avec la clé de test ; sans ce paramètre, la même demande répond 200. La clé du propriétaire n'est pas en cause.
- **Pourquoi non vu** : le faux Backblaze acceptait la valeur vide, et l'essai réel créait son dossier sans ouvrir le bucket.
- **Fait** : paramètre omis quand il est vide. Le faux service refuse les valeurs vides, ce qui faisait échouer le test « choosing a directory » avant la correction. L'essai réel ouvre maintenant le bucket.
- **Fichiers touchés** : `src/cloud_sync/backblaze.cpp`, `src/tests/cloud_sync/fake_services.h`, `src/tests/cloud_sync/real_service.cpp`.
- **Vérifications** : essai sur le vrai Backblaze réussi, avec et sans chiffrement ; 125 tests de Cloud Sync avec le compilateur d'Eden, 121 tests du moteur avec clang-cl, 0 échec.
- **Doutes** : la fenêtre elle-même n'a pas été revue à l'écran. Le message d'erreur parlait d'accès expiré ou d'espace plein, ce qui n'aidait pas ; Eden n'écrit pas non plus le code de réponse dans son journal.
- **Suite** : nouveau zip, validation, relecture, reprise des essais. Le zip `e27c4bb38c` ne permet pas d'utiliser Backblaze.
