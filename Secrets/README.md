# Inventaire des secrets

`Secrets/` est l'emplacement unique des secrets du projet. Seuls ce fichier et `.env.example` sont versionnés ; ils ne contiennent aucune valeur.

À mettre à jour dès qu'un secret est ajouté, déplacé ou supprimé. Le script d'installation lit ce tableau : garder les six colonnes et une ligne par secret.

- **Fichier** : chemin relatif à `Secrets/`, entre accents graves.
- **Copie** : emplacement imposé par un outil, entre accents graves, relatif à la racine du projet ou commençant par `~/`. Mettre `-` s'il n'y en a pas. L'installation y place la copie ; l'original reste ici. Une copie située dans le projet doit être ignorée par Git.

| Nom | Fichier | Usage | Service | Régénération | Copie |
| --- | --- | --- | --- | --- | --- |

Aucun secret n'est enregistré pour le moment.
