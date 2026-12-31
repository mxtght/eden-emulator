# Rétention et quota : troisièmes relectures refusées, nettoyage plus prudent

- **Contexte** : relectures de `ba5a2fbc8a` et `d17d99c023`. Les constats précédents sont corrigés ; un défaut bloquant par relecteur.

| Problème | Correction |
| --- | --- |
| Version masquée par le service, puis envoi impossible (quota, copie locale abîmée) : fichier partagé supprimé au relevé suivant | Les fichiers des versions de ce PC sont toujours gardés |
| Fichier de réglages impossible à écrire : l'ancienne limite s'appliquait, 30 versions tombaient à 10 | Le réglage du cloud s'applique quand même, jusqu'à la fermeture |
| Première sauvegarde d'un autre PC en cours d'envoi : fausse alerte durable | Nouvel essai 10 minutes plus tard, alerte seulement si rien n'est arrivé |
| Entrée sur « Fermer » ou un autre bouton appliquait les réglages abandonnés | Plus de bouton par défaut : Entrée active le bouton choisi, ou « Appliquer » depuis un champ |
| Problème de stockage caché par un message plus urgent | Toujours affiché dans la fenêtre |
| « Action requise » alors qu'il n'y a rien à faire | « Cloud : avertissement » |
| Unité absente pour un lecteur d'écran | « Rappel à partir de (% du quota) » |

- **Changement d'approche** : les fichiers partagés entre jeux avaient motivé trois refus de la relecture de sécurité. Au lieu d'ajouter une exception par cas, le nettoyage part maintenant de ce que le PC connaît : un fichier dont une version locale non archivée a besoin n'est jamais supprimé.
- **Fichiers** : `cloud_cleaner`, `shared_limits`, `cloud_sync_dialog`, `controller`, `storage_settings`, traduction, tests.
- **Vérifications** : 162 tests du moteur avec clang-cl, 165 avec le compilateur du zip, tous réussis. Vrai Backblaze réussi (256 vérifications), OneDrive non essayé. Les deux nouveaux tests échouent sur l'ancien code. Clavier rejoué dans le vrai Eden avec un faux Backblaze : Maj+Tab puis Entrée sur « Fermer » ferme sans rien appliquer ; Entrée dans un champ applique ; ordre de tabulation logique. Messages vus à l'écran : réglages illisibles, données manquantes.
- **Doutes** : clavier sans test automatique (les tests d'Eden n'ouvrent pas de fenêtre). Libellé « Cloud : avertissement » non vu à l'écran. Un service qui cacherait durablement une version la ferait renvoyer à chaque relevé.
- **Limites ajoutées** à `avancement.md` : versions cachées d'un jeu inconnu du PC, réglages changés au même instant, numéro maximal.
- **Suite** : quatrième relecture, validation officielle, zip.
