# Conception de Cloud Sync

Statut : **validée par le propriétaire le 30 décembre 2026**. Le tableau « Décisions du propriétaire » prime sur le reste.

## Ce que fait Eden aujourd'hui

| Étape | Code | Constat |
| --- | --- | --- |
| Ouverture | `fsp_srv.cpp`, `OpenSaveDataFileSystem` et `…BySystemSaveDataId` | Seul endroit où l'on sait qu'un `IFileSystem` est une sauvegarde, et laquelle. |
| Emplacement | `savedata_factory.cpp`, `GetFullPath` | Deux dispositions possibles : ancienne (`user/save/0…0/<utilisateur>/<jeu>`) et future (`user/save/account/…`). Il faut utiliser le chemin réellement ouvert, sans le recalculer. |
| Écriture | `fs_i_file.cpp` → `vfs_real.cpp` → `IOFile` (`fwrite`) | Le jeu écrit directement dans le dossier final. Il n'y a pas de journal comme sur la console. |
| Validation | `IFileSystem::Commit()` | Ne fait rien et répond « réussi ». |
| Validation groupée | `IMultiCommitManager::Commit()` | Ne fait rien non plus. Des jeux peuvent ne valider que par ce chemin. |
| Arrêt | `core.cpp`, `ShutdownMainProcess` | Après `services.reset()` et `fs_controller.Reset()`, plus aucun jeu n'écrit. |

Quatre conséquences :

1. **Tampon.** Un fichier encore ouvert peut garder des données dans le tampon de `fwrite`. Quand la synchro est active, chaque écriture est donc vidée aussitôt, sinon un instantané pris au `Commit()` serait incomplet.
2. **Pas de retour arrière.** Un crash pendant l'écriture laisse un dossier local à moitié écrit. La dernière version validée sert alors de secours.
3. **Profils.** L'identifiant d'utilisateur est créé au hasard sur chaque PC. Sur un PC neuf, il faut relier le profil local au profil du cloud, sinon aucune sauvegarde n'est retrouvée.
4. **Types.** On synchronise `Account` et `Device` de l'espace `User`. On exclut `Cache`, `Temporary`, `System` et BCAT, qui ne contiennent pas de progression.

## Principe

Une sauvegarde est une suite de **versions immuables**, comme des commits Git.

- Une version contient la liste des fichiers (chemin, taille, SHA-256), son ou ses parents, l'appareil et un numéro d'ordre. Son identifiant est l'empreinte de ce contenu.
- « Plus récent » veut dire « descend de », jamais « a une heure plus grande ». L'heure est seulement affichée.
- Deux versions dont aucune ne descend de l'autre forment un **conflit**. Les deux sont gardées et l'utilisateur choisit. Son choix crée une version qui a les deux pour parents.
- On n'écrase jamais. Seule la **rétention** supprime, voir plus bas : ni une sauvegarde locale vide, ni une corruption n'efface une version du cloud.
- Une sauvegarde locale vide ou disparue ne crée pas de version : rien n'est propagé, et la restauration est proposée.

## Composants

| Composant | Rôle |
| --- | --- |
| `Snapshot` | Lit un dossier et en fait une version cohérente. |
| `VersionStore` | Garde blocs et versions sur disque, contrôle les empreintes, écrit de façon atomique. |
| `Compare` (`version.h`) | Compare deux versions : identique, en avance, en retard, divergente. |
| `CompareProgress` (`version.h`) | Même comparaison, qui reconnaît aussi une sauvegarde enregistrée séparément par plusieurs PC. |
| `Restorer` | Remplace un dossier de sauvegarde, avec reprise après coupure. |
| `CloudTransfer` | Envoie et récupère les versions. La file d'attente est l'ensemble des versions sans reçu, donc elle survit à une panne. |
| `CloudCleaner` | Archive puis supprime les anciennes versions du cloud. Seul endroit qui supprime. |
| `SharedLimits` | Réglages communs à tous les PC du dossier, gardés aussi en local. |
| `CloudProvider` | Interface : envoyer, lire, lister, mesurer, retirer un exemplaire précis. Un service = une classe. |
| `SyncManager` | Coordonne, et expose l'état à l'interface graphique. |

Le code va dans `src/cloud_sync/`, bibliothèque séparée qui ne dépend d'aucune partie d'Eden. Les fichiers d'Eden ne reçoivent que de courts appels.

### Rangement dans le cloud

