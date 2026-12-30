# Conception à valider avant tout développement

- **Contexte** : le propriétaire veut tout mettre au clair avant le développement, et un résultat installable sur tous les PC Windows.
- **Fait** : développement arrêté. Deux règles ajoutées à `CLAUDE.md` (conception d'abord, installation). Conception complétée : installation, décisions à prendre.
- **Règle remplacée** : « avance sur la partie locale pendant l'étude » ne vaut plus pour le code de la fonction.
- **Découvertes** : l'installateur d'Eden utilise le même nom et le même dossier que la version officielle ; la vérification des mises à jour pointe vers les versions officielles ; le code exige SSE4.1.
- **Fichiers** : `CLAUDE.md`, `Documentation/conception-cloud-sync.md`, `Documentation/avancement.md`.
- **Vérifications** : lecture de `dist/installer.nsi`, `CMakeLists.txt`, `docs/user/Architectures.md`. Aucun installateur n'a été construit ni essayé.
- **Doutes** : pas de hook pour ces règles : une machine ne sait pas reconnaître un accord ni un essai sur un autre PC.
- **Suite** : réponses du propriétaire, puis mise à jour de la conception.
