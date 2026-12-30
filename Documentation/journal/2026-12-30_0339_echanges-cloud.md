# Cloud Sync : échanges avec le cloud et file d'attente

- **Contexte** : deuxième lot de la [conception](../conception-cloud-sync.md).
- **But** : envoyer et récupérer des versions malgré les pannes, avec un service cloud interchangeable.
- **Fait** : interface `CloudProvider` (ajouter, lire, lister ; ni suppression ni remplacement), classe `CloudTransfer`, faux service cloud en mémoire pour les tests.
- **Fichiers** : `cloud_provider.h`, `cloud_transfer.*`, `version_store.*` dans `src/cloud_sync/` ; `cloud_transfer.cpp` et `fake_cloud.h` dans `src/tests/cloud_sync/`.
- **Décisions** : la file d'attente est l'ensemble des versions sans accusé de réception, donc rien ne peut se désynchroniser. Les parents partent avant les enfants, les fichiers avant la version. Une version locale abîmée est signalée sans bloquer les suivantes. L'historique distant est appris sans télécharger les sauvegardes.
- **Résultat** : 27 tests réussis, aucun ignoré.
- **Vérifications** : coupure à chaque appel réseau, réponse perdue après un envoi réussi, redémarrage entre chaque essai, fichier distant abîmé ou trop gros, version distante hostile, disque plein, deux PC divergents, horloge remontée. Quatre erreurs volontaires sont détectées : ordre d'envoi inversé, erreur réseau ignorée, téléchargement non vérifié, accusé abîmé accepté.
- **Correction** : cette entrée affirmait d'abord que les quatre erreurs étaient détectées, avant lecture du résultat. C'était faux. Trois ne l'étaient pas à cause d'une réutilisation de fichiers compilés dans l'essai. La quatrième, l'erreur réseau ignorée, montrait un vrai manque : aucun test ne simulait une panne d'un seul appel. Le test est ajouté et l'essai refait.
- **Doutes** : chaque fichier est chargé en mémoire pour l'envoi ; à revoir si une sauvegarde contient de très gros fichiers. Aucun vrai service essayé.
- **Suite** : fil d'arrière-plan, décision au lancement, raccordement à Eden.