| Chemin dans le dossier Eden | Contenu |
| --- | --- |
| `eden-cloud-sync.txt` | Identifiant du dossier, format, clé chiffrée si le chiffrement est choisi |
| `blobs/<empreinte>` | Contenu d'un fichier de sauvegarde |
| `saves/<sauvegarde>/<empreinte>` | Une version |
| `saves/<sauvegarde>/pack-<empreinte>` | Archive d'historique : description des versions supprimées, sans leurs fichiers |
| `settings/<numéro>-<appareil>` | Réglages communs : rétention, quota, rappel, blocage. Le plus grand numéro fait foi |
| `keys/<sauvegarde>` | Liste des sauvegardes. Nécessaire car les noms chiffrés de `saves/` ne se déchiffrent pas |
| `profiles/<identifiant>` | Nom d'un profil, pour le relier au profil local d'un autre PC |

Une sauvegarde se nomme `<profil du cloud>-<jeu>`, ou `device-<jeu>` si elle est commune à tous les profils.

Sur le PC, `cloud_sync/store/directories/` retient quelle version de quelle sauvegarde chaque dossier contenait. Ce qui suit dans ce dossier en descend. Si le dossier contenait autre chose (autre profil, autre emplacement dans les réglages, dossier vide au lancement), sa progression est séparée : l'utilisateur choisit.

### Rétention

Décision du propriétaire du 31 décembre 2026 : 10 versions par sauvegarde, nombre modifiable, sans confirmation. Toujours gardées : les versions que rien ne remplace (version actuelle, versions en conflit) et, sur chaque PC, celle que contient le dossier de sauvegarde.

**Pourquoi des archives.** Comparer deux PC demande toute l'ascendance. Supprimer la description d'une version ferait passer un vieux PC pour un conflit. Les descriptions, environ 500 octets chacune, sont donc regroupées dans des archives. Un nouveau PC lit une archive au lieu de milliers de fichiers.

**Ordre d'une suppression dans le cloud**

1. Relevé complet du dossier. Les versions au-delà de la limite sont inscrites dans une archive, relue pour contrôle. Une version archivée n'est plus jamais proposée : c'est définitif. Une archive ne vaut que pour une version qu'une autre connue remplace, et pour son dossier cloud. Les réglages communs sont relus juste avant.
2. Au moins 10 minutes plus tard, nouveau relevé. Les fichiers qui ne servent plus qu'à des versions archivées, et dont l'exemplaire est le même qu'au premier relevé, sont supprimés.

**Pourquoi c'est sûr à plusieurs.** Un PC qui envoie ne réutilise un fichier déjà présent que si une version non archivée s'en sert, d'après une liste de moins d'une minute. Une version que ce PC doit encore envoyer ne compte pas : elle est peut-être incomplète. Sinon il le renvoie (`Renew`), ce qui crée un nouvel exemplaire que la suppression ne vise pas. Si plus de 5 minutes séparent cette liste de la publication (réseau lent, mise en veille), l'envoi n'est pas confirmé : au moins 4 minutes plus tard, le PC contrôle que les fichiers sont là et renvoie ceux qui manquent. Une suppression ne démarre jamais plus de 2 minutes après le début de son relevé. Ces durées sont dans `safety_clock.h`. Les durées sont mesurées par chaque PC avec son chronomètre, jamais avec l'heure.

**Suspension.** Aucune suppression si une version ou une archive est illisible, si une archive nomme une version que rien ne remplace, si une sauvegarde du cloud est inconnue ou n'a plus aucune version visible, si une version reçue par le cloud n'y est plus montrée, ou si les derniers réglages communs sont illisibles. Aucune pour une sauvegarde dont la dernière version a perdu un fichier : les plus anciennes sont alors tout ce qui reste. La fenêtre l'affiche, comme un service trop lent ou une version illisible sur le PC. Un fichier qu'aucune version connue n'explique n'est jamais supprimé, ni un fichier dont a besoin une version non archivée connue de ce PC, même s'il n'en a que la description, quoi que montre le cloud : personne ne pourra peut-être le renvoyer. Une sauvegarde annoncée sans version peut être un premier envoi en cours : nouvel essai, et message seulement après 10 minutes.

**Sur le PC.** La même limite s'applique, y compris aux versions non envoyées. Leur description est envoyée dans une archive, pour que l'ascendance reste complète. Seul ce compte supprime sur le PC, jamais une archive venue du cloud. La version en cours de restauration est gardée.

