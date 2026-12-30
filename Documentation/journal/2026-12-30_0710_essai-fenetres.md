# Essai des fenêtres dans Eden avec de fausses sauvegardes

- **Contexte** : la fonction était compilée et testée, mais ses fenêtres n'avaient jamais été ouvertes.
- **But** : parcourir la vraie application comme un utilisateur, sans compte cloud ni vraies sauvegardes.
- **Méthode** : `Artefact/tests/essai_ui/` relie les objets d'`eden.exe` à un faux Backblaze (dossier `cloud/`) et à un pilote interne qui clique et lit les fenêtres. `refaire.sh` (depuis le worktree) recompile, `p.sh pc1|pc2 "ordre"…` pilote deux « PC » isolés, chacun avec son dossier `user/`. `cloud/coupe` coupe le réseau, `cloud/lent` le ralentit. Le faux jeu `jeu.nro` est une boucle vide écrite par le script. À conserver : rejouable après chaque changement d'interface.
- **Parcours réussis** : mauvaise clé, connexion, création d'un dossier chiffré, second PC avec mot de passe faux puis juste, association du profil, récupération sur un PC sans sauvegarde (fichiers identiques), cloud plus récent, garder sa version, divergence et choix, coupure réseau, fermeture et lancement hors ligne, arrêt brutal pendant un envoi puis reprise, retour à une ancienne version, copie téléchargée, déconnexion.
- **Défauts trouvés et corrigés** :
  - Chemins de plus de 260 caractères : le reçu d'envoi n'était pas écrit, d'où une fausse erreur et un renvoi inutile. En lecture, une sauvegarde au chemin trop long aurait paru absente. L'option Windows qui lève la limite est désactivée sur la plupart des PC. `LongPath` la lève pour le stockage, les instantanés et les restaurations. Test : « paths longer than Windows usually allows », en échec sans la correction.
  - Une sauvegarde modifiée sans être ouverte par le service habituel d'Eden n'était enregistrée qu'au lancement suivant, alors que l'état affichait « à jour ». Les sauvegardes du jeu sont maintenant relues à son arrêt.
  - Interface en anglais quand Windows a une langue d'affichage différente du format régional : la langue est choisie comme le fait Eden.
  - Mauvaise clé Backblaze : message trompeur sur l'espace plein. Boutons standards restés en anglais. Colonnes de l'historique trop étroites.
- **Fichiers touchés** : `src/cloud_sync/{file_util,restorer,snapshot,service,version_store}`, `src/yuzu/cloud_sync/`, `src/tests/cloud_sync/restorer.cpp`.
- **Vérifications** : suite rapide 69 cas ; parcours ci-dessus ; vraies données d'Eden comparées avant et après (269 fichiers, inchangés).
- **Doutes** : le faux jeu n'ouvre pas sa sauvegarde lui-même. L'envoi au moment où un vrai jeu valide sa sauvegarde n'est couvert que par les tests automatiques. OneDrive n'a été essayé ni dans les fenêtres ni avec un vrai compte.
- **Suite** : compilation complète, fusion dans `cloud-sync-dev`, installateur.
