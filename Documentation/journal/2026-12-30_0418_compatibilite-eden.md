# Réponses du propriétaire et compatibilité avec Eden

- **Contexte** : suite des questions de conception.
- **Décisions** : emplacement libre dans OneDrive, avec accès complet ; si l'utilisateur garde sa version locale, Eden propose de mettre le cloud à jour avec elle ; emplacement et format des sauvegardes locales inchangés ; compatibilité avec les futures mises à jour d'Eden.
- **Fichiers** : `CLAUDE.md` (règle de compatibilité), `Documentation/conception-cloud-sync.md`.
- **Vérifications** : relecture seulement, aucun code modifié.
- **Doutes** : aucun hook pour la règle de compatibilité ; elle sera couverte par des tests quand la fonction sera raccordée. Une mise à jour d'Eden qui réécrit le code des sauvegardes demandera une adaptation.
- **Suite** : réponse sur la copie de sécurité automatique, confirmation de la conception.
