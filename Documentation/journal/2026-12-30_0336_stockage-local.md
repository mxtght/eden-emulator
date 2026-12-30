# Cloud Sync : stockage local, instantanés et restauration

- **Contexte** : premier lot de la [conception](../conception-cloud-sync.md), indépendant du service cloud.
- **But** : enregistrer des versions sûres d'une sauvegarde et la remettre en place sans risque de perte.
- **Fait** : bibliothèque `src/cloud_sync/`, qui ne dépend que d'OpenSSL et de la bibliothèque standard. Format de version, stockage, instantané, comparaison par les parents, restauration avec reprise après crash.
- **Fichiers** : `src/cloud_sync/`, `src/tests/cloud_sync/`, une ligne dans `src/CMakeLists.txt`, cinq dans `src/tests/CMakeLists.txt`.
- **Décisions** : revenir à une ancienne version crée une nouvelle version, sinon les autres PC y verraient un conflit. Un fichier `head` illisible n'empêche pas d'enregistrer : la version apparaît alors en conflit. Un bloc existant est relu avant d'être réutilisé, et réécrit s'il est abîmé. Les liens dans une sauvegarde sont refusés.
- **Résultat** : 18 tests réussis, aucun ignoré.
- **Vérifications** : compilation à part avec clang-cl, sans avertissement, par `Artefact/tests/cloud_sync_rapide/lancer.py` (dossier principal). Cinq erreurs introduites volontairement dans des copies sont toutes détectées : bloc abîmé réutilisé, écriture concurrente ignorée, sauvegarde vide acceptée, reprise annulée, version sans ses fichiers.
- **Doutes** : pas encore compilé avec Eden entier, la compilation de référence étant en cours. Linux et macOS non essayés. Le crash est simulé entre deux étapes, pas par une vraie coupure de courant. Rien n'est encore raccordé à l'émulateur.
- **Suite** : file d'attente et faux service cloud.
