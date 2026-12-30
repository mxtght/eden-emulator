# Accès prêts pour les essais réels

- **Contexte** : le propriétaire a connecté un compte OneDrive neutre et créé une clé Backblaze limitée à un bucket d'essai privé.
- **But** : pouvoir essayer les vrais services sans ses données.
- **Fait** : inventaire des secrets, modèle `.env.example` et avancement mis à jour, sans aucune valeur.
- **Artefacts** : `Artefact/tests/essai_reel/onedrive/` et `backblaze/`, deux copies d'Eden avec un dossier de données isolé. À garder jusqu'à la validation de `cloud-sync-main`.
- **Vérifications** : clé acceptée et bucket privé, contrôlés en lecture seule. Aucun envoi essayé.
- **Doutes** : le jeton OneDrive est lié à la session Windows et renouvelé à chaque usage ; ne jamais l'utiliser depuis deux programmes à la fois.
- **Suite** : essai envoi, suppression locale, restauration sur les deux services avec de fausses sauvegardes.
