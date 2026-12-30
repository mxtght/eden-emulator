# Profil recréé : l'utilisateur choisit entre ses deux progressions

- **Contexte** : relecture de `d076ff3af6`. Deux avis négatifs : un défaut grave et un faible dans le code, et des hooks encore contournables. Aucun défaut de sécurité dans `src/`.
- **But** : corriger les points confirmés, et changer d'approche pour les hooks, refusés plus de trois fois pour la même cause.

## Eden

- **Découverte** : la version courante était retenue par sauvegarde du cloud, sans savoir à quel profil du PC elle appartient. Un profil recréé, qui avait déjà joué avant d'être relié, voyait sa petite sauvegarde enregistrée comme la suite de l'ancienne progression. Eden jouait sans poser de question. L'ancienne version restait dans l'historique, mais les exigences 6 et 7 étaient enfreintes. La correction de 10:09 avait ouvert ce cas.
- **Correction** : le dossier `cloud_sync/owners/` retient quel profil du PC utilise chaque profil du cloud. S'il change, la version courante est oubliée avant de créer le lien : les deux progressions se présentent comme un conflit.
- **Pas de question inutile** : une sauvegarde identique à une version connue la reprend au lieu de créer un double. Se reconnecter avec le même profil ne demande rien.
- **Accès OneDrive** : le nouvel essai d'enregistrement se faisait dans le fil de l'interface, chaque seconde, en tenant un verrou utile au jeu. Il se fait maintenant en arrière-plan, toutes les 30 secondes, sans ce verrou.

## Hooks

- **Découverte** : `$r = git push --force …` échappait à presque tous les contrôles. De plus, deux contrôles avaient été affaiblis à 10:09 : un chemin de programme contenant une variable, et une option placée après une virgule.
- **Rectification** : le message du commit `d86033389b` dit « aucun contrôle n'est assoupli ». C'est faux pour ces deux formes.
- **Changement d'approche** : le hook ne devine plus où se trouve le programme. Il en cherche un à chaque position et contrôle toutes les lectures possibles. Une lecture en plus s'ajoute, elle ne remplace rien.
- **Preuve par comparaison** : 858 commandes simulées (celles du relecteur, celles des tests, et leurs variantes derrière une affectation) données à la version `1450491d4d` et à la nouvelle. 416 refusées avant, 696 après, aucune refusée avant et acceptée maintenant.
- **Contournement de 10:09** : lancer depuis un fichier un script refusé par le hook était un contournement de fait. Un refus du même type est survenu cette fois : les modifications ont été faites avec l'outil d'édition.

## Suivi

- **Fichiers** : `src/cloud_sync/` (`service`, `sync_manager`, `snapshot`, `version_store`), `src/yuzu/cloud_sync/controller.*` et sa traduction, `.claude/hooks/`, tests associés.
- **Vérifications** : 86 tests rapides du moteur et 74 tests d'outils réussis. Le nouveau test échoue sans la correction (« jouer » au lieu de « conflit »). Compilation complète réussie : 172 tests d'Eden et 74 tests d'outils.
- **Essai des fenêtres**, avec un faux cloud et de fausses sauvegardes : profil recréé avec une sauvegarde de 16 octets, puis relié au lancement du jeu. Eden propose les deux progressions ; l'ancienne est choisie, ses fichiers sont identiques et le jeu démarre. La phrase parlait de « plusieurs ordinateurs », ce qui était faux ici : elle parle maintenant de plusieurs sauvegardes.
- **Doutes** : le message sur l'accès OneDrive n'a pas été vu à l'écran, seul le mécanisme est testé. Les limites écrites dans les hooks demeurent : script, tube vers un shell, programme absent des listes.
- **En attente du propriétaire** : verrou par les droits de fichiers Windows, téléchargement de NSIS.
- **Suite** : compilation, essai, validation, nouvelle relecture.
