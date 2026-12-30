# Messages professionnels et fenêtres jamais coupées

- **Contexte** : retour du propriétaire, capture à l'appui. Texte et boutons coupés dans la fenêtre de synchronisation ; messages trop familiers.
- **But** : une interface au niveau d'un logiciel du commerce.
- **Cause de l'affichage** : une largeur minimale posée sur la fenêtre remplace celle que Qt calcule d'après les boutons et les textes.
- **Fait** : la fenêtre principale et celle du lancement prennent toujours la taille de leur contenu ; dans celle de connexion, la taille minimale porte sur les pages. Une centaine de textes réécrits, en anglais et en français. Règle précisée dans `CLAUDE.md`.
- **Fichiers** : `src/yuzu/cloud_sync/`, `tests/test_textes.py`, `CLAUDE.md`.
- **Vérifications** : `test_textes` passe ; il refuse maintenant la première personne, des tournures orales et « you », « your », « my » en anglais.
- **Doutes** : pas encore compilé ni vu à l'écran.
- **Suite** : compilation, essai des fenêtres avec une grande police.
