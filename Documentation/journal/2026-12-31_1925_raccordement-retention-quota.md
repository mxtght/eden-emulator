# Raccordement de la rétention, du quota et des réglages communs

- **Contexte** : le nettoyage du cloud et les réglages communs existaient sans être appelés.
- **But** : appliquer la limite sur le PC et dans le cloud, mesurer la place, bloquer l'envoi au-delà du quota.
- **Fait** dans `SyncManager` :
  - versions au-delà de la limite retirées du PC, aussi hors ligne, sauf la version que contient un dossier de sauvegarde. Le fil abandonne si le stockage est occupé et réessaie : un jeu n'attend jamais pour cela ;
  - nettoyage du cloud au démarrage, puis au plus toutes les 10 minutes, moins souvent au-delà de 20 sauvegardes à cause du nombre d'appels gratuits. Il s'interrompt dès qu'une sauvegarde est à envoyer ;
  - place mesurée au démarrage et après un nettoyage, complétée entre-temps par ce qui est envoyé ;
  - quota dépassé et blocage actif : rien n'est envoyé, l'attente à la fermeture s'arrête aussitôt ;
  - historique limité au nombre choisi, plus la version actuelle.
- **Choix** : tant que les réglages communs n'ont jamais été lus, rien n'est supprimé. Un autre PC peut avoir choisi d'en garder davantage.
- **Défaut trouvé et corrigé** : une version actuelle ancienne pouvait être présentée au-dessus de versions qui la remplacent, quand les versions intermédiaires avaient disparu. Le tri suit maintenant toute l'ascendance.
- **Outil corrigé** : le lanceur rapide, réparti sur 4 processus depuis aujourd'hui, mélangeait les tests différemment dans chacun. Certains tournaient deux fois, d'autres pas du tout. Les deux résultats « 138 tests » de l'entrée précédente ne prouvaient donc pas que tous avaient tourné. Corrigé et contrôlé : chaque test tourne une fois.
- **Test adapté** : l'historique de 600 versions règle la limite à 1000, puisque 10 est désormais la valeur par défaut. Ses contrôles sont inchangés.
- **Fichiers** : `src/cloud_sync/` (`sync_manager`, `retention`, `cloud_cleaner`), `src/tests/cloud_sync/sync_manager_limits.cpp`, `sync_manager.cpp`.
- **Vérifications** : 142 tests réussis (clang-cl), tous exécutés.
- **Doutes** : non essayé sur un vrai service ni avec le compilateur du zip.
- **Suite** : fenêtre, rappel, barre du bas, traduction.
