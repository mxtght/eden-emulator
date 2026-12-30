# Artefacts internes

Fichiers internes qui ne font pas partie du projet. Le contenu est ignoré par Git, sauf ce fichier. Aucun secret ici, sauf dans l'archive d'export chiffrée.

Les originaux sont toujours dans le dossier principal du projet, jamais seulement dans un worktree. Les sous-dossiers sont créés au premier besoin ; un nouveau type de fichier donne lieu à un nouveau sous-dossier, décrit ici.

| Sous-dossier | Contenu |
| --- | --- |
| `tests/` | Fichiers et résultats de test ponctuels |
| `archives/` | Anciennes versions et archives conservées |
| `exports/` | Archives chiffrées créées par `scripts/exporter.py` (jamais incluses dans un export) |
| `captures/` | Captures d'écran et enregistrements |
| `logs/` | Journaux d'exécution |
| `telechargements/` | Fichiers téléchargés |
| `builds/` | Compilations temporaires |
| `outils/` | Outils de compilation portables installés par `scripts/outils.py` : CMake, Ninja, glslang. Aussi MSYS2 et le profil PGO d'Eden |
| `versions/` | Zips Windows créés par `scripts/creer_zip.py`, jamais publiés |
| `installateurs/` | Anciens installateurs d'essai, abandonnés |
| `sauvegardes-eden/` | Copies vérifiées des vraies sauvegardes du propriétaire. **Ne jamais modifier ni supprimer** : dossier verrouillé par Windows, voir `Documentation/README.md` |
| `copies-avant-essai/` | Copies vérifiées des vraies sauvegardes, faites avant un essai réel. Même règle et même verrou, posé sur chaque copie |
| `validations/` | Rapports de validation scellés, écrits seulement par `scripts/valider.py`. À conserver : ils autorisent les push et les fusions |
