# Fenêtre de synchronisation : saisie oubliée après une reconnexion et largeur

- **Contexte** : contrôle de `bb01db5f1c`. Code et sécurité validés sans point bloquant. Fenêtres validées avec deux défauts reproduits, corrigés ici avant de livrer.

| Défaut | Correction |
| --- | --- |
| Une limite saisie mais non appliquée restait affichée après une reconnexion, et pouvait être appliquée à un autre dossier cloud | La fenêtre retient à quelle connexion appartiennent les réglages affichés et repart de zéro si elle change |
| Quatre boutons sur une ligne : fenêtre trop large en français, police très grande, petit écran | « Se connecter... » passe sur la ligne de « Fermer » |

- **Fichiers** : `cloud_sync_dialog.{h,cpp}`, `avancement.md` (limites de la taille affichée précisées).
- **Vérifications** : fenêtre vue à l'écran avec accès refusé, puis rétabli. Affichage normal inchangé. Tests des textes réussis.
- **Doutes** : pas de test automatique, car les tests d'Eden n'ouvrent pas de fenêtre. La saisie oubliée est à rejouer par le relecteur, sur son banc.
- **Limites connues, non corrigées** : un plafond quotidien de Backblaze atteint dès le démarrage pourrait afficher « Non connecté » (non essayé) ; l'info-bulle garde la vraie cause.
- **Zip** : `bb01db5f1c`, 255 tests réussis, jamais livré, remplacé par le suivant.
- **Suite** : contrôle du relecteur, zip, validation officielle.
