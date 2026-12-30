# Pause : chiffrement et client Backblaze en cours

- **Contexte** : redémarrage du PC demandé par le propriétaire pendant le développement.
- **But** : ne rien perdre et permettre la reprise.
- **Fait** : chiffrement facultatif (`crypto`, `cloud_folder`), interfaces HTTP, JSON et exploration de dossiers, client Backblaze B2.
- **Fichiers** : `src/cloud_sync/`, `src/tests/cloud_sync/`.
- **Vérifications** : avant le raccourcissement des noms chiffrés, 38 cas sur 39 réussis ; l'échec portait sur la longueur des noms. **Rien n'a été relancé depuis.** `http`, `json` et `backblaze` n'ont jamais été compilés.
- **Suite** :
  1. Ajouter les nouveaux fichiers aux `CMakeLists.txt`, avec `jacinth::jacinth` pour `yyjson.h`. Adapter le lanceur rapide.
  2. Compiler et tester avec un faux serveur Backblaze.
  3. OneDrive : dossiers créés explicitement, envoi par morceaux au-delà de 10 Mio, redirection suivie sans identifiants, jeton de rafraîchissement remplacé à chaque usage.
  4. Transport WinHTTP asynchrone et annulable, connexion par `http://localhost`, identifiants protégés par DPAPI.
  5. `SyncManager` : deux connexions, une pour les envois et une annulable pour le lancement d'un jeu.
  6. Dans Eden, vider le tampon après chaque écriture d'une sauvegarde suivie.
  7. Relancer la compilation de référence, interrompue : `python -B scripts/compiler.py --tests` dans le worktree `raccordement`.
