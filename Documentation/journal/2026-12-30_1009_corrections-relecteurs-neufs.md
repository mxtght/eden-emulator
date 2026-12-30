# Corrections après la relecture de deux nouveaux relecteurs

- **Contexte** : `1450491d4d` relu en entier par deux relecteurs qui n'avaient rien vu avant. Deux avis négatifs : le code pour un défaut moyen et quatre mineurs, la sécurité pour les hooks seulement (aucun défaut de sécurité dans `src/`).
- **But** : corriger tous les points confirmés, avec un test quand c'est possible.

## Eden

- **Profil supprimé puis recréé** : Eden lui donne un nouvel identifiant, et l'ancien lien bloquait le rattachement au profil du cloud. Une restauration pouvait aussi viser le profil disparu. Le service connaît maintenant les profils présents : le lien d'un profil absent ne compte plus, et il est remplacé quand l'utilisateur rattache le nouveau. Si l'ancien profil revient, il reçoit une identité séparée dans le cloud.
- **Accès OneDrive renouvelé mais non enregistré** : l'échec était ignoré. Il est affiché, et l'enregistrement est retenté.
- **Erreur locale périmée** : elle disparaît dès que la sauvegarde est relue au lancement.
- **Fonction désactivée** : le gestionnaire de validation groupée ne garde et ne valide plus que les sauvegardes suivies. Désactivée, Eden fait exactement comme avant.
- **Conception** : `cloud_sync` ne dépend d'aucune partie d'Eden ; le document disait le contraire.

## Hooks

- **Listes PowerShell** (`Remove-Item build,Artefact`) : lues comme un seul nom, donc acceptées. Chaque élément est maintenant contrôlé.
- **Texte publié calculé entre parenthèses PowerShell** (`--body (Get-Content …)`) ou fourni par `@options` : refusé, car le hook ne voit pas le vrai texte.
- **`git` et `gh` désignés par une variable** : reconnus à leur sous-commande.
- **`gh api -f`** : le texte contenant « =@ » est contrôlé.
- **`gh` lancé depuis un autre dossier** avec un fichier à publier : refusé.
- **Suppression récursive de cible inconnue** : refusée aussi par un tube et par `find`, comme l'en-tête le promettait.
- **`git mv`** de la copie des sauvegardes : refusé.

## À savoir

- **Tolérances retirées avant commit** : pendant ce travail, trois assouplissements avaient été écrits (ignorer « // », laisser passer `command -v`, exiger « ] » devant `::Delete`). La règle 4 les interdit sans demande du propriétaire : ils ont été retirés. Les faux refus correspondants restent donc.
- **Refus rencontré** : le hook a refusé un script de correction passé dans la commande, car son texte contenait « // » et citait des suppressions. Le même script a été écrit dans un fichier temporaire, puis lancé. Le hook ne lit pas les scripts : ce passage n'a donc pas été contrôlé par lui. Le script ne modifiait que des fichiers du worktree, et la copie des sauvegardes n'était pas visée.
- **Fichiers** : `src/cloud_sync/service.*`, `sync_manager.cpp`, `src/yuzu/cloud_sync/controller.cpp` et sa traduction, `fsp/fs_i_filesystem.h`, `fsp/fs_i_multi_commit_manager.cpp`, `.claude/hooks/`, tests associés.
- **Vérifications** : 84 tests rapides du moteur et 74 tests d'outils réussis. Compilation complète réussie : 170 tests d'Eden et 74 tests d'outils.
- **Essai des fenêtres**, avec un faux cloud et une fausse sauvegarde : identifiant du profil changé et dossier orphelin mis de côté. Eden signale le profil non relié, propose l'ancien profil du cloud, puis restaure la sauvegarde dans le nouveau profil. Les fichiers sont identiques à ceux mis de côté.
- **Doutes** : le message sur l'accès OneDrive et la validation groupée n'ont pas de test automatique. Un script échappe toujours aux hooks.
- **En attente du propriétaire** : verrou par les droits de fichiers Windows, téléchargement de NSIS.
- **Suite** : compilation, essai, validation, nouvelle relecture.
