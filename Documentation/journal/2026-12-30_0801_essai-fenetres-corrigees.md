# Essai des fenêtres corrigées

- **Contexte** : les corrections de la première relecture touchent des fenêtres sans test automatique.
- **But** : les essayer dans `eden.exe`, avec de fausses sauvegardes et un faux Backblaze (`Artefact/tests/essai_ui/`).
- **Résultat** :
  - sauvegarde modifiée pendant qu'Eden est fermé : « vérification » au démarrage, puis envoi, sans lancer le jeu ;
  - dossier non chiffré : avertissement affiché, le refus ne connecte rien ;
  - dossier chiffré, profil relié, conflit entre deux PC réglé avec la version du cloud : plus de question au lancement suivant sur le même PC.
- **Découverte** : l'autre PC recevait une question « le cloud est plus récent » alors que ses fichiers étaient identiques. Eden avance maintenant sans rien demander ni toucher aux fichiers. Vérifié aussi dans la fenêtre.
- **Fichiers** : `src/cloud_sync/sync_manager.cpp`, `src/tests/cloud_sync/sync_manager.cpp`.
- **Changement de tests** : deux attentes passent de « mise à jour proposée » à « jouer » quand les fichiers sont identiques. Elles vérifient en plus que la suite se fait sans conflit.
- **Vérifications** : compilation complète avant cette dernière correction, 165 tests Eden et 69 tests d'outils réussis ; après elle, suite rapide 79 cas réussis.
- **Non essayé à la main** : deux fenêtres Eden sur les mêmes données, clé Backblaze limitée à un bucket public, mot de passe donné pour un dossier devenu non chiffré. Le moteur a un test pour chacun.
- **Suite** : validation officielle, publication, nouvelle relecture.
