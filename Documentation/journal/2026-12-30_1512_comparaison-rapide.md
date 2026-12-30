# Comparaison des versions concurrentes : coût maîtrisé

- **Contexte** : relecture de sécurité de `834fce5d4c`, négative pour un point. Quelques centaines de fausses versions déposées dans le cloud bloquaient le lancement d'un jeu (403 s pour 300 versions concurrentes). Aucune perte ni fuite trouvée.
- **But** : même résultat, sans coût qui explose.
- **Fait** : nouveau module `src/cloud_sync/history.{h,cpp}`. Chaque version est lue une fois et son passé est parcouru une fois, puis les comparaisons se font sur des ensembles de bits. `PrepareLaunch` s'en sert ; `CompareProgress` est retiré de `version.{h,cpp}`.
- **Vérifications** : le test des sauvegardes identiques passe avec ce module.
- **Doutes** : mesure du temps, campagne au hasard et suite complète pas encore terminées à cette heure.
- **Suite** : mesurer avec le même scénario que le relecteur, puis valider.
