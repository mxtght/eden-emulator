# Avancement

À lire avec `CLAUDE.md`, présent sur le poste seulement, pour reprendre le projet.

## Fait

- Environnement : règles, hooks, scripts de migration.
- Dépôt raccordé au fork : historique d'initialisation sauvegardé (`Artefact/archives/`, branche locale `archive/init`), commits reportés sur `cloud-sync-dev` avec l'adresse `noreply`.
- Étape 1 : garde-fous testés, branches publiées. Réorganisées ensuite : `eden-main`, `main`, `cloud-sync-dev`, `cloud-sync-test`.
- Étape 3 : [conception](conception-cloud-sync.md) et skill `eden-save-sync`.
- Outils de compilation : `scripts/outils.py`, `scripts/compiler.py`.
- Skills tiers copiés dans `.claude/skills/` : `systematic-debugging`, `test-driven-development`, `verification-before-completion`, `qt-cpp-review` ([détails](skills-tiers.md)).
- Étape 2 : [référence](reference/README.md). Eden sans modification compile entièrement, `eden.exe` compris, et tous ses tests passent.
- Étape 4 : conception validée par le propriétaire, application OneDrive inscrite.
- Étape 5 : stockage local, chiffrement facultatif, Backblaze B2, OneDrive, raccordement à Eden et fenêtres. Essayés dans `eden.exe` avec de fausses sauvegardes et un faux Backblaze ([journal](journal/2026-12-30_0710_essai-fenetres.md)).

## En cours

- Étape 5 terminée : première version candidate dans `cloud-sync-test` ([journal](journal/2026-12-30_2215_version-candidate.md)). Avant elle, vingt-six versions ont été refusées en relecture (`ff5b8864ec`, `99fb354152`, puis `41f9fe2818`, `992bae068d`, `8a0053ae8d` et `b62464ba91` pour les seuls hooks, enfin `1450491d4d`, `d076ff3af6`, `1ad26ee579`, `eac18b3de8`, `00263fadde`, `85e08c7d09`, `dffff88fb9`, `834fce5d4c`, `26bcde8469`, `19beafa74b`, `95f85d3289`, `965d6b17c7`, `6807cb97a8`, `6b3e7ba614`, `27de80af77`, `98a1cac7db`, `f1508be8b1`, `857674ddc7`, `3e81604ead` et `43be68aab4`) ; les défauts sont corrigés avec un test chacun, sauf ceux des fenêtres, essayés à la main, et le lien vers un autre disque, non essayé ([journal](journal/2026-12-30_0744_corrections-premiere-relecture.md)). La validation recommence depuis le début.
- Distribution : installateur abandonné à la demande du propriétaire. Remplacé par des zips identiques à ceux d'Eden, stable et nightly, pour Windows amd64 v3 ([décision](journal/2026-12-30_2310_distribution-comme-eden.md)). Les zips restent en local, seul le code est publié. Nightly prête : `scripts/creer_zip.py nightly`, zip essayé sur un Windows 11 neuf ([journal](journal/2026-12-30_2305_zip-nightly.md)). Relues, validées et corrigées : [corrections pour MinGW](journal/2026-12-30_2351_chemins-mingw.md), [puis de la reprise](journal/2026-12-31_0110_reprise-partie-neuve.md). Zip à essayer : `8920a37afc`. Zip `e27c4bb38c` remplacé : [Backblaze inutilisable](journal/2026-12-31_0102_backblaze-ouverture-bucket.md). Restent : essais avec le propriétaire, portage sur `v0.2.1`, zip stable.
- Rétention (10 versions par sauvegarde), quota, rappel et place utilisée, validés par le propriétaire le 31 décembre ([demande](journal/2026-12-31_1745_retention-quota-decision.md)). Développés et essayés : [moteur](journal/2026-12-31_1925_raccordement-retention-quota.md), [vrai Backblaze](journal/2026-12-31_1935_essai-reel-nettoyage.md), [fenêtres](journal/2026-12-31_1920_interface-retention-quota.md), sur la branche locale `agent/relecture-3`. Premières relectures refusées, défauts [corrigés](journal/2026-12-31_2010_relectures-retention-quota.md). Restent : nouvelles relectures, validation officielle, publication sur `cloud-sync-dev`, nouveau zip. Relectures positives et validation officielle réussie sur `f5c6e74c9c` ([journal](journal/2026-12-31_2225_retention-validee.md)). Zip nightly à essayer par le propriétaire.
- « Cloud : Non connecté », taille de OneDrive et essais sur le vrai OneDrive du propriétaire : validés, zip `4a29c28404` livré ([journal](journal/2027-01-01_0118_validation-non-connecte.md)). À suivre : essais du propriétaire, puis version candidate.

