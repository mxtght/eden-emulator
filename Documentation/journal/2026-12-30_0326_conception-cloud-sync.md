# Conception de Cloud Sync et plugin clangd

- **Contexte** : étape 3, étude du chemin complet d'une sauvegarde dans Eden.
- **But** : décider comment ne jamais perdre une sauvegarde, avant d'écrire le code.
- **Fait** : lecture de l'ouverture, de l'écriture, de la validation et de l'arrêt. Conception rédigée, skill `eden-save-sync` créé, trois services cloud comparés à partir de leur documentation officielle. Plugin `clangd-lsp` activé pour le projet.
- **Fichiers** : `Documentation/conception-cloud-sync.md`, `.claude/skills/eden-save-sync/SKILL.md`, `.claude/settings.json`.
- **Décisions** : versions immuables reliées par leurs parents, car l'heure des PC n'est pas fiable. Copie en arrière-plan avec compteur de modifications, pour ne pas bloquer le jeu. Aucune suppression dans l'interface du service cloud. Protocole S3 recommandé, car il convient à plusieurs services.
- **Découvertes** : `Commit()` et `IMultiCommitManager::Commit()` ne font rien. `IOFile` a un tampon : une copie prise au `Commit()` sans vidage serait incomplète. L'identifiant de profil diffère d'un PC à l'autre.
- **Vérifications** : lecture du code seulement, aucun comportement observé avec un jeu.
- **Doutes** : carte bancaire et région européenne chez Backblaze, non précisées dans les pages lues. Jeux lancés par un autre jeu, non étudiés. L'installation du plugin avait réordonné `settings.json` : seul l'ajout utile est conservé. `clangd` reste à essayer sur le code d'Eden.
- **Suite** : partie locale (instantané, versions, restauration) ; choix du service par le propriétaire.
