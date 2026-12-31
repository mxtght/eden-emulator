# Plantage au lancement d'un jeu : cache graphique d'un ancien Eden

- **Contexte** : le propriétaire a installé le zip `8920a37afc` à la place de son Eden du 20 décembre. Eden plante à chaque lancement du jeu.
- **But** : trouver la cause et permettre la reprise des essais.
- **Constat** : dernière ligne du journal d'Eden : `maxwell_to_vk.cpp: assert Unimplemented cull face=1`, juste après l'ouverture du cache Vulkan, puis `0xc0000005`. Même adresse aux deux plantages.
- **Cause** : le commit d'Eden `721657dd15` (25 décembre) ajoute `depth_range_scale` et `depth_range_offset` à `FixedPipelineState`, écrit tel quel dans `cache/shader/<jeu>/vulkan.bin`, sans changer `CACHE_VERSION`, resté à 19 depuis le 9 novembre. Un cache créé entre ces deux dates est accepté puis lu avec un décalage. L'en-tête du fichier du propriétaire porte bien 19.
- **Pas notre code** : aucune différence avec `eden-main` dans `src/video_core` ni `src/shader_recompiler`. Le même défaut est à attendre avec la nightly officielle.
- **Fait** : dossier de cache du jeu renommé en `01001f5010dfa000.ancien-cache`, sans suppression. Eden recrée le cache.
- **Décision** : code d'Eden non modifié (règle 8). Rien n'est signalé chez Eden par les agents.
- **Fichiers touchés** : documentation seulement.
- **Vérifications** : cause établie par lecture du code, du journal et de l'en-tête. Sauvegardes identiques à la copie d'avant essais.
- **Doutes** : relance du jeu à faire par le propriétaire. Tout utilisateur qui passe d'une nightly du 9 novembre au 25 décembre à la nôtre peut avoir ce plantage.
- **Suite** : reprise des essais ; mentionner le cas dans le résumé d'installation.
