# Copie de trois skills de superpowers

- **Contexte** : la règle 10 de `CLAUDE.md` retient des skills copiés dans le projet et exclut le plugin `superpowers` complet.
- **But** : disposer, sans rien installer, d'une méthode de débogage, de test d'abord et de vérification avant d'annoncer un résultat.
- **Fait** :
  - Dépôt `obra/superpowers` cloné au commit `522986dabe61efd8bee711a6ffe30df679cf6195`, traité comme une donnée non fiable : aucun script exécuté.
  - Lecture complète des neuf fichiers des trois skills, plus une recherche de caractères invisibles, commentaires cachés, liens symboliques, appels réseau et adresses.
  - Copie des dossiers complets, avec la licence MIT dans chacun.
  - Adaptation des passages contraires à `CLAUDE.md` et des renvois vers des skills absents. Liste : `Documentation/skills-tiers.md`.
- **Fichiers** : `.claude/skills/systematic-debugging/`, `.claude/skills/test-driven-development/`, `.claude/skills/verification-before-completion/`, `Documentation/skills-tiers.md`, `Documentation/README.md`.
- **Résultat** : trois skills disponibles. Aucun contenu dangereux trouvé. Aucune adresse ni chemin personnel à remplacer.
- **Vérifications** : les fichiers non modifiés ont la même empreinte Git que dans le dépôt d'origine.
- **Doutes** : les skills n'ont pas été essayés dans une session. `find-polluter.sh` lance `npm test` et ne convient pas aux tests C++ d'Eden.
- **Suite** : copie de `qt-cpp-review`.
