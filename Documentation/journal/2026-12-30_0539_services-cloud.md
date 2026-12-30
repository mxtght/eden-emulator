# Chiffrement, Backblaze B2, OneDrive et service

- **Contexte** : suite du développement après le redémarrage du PC.
- **Fait** :
  - Chiffrement facultatif : AES-256-GCM pour le contenu, AES-256-SIV pour les noms, clé dérivée du mot de passe par scrypt.
  - Clients Backblaze B2 (API native) et OneDrive (Microsoft Graph). Aucun ne sait effacer.
  - Réseau par WinHTTP : HTTPS seulement, redirections jamais suivies, annulation immédiate, réponse coupée refusée.
  - Connexion OneDrive par le navigateur, avec PKCE. Identifiants protégés par DPAPI.
  - Service : réglages, profils reliés entre PC, verrou contre deux Eden, démarrage et arrêt.
- **Défauts trouvés et corrigés** : liste de dossiers vidée pendant sa lecture ; mémoire libérée trop tôt après une annulation réseau ; service désactivé pris pour une configuration abîmée.
- **Découvertes** : Eden ignore l'index et le rang d'une sauvegarde dans son chemin ; la clé de synchronisation suit donc le profil et le jeu.
- **Fichiers** : `src/cloud_sync/`, `src/tests/cloud_sync/`.
- **Vérifications** : 58 cas réussis avec de faux services. HTTPS réel : Microsoft et Backblaze répondent, quatre certificats invalides sont refusés (`Artefact/tests/https_reel/`).
- **Doutes** : aucun compte réel utilisé. Les adresses et réponses des services suivent leur documentation, pas un essai.
- **Suite** : raccordement à Eden.
