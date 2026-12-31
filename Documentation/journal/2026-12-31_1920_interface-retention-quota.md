# Interface : rétention, quota, rappel et place utilisée

- **Contexte** : demande du propriétaire validée le 31 décembre. Le moteur applique déjà les réglages.
- **Fait** :
  - fenêtre « Synchronisation des sauvegardes » : versions conservées, quota, rappel, suspension de l'envoi, place utilisée. Même formulaire (`StorageSettings`) dans la fenêtre du quota ;
  - question sur le quota après la connexion, ou une fois au lancement si le dossier n'a pas encore de réglages. Jamais pendant un jeu ;
  - message quand le rappel ou le quota est franchi, une fois par niveau et par session, avec le pourcentage et les tailles réels ;
  - barre du bas : place entre parenthèses, jaune au rappel, rouge au dépassement ;
  - menu sans points de suspension, tailles en Mo, Go et To partout ;
  - clé Backblaze sans droit de suppression : signalée.
- **Choix** : un quota annulé dans sa fenêtre n'est pas une réponse, la question revient au lancement suivant. « Non » en est une.
- **Traduction** : `lupdate` 6.11 perd le préfixe `CloudSyncUi::` des fenêtres et marque tout à revoir. Préfixes rétablis par script ; comparaison faite : aucune traduction existante modifiée, 35 ajoutées.
- **Vérifications** : compilation complète avec le compilateur du zip réussie. Règles de texte respectées (3 tests).
- **Découverte** : avec ce compilateur, un test de nettoyage plantait (0xC0000005). Cause dans le test : une fonction se supprimait elle-même avant de finir. Test corrigé ; clang-cl ne le montrait pas.
- **Doutes** : fenêtres pas encore vues à l'écran.
- **Suite** : essai piloté du vrai Eden avec un faux Backblaze, captures, puis relectures.

## Essai piloté du vrai Eden (faux Backblaze, sauvegardes fictives)

- **Réussi** : question unique au lancement d'un Eden déjà connecté ; fenêtre du quota (10 Go, rappel 80 %, blocage) ; rappel à 94 % en jaune ; dépassement à 114 % en rouge, envoi suspendu ; message au lancement suivant ; reprise de l'envoi quand le quota remonte ; aucun message pendant un jeu, message à son arrêt ou en fermant Eden en plein jeu ; second PC : réglages repris sans question.
- **Corrigé** : nombre et unité séparés en fin de ligne (espace insécable) ; rappel affiché à nouveau quand les réglages changent.
- **Fausse piste** : « données corrompues » venait du faux service, qui n'écrivait pas un nom de plus de 260 caractères. Eden n'est pas en cause. Le faux service s'arrête maintenant sur une écriture ratée.
- **Artefacts** : captures `q*.png`, `r*.png`, `j1*.png` dans `Artefact/tests/essai_ui/pc1/`.
