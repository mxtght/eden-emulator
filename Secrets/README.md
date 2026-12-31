# Inventaire des secrets

`Secrets/` est l'emplacement unique des secrets du projet. Seuls ce fichier et `.env.example` sont versionnés ; ils ne contiennent aucune valeur.

À mettre à jour dès qu'un secret est ajouté, déplacé ou supprimé. Le script d'installation lit ce tableau : garder les six colonnes et une ligne par secret.

- **Fichier** : chemin relatif à `Secrets/`, entre accents graves.
- **Régénération** : commencer par « Automatique » si un script recrée le secret sans intervention ; son absence n'est alors pas un problème.
- **Copie** : emplacement imposé par un outil, entre accents graves, relatif à la racine du projet ou commençant par `~/`. Mettre `-` s'il n'y en a pas. L'installation y place la copie ; l'original reste ici. Une copie située dans le projet doit être ignorée par Git.

| Nom | Fichier | Usage | Service | Régénération | Copie |
| --- | --- | --- | --- | --- | --- |
| Clé des rapports de validation | `validation.key` | Sceller les rapports d'`Artefact/validations/` | Aucun (local) | Automatique : `scripts/valider.py` la recrée ; les anciens rapports deviennent invalides | - |
| Données personnelles à protéger | `donnees-personnelles.txt` | Termes refusés dans tout ce qui est publié, un par ligne | Aucun (local) | Manuelle : noms, e-mails et entreprise du propriétaire | - |
| Accès d'essai Backblaze | `.env` | Essais réels de Backblaze B2, bucket d'essai seulement | Backblaze B2 | Manuelle : créer une clé limitée au bucket d'essai, Read and Write, avec Allow List All Bucket Names | - |
| Accès d'essai OneDrive | `acces-onedrive-essai/credentials.bin` | Copie de l'accès des essais réels de OneDrive, compte neutre ; son `settings.json` est à côté. Lisible seulement par la session Windows qui l'a créé | OneDrive | Manuelle : se reconnecter au compte neutre depuis un Eden d'essai | - |
| Accès OneDrive du propriétaire | `acces-onedrive-proprietaire/credentials.bin` | Essais réels de OneDrive, autorisés par le propriétaire, uniquement dans un sous-dossier neuf du dossier de sauvegarde choisi ; son `settings.json` est à côté. Lisible seulement par la session Windows qui l'a créé | OneDrive | Manuelle : se reconnecter depuis Eden, puis recopier les deux fichiers | - |

## Exception : connexion GitHub

Le jeton OAuth de `gh` n'est pas dans `Secrets/`. Il reste dans le trousseau de l'OS et n'est jamais affiché, copié ni exporté. Sur un nouveau poste, il suffit de se reconnecter avec `gh auth login`.