**Réglages communs.** Un PC n'envoie que ce que l'utilisateur a modifié, fusionné avec le dernier choix des autres ; les réglages du quota vont ensemble. Chaque envoi est noté avant de partir : si sa réponse se perd et que l'utilisateur change d'avis, ce PC reconnaît son propre envoi et le dernier choix gagne. Tant que l'envoi ne peut pas être noté sur le disque, il n'a pas lieu : sans trace, il reviendrait comme un nouveau choix après une relance. Les sauvegardes partent quand même, mais aucun nettoyage du cloud n'a lieu tant qu'un choix n'est pas envoyé. Jamais de retour à un numéro inférieur. Dans un dossier neuf, la limite précédente du PC s'applique jusqu'au premier choix.

### Quota

La place est la somme des tailles relevées dans le dossier Eden, tous PC et tous jeux confondus. Quota désactivé par défaut ; à l'activation : 10 Go, rappel à 80 %, blocage de l'envoi. Tant que l'envoi est bloqué, les versions restent en attente sur le PC. 1 Go = 1 000 Mo, comme chez les services.

### Interface

`src/yuzu/cloud_sync/` : menu « Outils », état dans la barre du bas, fenêtres de connexion, de choix au lancement et d'historique. Traduction française à part (`translations/`), car `dist/languages` est généré par Eden.

Barre du bas : « Cloud : Non connecté », en jaune et sans gras, si la connexion est absente ou refusée dès le départ (demande du propriétaire). « Action requise », en rouge, reste réservé aux problèmes d'une connexion qui a fonctionné. Rien n'est affiché si la fonction est désactivée.

Réglages dans la fenêtre de synchronisation (`StorageSettings`, repris dans `QuotaDialog`). Après la connexion, ou une fois au lancement si le dossier n'a pas de réglages, Eden demande s'il faut un quota ; « Non » est enregistré, annuler repose la question au lancement suivant. Rappel et dépassement : un message par niveau et par session, à nouveau si les réglages changent, jamais pendant un jeu. Barre du bas : place utilisée, jaune au rappel, rouge au dépassement.

À la première connexion, toutes les sauvegardes du PC sont enregistrées et envoyées, sans attendre que chaque jeu soit lancé.

## Cycle de vie

**Pendant le jeu**

1. Chaque modification (écriture, création, suppression, renommage, taille) augmente un compteur propre à la sauvegarde.
2. `Commit()` note le compteur et réveille le fil d'arrière-plan. Le jeu continue aussitôt.
3. Le fil copie le dossier. Si le compteur a changé pendant la copie, elle est jetée et refaite.
4. Si le jeu écrit sans arrêt, la copie échoue plusieurs fois. Le `Commit()` suivant la fait alors lui-même, une fois : c'est le seul cas où le jeu attend, et la durée est mesurée.
5. La version est enregistrée sur disque, puis envoyée. L'envoi écrit les blocs d'abord et la version en dernier : une version visible dans le cloud est toujours complète.

**Jeu qui ne valide pas.** Après 5 secondes sans écriture, et toujours à l'arrêt, un instantané est pris. Il est marqué « sans validation du jeu ».

**File d'attente.** Elle n'est pas un fichier à part : ce sont les versions locales sans accusé de réception. Rien ne peut donc se désynchroniser. Chaque envoi peut être répété sans risque.

**Au lancement d'un jeu**, avant que le jeu ouvre sa sauvegarde :

| État local | Cloud | Action |
| --- | --- | --- |
| Identique à la dernière version connue | En avance | L'utilisateur choisit ; téléchargement de la version locale proposé avant remplacement |
| Modifié hors suivi | Inchangé | Nouvelle version locale, puis envoi |
| Modifié hors suivi | En avance | Conflit : l'utilisateur choisit |
| Absent ou vide | Présent | Restauration proposée |
| Peu importe | Injoignable | Avertissement, puis jeu possible hors ligne |

**Remplacement d'un dossier.** Seulement après accord de l'utilisateur. Nouveau dossier préparé et vérifié à côté, puis deux renommages notés dans un journal. L'ancien dossier est retiré une fois le nouveau vérifié en place ; aucune copie de sécurité n'est gardée. Au démarrage suivant, un journal incomplet est terminé ou annulé. Aucun remplacement pendant que le jeu tourne.

**Deux Eden ouverts sur le même dossier** : un verrou sur le stockage local ; le second n'a pas la synchronisation et l'affiche.

## Sécurité

- Chiffrement facultatif sur le PC avant envoi : AES-256-GCM, clé dérivée d'une phrase de passe (scrypt). Le service ne voit ni contenu, ni nom de jeu, ni nom de fichier. Il voit le nombre et la taille des objets.
- **Contrepartie : sans la phrase de passe, les sauvegardes du cloud sont perdues.** Eden demande de la noter à l'activation et vérifie la saisie.
- Transport en HTTPS, certificat vérifié. Identifiants dans le coffre du système (DPAPI sous Windows), jamais dans le fichier de configuration ni les logs.
- Toute donnée reçue est non fiable : tailles bornées, chemins relatifs vérifiés, empreinte contrôlée avant usage.

