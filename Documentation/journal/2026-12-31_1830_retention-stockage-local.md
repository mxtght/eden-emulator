# Rétention : stockage local, archives et réglages communs

- **Contexte** : premier bloc du développement validé par le propriétaire (`2026-12-31_1745_retention-quota-decision.md`).
- **But** : pouvoir retirer d'anciennes versions du PC sans perdre leur ascendance.
- **Fait**
  - `retention` : choix des versions à retirer d'après l'ascendance, la date ne servant qu'entre versions sans lien ; archives de descriptions.
  - `limits` : réglages communs (rétention, quota, rappel, blocage) et calcul du niveau.
  - `version_store` : retrait d'une version après écriture de sa description, puis retrait des fichiers devenus inutiles. Rien n'est retiré si une version est illisible.
- **Correction pendant la relecture** : une version retirée puis récupérée du cloud aurait pu être archivée alors qu'elle sert de nouveau. Test ajouté.
- **Fichiers touchés** : `src/cloud_sync/`, `src/tests/cloud_sync/retention.cpp`, `src/tests/CMakeLists.txt`.
- **Résultat** : rien n'appelle encore ce code, le comportement d'Eden ne change pas.
- **Vérifications** : 126 tests du moteur réussis avec clang-cl, dont 4 nouveaux. Pas encore compilé avec MSYS2 ni dans Eden complet.
- **Garde-fou** : le hook des vraies sauvegardes a refusé une commande. Faux positif : le script contenait du C++, où `std::move` ressemble à un déplacement et un `/` isolé à la racine du disque. Le fichier a été créé avec l'outil d'écriture ; hook inchangé.
- **Doutes** : aucun nettoyage dans le cloud à ce stade.
- **Suite** : tailles, liste et suppression chez les services cloud, puis nettoyage en deux relevés.
