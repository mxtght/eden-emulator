# Rétention et quota : quatrièmes relectures, règle élargie et réglages notés avant l'envoi

- **Contexte** : relectures de `a13386f071` et `6bd194a03c`. Fenêtres validées, avec une réserve. Sécurité et code refusés, un défaut bloquant chacun.

| Problème | Correction |
| --- | --- |
| Version vue dans le cloud puis masquée, dont le PC n'a que la description : fichier partagé supprimé | La règle couvre toutes les versions connues et non archivées (`VersionStore::ListKnown`), avec ou sans leurs fichiers |
| Réglage envoyé sans trace sur le disque : après une relance, il annulait le choix plus récent d'un autre PC et 30 versions tombaient à 10 | Pas d'envoi sans trace. Résultat réécrit tant que le fichier est en retard |
| Choix en attente et nettoyage avec l'ancienne limite | Aucun nettoyage du cloud tant qu'un choix n'est pas envoyé ; nouvel essai automatique |
| « Hors ligne » et envois en attente cachés par un problème de stockage | Ils passent d'abord ; la fenêtre affiche les deux |
| Message parlant du cloud alors que le PC peut être en cause | « Certaines données de sauvegarde sont corrompues ou manquantes » |

- **Correction d'une erreur** : la limite « un PC qui n'a jamais eu ce jeu ne peut pas le savoir » était fausse, il en gardait la description. Réécrite.
- **Test remplacé** : « shared limits apply even when they cannot be saved » exigeait d'envoyer sans trace, ce qui causait la perte. Son scénario est repris dans « limits are only sent once they are written down » et « nothing is cleaned while a choice cannot be sent », qui exigent en plus la relance et l'absence de nettoyage.
- **Fichiers** : `version_store`, `cloud_cleaner`, `shared_limits`, `sync_manager`, `controller`, traduction, tests, minimum de tests (208 à 250).
- **Vérifications** : 164 tests du moteur avec clang-cl et tous ceux du compilateur du zip réussis. Vrai Backblaze réussi (263 vérifications). Les nouveaux tests échouent sur l'ancien code, sauf « nothing is cleaned while a choice cannot be sent », qui couvre le nouveau comportement.
- **Doutes** : disque réellement plein et OneDrive réel non essayés.
- **Suite** : cinquième relecture du moteur, validation officielle, zip.