## Installation sur tous les PC Windows

But : un seul fichier à télécharger et à ouvrir, sans rien compiler ni configurer.

| Sujet | Constat dans Eden | Proposition |
| --- | --- | --- |
| PC visés | Windows 10 et 11, 64 bits Intel ou AMD. Windows ARM est « très expérimental ». Il n'existe pas de version 32 bits. | Windows 11, x64, selon la décision du propriétaire. |
| Processeur | Le code exige SSE4.1. Un réglage permet d'optimiser pour un seul modèle de processeur. | Aucun modèle visé (`custom` sans option, équivalent à `generic`), jamais `native`. |
| Installateur | Script NSIS présent (`dist/installer.nsi`), installation par utilisateur, sans droits d'administrateur. | `scripts/creer_installateur.py` et `scripts/installateur.nsi`. |
| Bibliothèques Microsoft | Visual C++ Redistributable à installer à la main. | Placées à côté d'`eden.exe` : aucun droit d'administrateur demandé. |
| Cohabitation | Même nom, même dossier et mêmes clés de registre que l'Eden officiel : l'un remplacerait l'autre. | Nom et dossier de programme distincts. |
| Données | Tous les Eden utilisent le même dossier de données. | Décision du propriétaire, voir plus bas. |
| Mises à jour | La vérification pointe vers les versions officielles, qui n'ont pas Cloud Sync. Elle est coupée par défaut. | La laisser coupée. Mise à jour en relançant le nouvel installateur. |
| Signature | Sans certificat payant, Windows peut afficher un avertissement au premier lancement. | L'accepter au départ et l'expliquer. |

L'installateur sera essayé sur un Windows sans outil de développement avant toute livraison. Une carte graphique et un pilote compatibles restent nécessaires, comme pour Eden.

## Services cloud possibles

Prix relevés le 30 décembre 2026. Une sauvegarde pèse le plus souvent de quelques Ko à quelques dizaines de Mo, donc 10 Go suffisent en général.

| | Backblaze B2 | Cloudflare R2 | Google Drive |
| --- | --- | --- | --- |
| Gratuit | 10 Go | 10 Go | 15 Go, partagés avec Gmail et Photos |
| Au-delà | 6,95 $/To/mois | 0,015 $/Go/mois (0,0185 $ pour les abonnements pris dès 2027) | Abonnement Google |
| Protection contre l'effacement | Forte : versions verrouillables, clé sans droit de suppression | Bonne : verrou du dossier, retirable depuis le compte | Faible : l'application peut effacer ses fichiers |
| Mise en place | Compte, espace de stockage, clé à coller | Compte, abonnement R2 à activer, clé à coller | Connexion Google, mais projet Google Cloud à créer et à publier |
| Risque principal | Service peu connu du grand public | Pas de versions natives | Accès expirant tous les 7 jours tant que le projet n'est pas publié |

**Recommandation : Backblaze B2.** C'est le seul des trois où même un PC piraté ou un défaut d'Eden ne peut pas détruire les versions verrouillées. Il utilise le protocole S3, comme R2 et de nombreux autres services, y compris auto-hébergés : le même code permettra d'en changer.

À vérifier à la création du compte, car la documentation consultée ne le dit pas : carte bancaire demandée ou non, choix de la région européenne.

