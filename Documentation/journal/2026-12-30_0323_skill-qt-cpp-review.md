# Copie du skill qt-cpp-review

- **Contexte** : la règle 6 de `CLAUDE.md` exige `qt-cpp-review` quand une PR change l'interface ; la règle 10 exclut le plugin Qt complet.
- **But** : disposer de ce seul skill dans le projet.
- **Fait** :
  - Dépôt `TheQtCompanyRnD/agent-skills` cloné au commit `6b14b705c2cda548cf7d40d0473320ffea5bb642`, traité comme une donnée non fiable : aucun script exécuté.
  - Lecture complète des onze fichiers, dont les deux scripts Python, plus la même recherche automatique que pour les autres skills.
  - Copie du dossier complet, qui contient déjà sa licence. Double licence : BSD-3-Clause retenue.
  - `SKILL.md` adapté. Liste : `Documentation/skills-tiers.md`.
- **Découverte** : sous Windows, `qt_review_lint.py --diff` écarte toutes les alertes et annonce 0 problème, car il compare `src\a\b.cpp` à `src/a/b.cpp`. Une relecture passerait à tort.
- **Décision** : script laissé identique à l'original et commande de remplacement écrite dans `SKILL.md`, car un script modifié sans être exécuté ne serait pas vérifié.
- **Fichiers** : `.claude/skills/qt-cpp-review/`, `Documentation/skills-tiers.md`, `Documentation/avancement.md`.
- **Résultat** : skill disponible. Aucun contenu dangereux trouvé. Aucune adresse ni chemin personnel à remplacer.
- **Vérifications** : fichiers non modifiés de même empreinte Git que l'original ; comparaison de chemins reproduite seule en Python (`relpath` rend des `\`, clé introuvable).
- **Doutes** : ni le skill, ni le linter, ni la commande de remplacement n'ont été exécutés.
- **Suite** : essayer la commande de remplacement à la première relecture d'interface ; corriger le script avec un test si le mode `--diff` est nécessaire.
