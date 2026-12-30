# Revue outillée de 00263fadde : sept défauts corrigés

- **Contexte** : `00263fadde` validé (178 tests d'Eden, 79 d'outils) et publié sur `cloud-sync-dev`. Relectures du code et de sécurité positives, `/security-review` sans alerte confirmée. `/code-review` sur tout le diff : sept défauts, la plupart anciens. Verdict négatif, aucune PR ouverte.

| N° | Défaut | Correction |
| --- | --- | --- |
| 1 | Une version jamais envoyée pouvait être notée « envoyée » si un fichier était illisible un instant. Progression perdue si le PC mourait ensuite. | `Download` relit toujours le disque et n'écrit pas de reçu pour une version jamais envoyée |
| 2 | Arrêt d'Eden entre l'écriture des identifiants et celle des réglages : envoi possible dans un dossier avec la clé d'un autre | Les identifiants nomment leur dossier. S'il diffère, Eden demande de se reconnecter |
| 3 | « Passer » attendait la connexion OneDrive d'un envoi bloqué | Le renouvellement ne garde plus le verrou, et chacun peut abandonner |
| 4 | Question entre deux sauvegardes identiques enregistrées par deux PC | Eden les réunit sans question |
| 5 | Installer dans un second dossier laissait deux copies | Refusé : mettre à jour sur place ou désinstaller d'abord |
| 6 | `pre-push` acceptait un fichier binaire ou accentué de `Secrets/` ou `Artefact/` | Contrôle sur la liste des fichiers du commit |
| 7 | `pre-push` ne contrôlait pas une ligne ajoutée commençant par `++ ` | Les en-têtes sont distingués du contenu |

- **Aussi** : Échap masquait la fenêtre d'attente avant la fin du travail ; `$r ??=programme` est refusé par les hooks ; l'installateur refuse plus d'options propres à un processeur.
- **Vérifications** : 1, 3, 4, 6 et 7 reproduits par un test qui échouait avant. Le test du 2 échoue si sa correction est retirée (essayé dans une copie jetable). 96 tests rapides du moteur au vert.
- **Échec** : première compilation complète arrêtée, car un second faux transport (`src/tests/core/cloud_save.cpp`), que les tests rapides ne compilent pas, n'avait pas la nouvelle méthode. Corrigé.
- **Impact** : les essais déjà connectés au cloud doivent se reconnecter une fois. Aucune version n'a été distribuée.
- **Leçon** : une relecture limitée aux changements ne remplace pas la revue de tout le diff.
- **Doutes** : 5 et Échap sont à essayer à l'écran.
- **Suite** : compilation, essais, validation, nouvelle revue.
