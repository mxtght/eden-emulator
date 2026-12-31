# Rétention et quota : trois relectures refusées, corrections

- **Contexte** : relectures de code, de sécurité et Qt de `917bf913eb`. Les trois ont refusé, avec des pertes de versions reproduites.
- **But** : corriger chaque cause, avec un test qui la reproduit.

## Causes et corrections

| Problème | Correction |
| --- | --- |
| Envoi de plus de 5 minutes, puis Eden relancé ou réponse perdue : la version incomplète servait de preuve à elle-même | Une version encore à envoyer par ce PC ne prouve plus que ses fichiers sont dans le cloud |
| Archive faite pour un dossier cloud envoyée dans un autre : 30 versions tombaient à 10 | Archives rangées par dossier cloud. Avant d'envoyer une archive, les versions encore proposées par le cloud en sont retirées |
| Sauvegarde actuelle, archivée dans l'ancien dossier, jamais envoyée dans le nouveau | Même correction |
| Nettoyage avec une limite périmée après une veille | Réglages relus juste avant ; archivage arrêté si le relevé a plus de 2 minutes |
| Réponse au quota ou « Appliquer » écrasant le choix d'un autre PC | Seul ce qui a été modifié est appliqué (`Merge`), y compris pour un choix fait hors ligne |
| Version choisie supprimée pendant la confirmation d'une restauration | `SyncManager::Hold` la garde jusqu'à la fin |
| Nouveau dossier cloud : limite remise à 10 | La limite précédente reste appliquée jusqu'au premier choix |
| Archive fausse nommant la version actuelle ou un conflit | Une version n'est archivée que si une autre connue la remplace. Sinon elle reste proposée et le nettoyage est suspendu. Une archive ne fait plus jamais supprimer une version du PC |
| Anciens réglages réappliqués, réglages illisibles ignorés | Jamais de retour à un numéro inférieur. Illisibles : aucune suppression, message, « Appliquer » les remplace |
| Numéro de réglages au maximum : envois bloqués | Les réglages ne bloquent plus l'envoi |
| Sauvegarde inconnue (clé perdue) : fichiers partagés supprimés | Dossiers comptés : aucune suppression s'il y en a un inconnu |
| 150 sauvegardes sur un service lent : jamais de nettoyage | `ListInside` : tout le relevé en quelques demandes avec Backblaze |
| Archive retirée entre la liste et la lecture : fausse alerte | Nouvelle lecture avant d'annoncer une corruption |
| Exemplaire récent tronqué : l'ancien supprimé | Gardé si les tailles diffèrent |
| Archivage non interruptible ; réglage qui revient en arrière à l'écran | Corrigés |
| Entrée fermait la fenêtre ; champs non remis à zéro ; état figé pendant un message ; molette ; accessibilité | Corrigés |
| « Restent disponibles dans l'historique » : faux au-delà de la limite | Textes corrigés dans les deux langues |

- **Fichiers** : `src/cloud_sync/`, `src/yuzu/cloud_sync/`, `src/tests/cloud_sync/`.
- **Vérifications** : 157 tests avec clang-cl, 160 avec le compilateur du zip, tous réussis. Vrai Backblaze réussi, avec et sans chiffrement (255 vérifications). Copies affaiblies : les nouveaux tests échouent quand les corrections du moteur sont retirées.
- **Non couvert par un test automatique** : les corrections des fenêtres. Dans la copie affaiblie, la suspension pour réglages illisibles n'était détectée que par un cas ajouté ensuite, non rejoué sur une copie affaiblie.
- **Limites acceptées** :
  - Dans un dossier non chiffré, quelqu'un qui peut écrire dans le cloud peut fabriquer de fausses versions et de faux réglages.
  - OneDrive demande toujours une liste par sauvegarde : au-delà de 2 minutes de relevé, rien n'est supprimé.
  - Une version illisible sur le PC empêche d'y libérer la place des anciennes, sans message.
  - Deux PC qui rejoignent en même temps un dossier neuf : le second applique 10 tant que personne n'a choisi.
  - Clé sans droit de suppression : nouvel essai après 6 heures au moins, ou au redémarrage.
- **Suite** : essai des fenêtres, nouvelles relectures, validation officielle, zip.
