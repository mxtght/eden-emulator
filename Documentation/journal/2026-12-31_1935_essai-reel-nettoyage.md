# Essai du nettoyage complet sur le vrai Backblaze

- **Contexte** : le nettoyage n'avait tourné que sur de faux services.
- **But** : vérifier rétention, taille et réglages communs sur un vrai service, dans le bucket d'essai.
- **Fait** : `CheckCleaning` ajouté à `real_service.cpp` (test caché). Six versions envoyées, trois conservées ; un second PC reprend les réglages, liste trois versions, restaure la plus récente et la plus ancienne. Seule l'horloge est fausse, pour ne pas attendre dix minutes.
- **Résultat** : réussi avec et sans chiffrement, 246 vérifications. Premier envoi de 20 Mio : 4,2 s et 2,6 s ; petite sauvegarde ensuite : 1,6 s et 0,3 s.
- **Vérifications** : suite du moteur avec clang-cl, 142 tests réussis en quatre parties de même graine. Avec le compilateur du zip, trois parties sur quatre réussies ; la quatrième s'arrêtait sur le test corrigé en 8f497e215f, à relancer.
- **Artefacts** : aucun. Les dossiers « Essai é … » restent dans le bucket d'essai.
- **Doutes** : OneDrive réel non essayé, deux vrais PC en même temps non plus.
- **Suite** : essai des fenêtres à l'écran.

## Avec le compilateur du zip (917bf913eb)

- Suite de synchronisation : 145 tests réussis en quatre parties, dont celui qui s'arrêtait.
- Vrai Backblaze : réussi, 250 vérifications, avec et sans chiffrement.
- Relectures du code, de la sécurité et de l'interface demandées sur ce commit.
