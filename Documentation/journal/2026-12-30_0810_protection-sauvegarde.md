# Protection de la copie des vraies sauvegardes, refaite

- **Contexte** : deuxième refus des relecteurs, sur `99fb354152`. Le hook laissait passer `rm -rf ../*`, un dossier parent, `find -delete`, un tube, `cmd /c`, des accolades.
- **But** : bloquer toute suppression qui atteint la copie, et refuser en cas de doute.
- **Fait** :
  - nouveau module `.claude/hooks/garde_sauvegardes.py` : les chemins sont résolus puis comparés au dossier réel, parents compris ; une suppression récursive dont la cible est inconnue (variable, tube) est refusée ;
  - `vie_privee.py` : anciens codages de Windows, termes en plusieurs mots, textes UTF-16 ;
  - `exporter.py` : seuls les outils réellement recréés sont exclus.
- **Résultat** : 71 tests d'outils réussis, dont 24 nouvelles commandes refusées et 5 nouvelles acceptées.
- **Conséquence** : `rm -rf "$VARIABLE"` est maintenant refusé. Écrire le chemin complet.
- **Doutes** : un programme quelconque peut encore supprimer la copie sans passer par une commande analysable. Une seconde copie hors du projet reste la seule vraie garantie.
- **Suite** : corriger l'état affiché, puis nouvelle validation.
