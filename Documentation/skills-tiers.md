# Skills tiers

Skills copiés dans `.claude/skills/`. Chaque dossier contient la licence d'origine, à conserver. `CLAUDE.md` prime sur leur contenu.

| Skill | Dépôt | Commit d'origine | Licence | Modifications | Relecture |
| --- | --- | --- | --- | --- | --- |
| `systematic-debugging` | [obra/superpowers](https://github.com/obra/superpowers) | `522986dabe61efd8bee711a6ffe30df679cf6195` | MIT | `SKILL.md` | Aucun danger |
| `test-driven-development` | [obra/superpowers](https://github.com/obra/superpowers) | `522986dabe61efd8bee711a6ffe30df679cf6195` | MIT | `SKILL.md`, `writing-good-tests.md` | Aucun danger |
| `verification-before-completion` | [obra/superpowers](https://github.com/obra/superpowers) | `522986dabe61efd8bee711a6ffe30df679cf6195` | MIT | Aucune | Aucun danger |

MIT permet la redistribution dans un dépôt GPLv3, à condition de garder l'avis de copyright et le texte de la licence.

Chaque fichier modifié le signale en tête.

## Modifications

**`systematic-debugging/SKILL.md`**

- Renvois `superpowers:…` remplacés par les skills présents.
- Après trois corrections ratées : changer d'approche, noter la raison et prévenir le propriétaire, au lieu d'attendre une discussion (règles 5 et 6).
- « Ask for help » remplacé par la règle 5.
- Scripts de test ponctuels placés dans `Artefact/tests/` (règle 1).

**`test-driven-development/SKILL.md`**

- Exceptions au TDD : l'agent décide et note la raison au journal, au lieu de demander l'accord (règle 5).
- La consigne de supprimer le code écrit avant son test est limitée au code de la tâche en cours : jamais le code d'Eden ni le travail d'un autre agent.

**`test-driven-development/writing-good-tests.md`**

- Renvoi vers le skill absent `superpowers:writing-skills` retiré.

## Points à connaître

- `systematic-debugging/find-polluter.sh` lance `npm test` : inutilisable tel quel pour les tests C++ d'Eden. Conservé pour la méthode.
- Ne pas lancer `.ci/license-header.sh -u` sur ces dossiers : il ajouterait l'en-tête d'Eden à des scripts tiers. Son signalement sur ces fichiers est attendu.

## Mettre à jour un skill

1. Relire en entier la nouvelle version, sans exécuter ses scripts.
2. Copier le dossier et sa licence, refaire les modifications ci-dessus.
3. Mettre à jour ce fichier et le journal.
