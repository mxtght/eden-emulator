# Essai sur un vrai OneDrive et fenêtres vérifiées à l'écran

- **Contexte** : suite de l'entrée `relecture-834fce5d4c`. Le propriétaire a signalé des textes coupés et un ton trop familier.
- **But** : vérifier OneDrive avec le compte d'essai neutre, puis chaque fenêtre avec les nouveaux textes, agrandie à 150 %.

## OneDrive

- Programme : second test masqué de `src/tests/cloud_sync/real_service.cpp`, par le même chemin qu'Eden (`Service`), avec les données de l'Eden d'essai connecté. Fausses sauvegardes, rien n'est supprimé en ligne.
- Vérifié, avec chiffrement : envoi, suppression locale, restauration identique, reprise sans aucune donnée locale hormis la connexion, retour à une version antérieure, jeton renouvelé et enregistré.
- 20 Mio envoyés en 10,9 s, petite sauvegarde suivante en 1,3 s (un seul essai).
- Copie des fichiers d'accès faite avant l'essai : `Secrets/acces-onedrive-essai/` (rangée d'abord dans `Artefact/`, où les secrets sont interdits, puis déplacée ; jamais publiée), à supprimer à la fin des essais.

## Fenêtres

| Constat | Correction |
| --- | --- |
| Texte des boutons collé au bord | Marge ajoutée (`Text::WidenButtons`), vue à l'écran |
| Bouton « Cancel » en anglais quand Eden démarre directement sur un jeu : la langue arrive pendant la question | Bouton propre à la fenêtre au lieu d'un bouton standard de Qt |
| Nom des sauvegardes coupé dans l'historique | Retour à la ligne, fenêtre plus large |

- Parcours complet essayé dans `eden.exe` à 150 %, avec le faux Backblaze : état, déconnexion, connexion (quatre pages), historique, mise à jour, conflit, choix, relance. Après le choix, aucune question n'est reposée.

## Suivi

- **Vérifications** : 191 tests d'Eden et 82 des outils réussis sur `fb5d87c41c` ; 200 longues séquences au hasard réussies.
- **Doutes** : la dernière largeur de l'historique n'est pas revue à l'écran. Pages OneDrive de la connexion et fenêtre de restauration non revues avec les nouveaux textes. OneDrive sans chiffrement non essayé en réel.
- **Suite** : fusion, validation, relectures de code, de sécurité et de l'interface.
