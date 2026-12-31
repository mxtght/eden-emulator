# Relectures de « Non connecté » et de la taille OneDrive : corrections

- **Contexte** : relectures de `fec4ad5330`. Code, sécurité et fenêtres validés, avec des réserves reproduites. Toutes sont corrigées ici.

| Réserve | Correction |
| --- | --- |
| OneDrive : taille jamais revérifiée pendant une longue partie, ajout d'un autre PC ignoré par le quota | Mesure toutes les 10 minutes au plus. Tant qu'elle peut être en retard, la plus grande des deux valeurs est gardée, moins ce qui vient d'être supprimé |
| Mesure en échec : jamais retentée au repos avec OneDrive, retentée à chaque envoi avec Backblaze | Une seule règle : prochain essai après le délai normal |
| « Non connecté » affiché à tort si l'espace est plein au démarrage | `SyncState::answered` retient que le service a déjà répondu |
| Accès refusé au démarrage : pas de bouton « Se connecter » | Bouton affiché |
| Versions en attente invisibles avec « Non connecté » | Nombre ajouté dans l'info-bulle |
| Essai réel : sous-dossier parfois laissé en place | Ménage armé avant la création, puis disparition vérifiée |

- **Échec du premier zip** : un nouveau test remettait le fichier de réglages au moment où Eden le réécrivait. Course dans le test, pas dans Eden. Le test laisse maintenant Eden réécrire seul ; les exigences ne changent pas. 40 répétitions sous charge réussies.
- **Fichiers** : `sync_manager`, `controller`, `cloud_sync_dialog`, traduction, tests, minimum de tests (252 à 255).
- **Vérifications** : tests du moteur réussis avec clang-cl et le compilateur du zip. Deux des trois nouveaux tests vérifiés en échec sur l'ancien code ; le troisième porte sur un état qui n'y existait pas. OneDrive réel réussi avec et sans chiffrement. Accès refusé puis rétabli vu à l'écran.
- **Doutes** : Backblaze réel a échoué une fois sur quatre passages de la nuit, le cloud ayant été jugé injoignable au lancement pendant trois gros envois simultanés. Réussi deux fois ensuite avec le même programme. Cause probable : erreur passagère du réseau ou du service, non prouvée. Dans ce cas, Eden prévient et laisse jouer.
- **Exception constatée** : l'accès OneDrive n'est lisible que par la session Windows qui l'a créé, comme l'accès d'essai précédent. Sur un autre poste, il faut se reconnecter. Exception à soumettre au propriétaire.
- **Suite** : contrôle des relecteurs, validation officielle, zip.
