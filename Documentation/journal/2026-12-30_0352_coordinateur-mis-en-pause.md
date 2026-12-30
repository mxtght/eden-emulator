# Coordinateur en arrière-plan, puis pause du développement

- **Contexte** : le propriétaire demande de tout mettre au clair avant tout développement.
- **But** : ne rien perdre du travail déjà fait, sans l'intégrer.
- **Fait** : `SyncManager` (instantanés et envois en arrière-plan, décision au lancement) écrit avant la demande, enregistré ici tel quel. Aucun raccordement à Eden, aucune interface.
- **Fichiers** : `src/cloud_sync/`, `src/tests/cloud_sync/`.
- **Vérifications** : 34 tests réussis en une exécution, hors compilation complète d'Eden. Une série de répétitions des tests concurrents était encore en cours : son résultat n'est pas connu ici.
- **Défaut trouvé et corrigé** : après un disque plein, une sauvegarde validée attendait le délai d'inactivité au lieu du nouvel essai prévu.
- **Statut** : prototype non relu, non fusionné, non publié. Il sera adapté ou jeté selon la conception validée.
- **Suite** : attendre l'accord du propriétaire sur la conception.
