# Essais des corrections de la revue outillée

- **Contexte** : `c060ba13d1`, compilé en entier. 182 tests d'Eden et 79 d'outils réussis.
- **Installateur** (`0.1.0-essai3`, silencieux) : second dossier refusé (code 2) sans rien y écrire ni changer la première installation ; mise à jour sur place et désinstallation réussies.
- **Fenêtres** (Eden d'essai, faux cloud, fausses sauvegardes) :
  - identifiants sans nom de dossier : « Les réglages de connexion sont illisibles. Se reconnecter au cloud. », puis reconnexion au dossier chiffré existant réussie ;
  - données copiées à la main sur un troisième faux PC, puis connexion : jeu lancé sans question sur les deux PC, « Cloud : à jour » ;
  - Échap deux fois sur un réseau lent : « Arrêt... » reste affichée jusqu'à la fin, puis Eden prévient que le cloud n'a pas pu être vérifié.
- **Données réelles** : les 269 fichiers de l'Eden installé sont inchangés (noms, tailles, dates).
- **Outils d'essai** : `Artefact/tests/essai_ui/` a un troisième PC (`pc3`), l'ordre `echap` et un réseau lent de 5 secondes.
- **Doutes** : message de l'installateur non vu à l'écran ; abandon pendant la connexion OneDrive testé seulement dans le moteur.
- **Suite** : validation, publication, nouvelle relecture complète.
