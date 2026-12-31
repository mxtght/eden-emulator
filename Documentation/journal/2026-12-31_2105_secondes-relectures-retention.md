# Rétention et quota : secondes relectures refusées, corrections et cases de réglage

- **Contexte** : relectures du code, de la sécurité et des fenêtres sur `b9fd331d46`. Tous les constats précédents sont confirmés corrigés, sauf la touche Entrée, incomplète. Trois nouveaux refus, un défaut chacun.
- **But** : corriger ces défauts, et appliquer les remarques du propriétaire sur les cases de réglage.

| Problème | Correction |
| --- | --- |
| Limite à 10 puis 50 pendant l'envoi du premier choix : 10 revenait, avec suppression des versions 11 à 30 | Chaque envoi est noté sur le disque avant de partir. S'il est dans le cloud, seul ce qui a changé depuis est appliqué. Vaut aussi après une réponse perdue ou un redémarrage |
| Versions reçues par le cloud mais plus montrées par le service : fichiers partagés supprimés | Aucune suppression tant qu'une version reçue manque ou qu'une sauvegarde annoncée n'a aucune version visible. Ce que le PC possède est renvoyé |
| Après un passage au clavier sur « Fermer », Entrée fermait la fenêtre et perdait la saisie | « Fermer » ne devient plus le bouton par défaut |
| Quota non rond venu du cloud : la fenêtre se croyait modifiée | La valeur d'origine est gardée tant que le champ n'est pas touché |
| Service trop lent, version locale illisible, réglages illisibles, cloud abîmé : signalés à moitié ou pas du tout | Un message pour chacun ; les trois derniers aussi dans la barre du bas |

**Cases de réglage** (demande du propriétaire) : nombres centrés, cases de même largeur et alignées, « % du quota » à côté de la case et non dedans.

- **Fichiers** : `shared_limits`, `cloud_cleaner`, `sync_manager`, `storage_settings`, `cloud_sync_dialog`, `controller`, traduction, tests.
- **Test modifié** : « many saves are cleaned in a few calls » créait 150 sauvegardes annoncées sans version, cas désormais suspendu. Elles ont maintenant une version. Ce que le test exige n'a pas changé.
- **Vérifications** : 160 tests du moteur avec clang-cl et 163 avec le compilateur du zip, tous réussis. Vrai Backblaze réussi (247 vérifications), OneDrive non essayé. Sans les corrections, les deux nouveaux tests de perte échouent. Contrôle des textes réussi.
- **Essai à l'écran** avec un faux Backblaze, sur `b9fd331d46` : réglages modifiés sur deux PC à la fois, restauration, place libérée 10 minutes après (1,2 Mo à 0,5 Mo), message d'une clé sans droit de suppression. Sur le code corrigé : la nouvelle disposition seulement.
- **Doutes** : la touche Entrée après un passage au clavier n'est pas couverte par un test automatique ; à rejouer par le relecteur. Numéro de réglages au maximum (fichier falsifié) : « Appliquer » ne débloque rien, sans perte.
- **Suite** : troisième relecture, validation officielle, zip.