## À faire

- Essais réels : Backblaze réussi avec le moteur seul, sans et avec chiffrement ([journal](journal/2026-12-30_1540_relecture-834fce5d4c.md)). OneDrive réussi aussi, avec chiffrement ([journal](journal/2026-12-30_1605_onedrive-et-fenetres.md)). Restent, avec le propriétaire : un vrai jeu qui sauvegarde pendant la partie ; l'écran de connexion Microsoft vu depuis un autre compte.
- Prévenir le propriétaire quand la clé et le bucket d'essai ne servent plus : il les supprimera lui-même.
- Corriger `qt_review_lint.py --diff` sous Windows, avec un test, ou garder la commande de remplacement.
- Backblaze : étudier un second essai automatique après une erreur passagère du service, surtout au lancement d'un jeu ([constat](journal/2027-01-01_0048_mesure-et-connexion.md)).
- Étape 6 : essais réels avec le propriétaire, puis validation et fusion vers `main`.
- Prochain lot d'outillage : liste à la fin du [journal de la version candidate](journal/2026-12-30_2215_version-candidate.md).

## Limites connues

- Un test d'Eden (`CoreTiming`) se fige parfois, aussi sans nos modifications ([preuve](journal/2026-12-30_2145_test-eden-fige.md)). La validation échoue alors en nommant le test. La relancer seulement si `CoreTiming` est le seul échec du rapport ; tout autre échec ou blocage doit être étudié. Décision du propriétaire : ne pas corriger, pour ne pas modifier le comportement d'origine d'Eden.
- `clangd` trouve les définitions dans le code d'Eden, mais les références seulement dans le même fichier, et signale de fausses erreurs sur les modules C++ : confirmer avec une recherche de texte.
- Un fichier perdu par le service après avoir été accepté, alors que la description de la version y est, n'est pas détecté avant une restauration. Partagé par plusieurs versions, il les rend toutes incomplètes dans le cloud. La copie locale reste intacte.
- Un objet déjà présent mais abîmé dans le cloud n'est pas remplacé par un nouvel envoi. Son contenu est contrôlé à la restauration, qui le refuse.
- Deux Eden ouverts sur les mêmes sauvegardes : risqué pendant une restauration.
- Un jeu lancé depuis le menu HOME émulé n'est pas comparé au cloud avant son ouverture. Une partie neuve y est quand même séparée de l'ancienne : la question est posée au lancement suivant.
- Si une sauvegarde disparaît puis qu'une partie neuve est jouée alors que Cloud Sync est arrêté, Eden ne peut pas le savoir : la partie neuve est prise pour la suite. L'ancienne reste dans l'historique.
- Une sauvegarde de compte sans utilisateur et une sauvegarde de console du même jeu ont le même nom dans le cloud. Eden les range aussi dans le même dossier, sauf si un autre outil a créé les deux.
- Deux profils ou deux programmes dont les sauvegardes sont dans le même dossier : la question peut revenir à chaque partie.
- Rétention : l'historique montre aussitôt 10 versions, mais la place du cloud n'est libérée qu'environ 10 minutes plus tard, Eden ouvert.
- Dossier non chiffré : quelqu'un qui peut y écrire peut fabriquer de fausses versions et de faux réglages, et ainsi faire vider le cloud, version actuelle comprise. Les sauvegardes du PC ne sont pas touchées. Le chiffrement évite ce risque.
- Réglage le plus récent caché par le service : un PC qui ne l'a jamais vu applique le précédent.
- Version cachée par le service pendant plus de 10 minutes : un PC qui ne l'a jamais vue dans le cloud ne peut pas le savoir, et peut supprimer un fichier qu'elle partage avec une ancienne version.
- Version cachée durablement par le service : le PC qui la possède la renvoie à chaque relevé, et la place utilisée augmente.
- Fichier de réglages impossible à écrire : le réglage choisi n'est pas envoyé et le nettoyage est suspendu, avec un message. Si Eden est relancé hors ligne dans cet état, l'ancienne limite s'applique sur le PC, y compris aux versions non envoyées.
- OneDrive n'actualise la taille d'un dossier qu'après 40 secondes à 5 minutes. Eden compte ses propres envois et suppressions, mesure au plus toutes les 10 minutes et garde la plus grande valeur, puis affiche la taille exacte 10 minutes après son dernier changement. Ce qu'un autre PC ajoute ou supprime peut donc apparaître avec environ 15 minutes de retard, et seulement à l'activité suivante si Eden est au repos. Près du quota, l'envoi peut rester suspendu environ 10 minutes après que de la place a été libérée ; les versions restent en attente sur le PC.
- Réglage choisi hors ligne : envoyé plus tard, il l'emporte sur le même réglage changé entre-temps sur un autre PC, et peut réduire le nombre de versions.
- Description d'une version abîmée sur un PC et absente du cloud : ce PC ne nettoie plus le cloud, et l'indique. Les autres PC continuent.
- Réglages changés sur deux PC à une seconde d'écart : un seul des deux choix est gardé. Un envoi de réglages resté en route puis arrivé après un choix égal fait sur un autre PC peut aussi reprendre le dessus.
- Réglages falsifiés avec le numéro maximal : les suppressions restent arrêtées, « Appliquer » n'y change rien. Aucune perte.
- Dossier neuf : tant que personne n'a répondu à la question du quota, un nouveau PC applique 10 versions, même si un autre en garde davantage.
- Première sauvegarde d'un jeu interrompue juste après son annonce dans le cloud : les suppressions attendent que ce PC termine son envoi.
- OneDrive : au-delà de 2 minutes de relevé (plus de 100 sauvegardes environ), les anciennes versions restent dans le cloud. La fenêtre l'indique.
- Tous les PC doivent utiliser une version d'Eden avec la rétention : la `8920a37afc` prendrait les archives pour des versions abîmées.
- « Garder cette version » crée d'abord la nouvelle version, puis remplace la sauvegarde : si le remplacement échoue, la version reste dans l'historique, part aussi vers les autres PC, et le choix est proposé à nouveau.
- Si le dossier de données d'Eden est remplacé à la main par une ancienne copie, ses sauvegardes sont prises pour les plus récentes. Les versions précédentes restent dans l'historique.
- Quelqu'un qui entre dans le compte cloud peut y ajouter des versions et remplir le disque du PC : 16 Mio par version et 2 Gio par fichier, sans limite de nombre. « Passer » arrête le téléchargement.
- Environ 10 000 versions en conflit pour un même jeu : environ une minute de comparaison au pire à chaque lancement, que « Passer » n'interrompt pas. 3 000 versions : environ une seconde.
- Une ancienne copie remise à la main dans le dossier de sauvegarde, puis jouée avant toute comparaison avec le cloud : une question est posée une fois, même si l'une des deux semble dépassée.
- Un bucket Backblaze rendu public après la connexion n'est pas détecté.
- Une sauvegarde partagée avec un autre émulateur par un lien est remplacée à travers le lien : les deux émulateurs voient la nouvelle. Si le lien mène à un autre disque, Eden refuse et l'explique.
- Eden fermé de force pendant une partie lancée sans synchro : la progression est retrouvée à la prochaine ouverture, pas avant.
- Journal de restauration abîmé par le disque alors que des fichiers sont mis de côté : rien n'est effacé, mais la synchronisation de cette sauvegarde reste arrêtée et redémarrer Eden ne suffit pas.

## Blocages

Aucun. À savoir :

- Bug d'Eden : plantage au lancement d'un jeu si son cache graphique vient d'une nightly du 9 novembre au 25 décembre. Contournement confirmé : renommer le dossier du jeu dans `cache/shader/` ([journal](journal/2026-12-31_0155_plantage-cache-graphique.md)).
- Essai réel : 24 sauvegardes d'une longue partie envoyées en 1,8 à 4,0 s, aucune en attente. Arrêt brutal d'Eden (`abort()`) plus de quatre heures après la dernière sauvegarde, cause inconnue, aucune version perdue ([journal](journal/2026-12-31_1445_essai-partie-reelle.md)). Essais à reprendre à l'étape 4 (sans Internet).