Sources : [tarifs B2](https://www.backblaze.com/cloud-storage/pricing), [droits des clés B2](https://www.backblaze.com/docs/cloud-storage-application-key-capabilities), [verrouillage B2](https://www.backblaze.com/docs/cloud-storage-object-lock), [tarifs R2](https://developers.cloudflare.com/r2/pricing/), [verrous R2](https://developers.cloudflare.com/r2/buckets/bucket-locks/), [API S3 de R2](https://developers.cloudflare.com/r2/api/s3/api/), [accès Google Drive](https://developers.google.com/workspace/drive/api/guides/api-specific-auth), [expiration Google](https://developers.google.com/identity/protocols/oauth2), [quota Google](https://support.google.com/drive/answer/9312312).

## Comparaison avec Syncthing

Eden documente déjà [Syncthing](../docs/user/SyncthingGuide.md). Il est gratuit, sans compte, fonctionne avec tous les jeux et garde les données chez soi. Pour quelqu'un qui a deux PC souvent allumés, il peut suffire.

| | Syncthing | Cloud Sync |
| --- | --- | --- |
| Copie si le seul PC allumé est détruit | Non, il faut un second appareil | Oui |
| Moment de l'envoi | Dès qu'un fichier change, même au milieu d'une écriture | Après validation par le jeu |
| Suppression locale | Propagée aux autres appareils | Jamais propagée |
| Conflit | Fichier par fichier, à trier à la main | Sauvegarde entière, choix dans Eden |
| Récupération avant de jouer | Non garantie | Contrôlée au lancement |

## Limites

- Ce qui n'est pas encore envoyé quand le PC meurt est perdu. L'interface affiche les envois en attente et le délai mesuré.
- Un jeu qui enregistre une progression déjà corrompue crée une version corrompue. Les versions précédentes restent disponibles.
- Un jeu lancé depuis le menu de la console n'est pas comparé au cloud avant l'ouverture. Sa progression est envoyée ; une divergence devient un conflit au lancement suivant.
- Première cible : l'application de bureau sous Windows. Ailleurs, la fonction reste désactivée.

## Décisions du propriétaire

Réponses du 30 décembre 2026, confirmées. En cas d'écart avec les parties plus haut, ce tableau prime.

| Sujet | Décision |
| --- | --- |
| Service cloud | Au choix de l'utilisateur. Backblaze B2, marqué « (recommandé) », et OneDrive. D'autres services plus tard |
| Connexion | Eden a sa propre connexion à chaque service. Il ne parle jamais à l'application OneDrive du PC, ni à celle d'un futur service |
| Dossier cloud | Un seul dossier Eden pour tous les jeux. À la connexion : reprendre un dossier Eden existant, ou en créer un en choisissant son emplacement |
| Chiffrement | Au choix de l'utilisateur, comme les sauvegardes WhatsApp |
| Données locales | Même dossier que l'Eden officiel, après mise à l'abri des sauvegardes du propriétaire |
| Cloud injoignable | Prévenir et laisser jouer |
| Cloud plus récent, sans conflit | L'utilisateur choisit. Avant remplacement, Eden propose de télécharger la sauvegarde la moins récente. S'il refuse, elle est remplacée sans copie de sécurité |
| Sauvegarde locale gardée alors que le cloud est plus récent | Eden propose de mettre le cloud à jour avec la version locale ; l'utilisateur accepte ou refuse. Dans les deux cas, l'ancienne version du cloud reste dans l'historique |
| Emplacement local | Inchangé : même dossier et même format que l'Eden officiel |
| Mises à jour d'Eden | `eden-main` suit Eden, puis est fusionnée dans `cloud-sync-dev` ; la fonction doit continuer de marcher |
| Diffusion | Le propriétaire pendant le développement, puis tous les PC Windows 11 pris en charge par Eden |

### OneDrive

- **Droits : décidé.** Emplacement libre, donc accès à tous les fichiers du OneDrive (`Files.ReadWrite`), annoncé clairement à la connexion. Le droit limité (`Files.ReadWrite.AppFolder`) impose un dossier dans « Applications » et ne vaut que pour les comptes personnels.
- **Inscription.** Eden doit être inscrit une fois auprès de Microsoft, dans un annuaire Entra. L'obtention d'un annuaire peut demander une carte bancaire (témoignages, non confirmé). Les utilisateurs n'ont rien à inscrire.
- **Vie privée du propriétaire.** Inscrire l'application avec un annuaire au nom neutre et sans adresse professionnelle ; vérifier l'écran de consentement avec un autre compte avant toute diffusion.
- **Effacement.** Eden n'efface rien, mais OneDrive n'a pas de verrou équivalent à B2. La corbeille d'un compte personnel garde les fichiers 30 jours.

Sources : [droits OneDrive](https://learn.microsoft.com/en-us/onedrive/developer/rest-api/concepts/permissions_reference?view=odsp-graph-online), [dossier d'application](https://learn.microsoft.com/en-us/onedrive/developer/rest-api/concepts/special-folders-appfolder?view=odsp-graph-online), [inscription](https://learn.microsoft.com/en-ca/entra/identity-platform/reference-breaking-changes), [corbeille](https://support.microsoft.com/en-us/onedrive/restore-your-onedrive-files).

## Ordre de réalisation

1. Instantané, stockage des versions, comparaison, restauration, avec tests.
2. File d'attente, faux service cloud, tests de panne.
3. Raccordement à Eden : `Commit()`, arrêt, lancement.
4. Chiffrement et service choisi.
5. Interface graphique.
6. Installateur Windows, essayé sur un poste vierge.
