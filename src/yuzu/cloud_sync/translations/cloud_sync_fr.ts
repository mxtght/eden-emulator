<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="fr_FR" sourcelanguage="en_US">
<context>
    <name>CloudSyncUi::CloudSyncDialog</name>
    <message>
        <source>Connect...</source>
        <translation>Se connecter...</translation>
    </message>
    <message>
        <source>Send Now</source>
        <translation>Envoyer maintenant</translation>
    </message>
    <message>
        <source>Saves and History...</source>
        <translation>Sauvegardes et historique...</translation>
    </message>
    <message>
        <source>Disconnect...</source>
        <translation>Se déconnecter...</translation>
    </message>
    <message>
        <source>Cloud Save Sync</source>
        <translation>Synchronisation des sauvegardes</translation>
    </message>
    <message>
        <source>Sends your saves to your own cloud storage as soon as a game saves, so that nothing is lost with this computer.</source>
        <translation>Envoie les sauvegardes dans un espace cloud personnel dès qu'un jeu sauvegarde, pour ne rien perdre si cet ordinateur tombe en panne.</translation>
    </message>
    <message>
        <source>Stop synchronizing on this computer?

Your saves stay on this computer, and the cloud keeps what it has. Eden forgets your access.</source>
        <translation>Arrêter la synchronisation sur cet ordinateur ?

Les sauvegardes restent sur cet ordinateur et le cloud garde ce qu'il a. Eden oublie l'accès au cloud.</translation>
    </message>
    <message>
        <source>Stop the game first.</source>
        <translation>Arrêter d'abord le jeu.</translation>
    </message>
    <message>
        <source>Service: %1</source>
        <translation>Service : %1</translation>
    </message>
    <message>
        <source>Folder: %1</source>
        <translation>Dossier : %1</translation>
    </message>
    <message>
        <source>Encryption: on</source>
        <translation>Chiffrement : activé</translation>
    </message>
    <message>
        <source>Encryption: off</source>
        <translation>Chiffrement : désactivé</translation>
    </message>
    <message>
        <source>Last successful upload: %1</source>
        <translation>Dernier envoi réussi : %1</translation>
    </message>
    <message>
        <source>none since Eden was opened</source>
        <translation>aucun depuis l'ouverture d'Eden</translation>
    </message>
    <message>
        <source>Time it took after the game saved: %1 s</source>
        <translation>Délai après la sauvegarde du jeu : %1 s</translation>
    </message>
    <message>
        <source>Versions not sent yet: %1</source>
        <translation>Versions pas encore envoyées : %1</translation>
    </message>
</context>
<context>
    <name>CloudSyncUi::ConnectDialog</name>
    <message>
        <source>Back</source>
        <translation>Retour</translation>
    </message>
    <message>
        <source>Next</source>
        <translation>Suivant</translation>
    </message>
    <message>
        <source>Connect to the Cloud</source>
        <translation>Se connecter au cloud</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Annuler</translation>
    </message>
    <message>
        <source>&lt;h3&gt;Where should your saves be kept?&lt;/h3&gt;Eden connects by itself to the service you choose. It does not need any other program, and does not talk to them.</source>
        <translation>&lt;h3&gt;Où garder les sauvegardes ?&lt;/h3&gt;Eden se connecte lui-même au service choisi. Il n'a besoin d'aucun autre programme et ne communique pas avec eux.</translation>
    </message>
    <message>
        <source>Backblaze B2 (recommended)</source>
        <translation>Backblaze B2 (recommandé)</translation>
    </message>
    <message>
        <source>OneDrive</source>
        <translation>OneDrive</translation>
    </message>
    <message>
        <source>Made for backups. You create an account and an access key limited to one bucket.</source>
        <translation>Conçu pour les sauvegardes. Nécessite un compte et une clé d'accès limitée à un seul espace (« bucket »).</translation>
    </message>
    <message>
        <source>Simpler if you already have a Microsoft account. Only personal accounts work. Microsoft will give Eden access to all of your OneDrive: Eden only uses the folder you choose.</source>
        <translation>Plus simple avec un compte Microsoft existant. Seuls les comptes personnels fonctionnent. Microsoft donnera à Eden accès à tout le OneDrive : Eden n'utilise que le dossier choisi.</translation>
    </message>
    <message>
        <source>&lt;h3&gt;Backblaze B2 key&lt;/h3&gt;&lt;ol&gt;&lt;li&gt;Open &lt;a href="https://secure.backblaze.com/b2_buckets.htm"&gt;your buckets&lt;/a&gt; and create a &lt;b&gt;private&lt;/b&gt; one.&lt;/li&gt;&lt;li&gt;Open &lt;a href="https://secure.backblaze.com/app_keys.htm"&gt;Application Keys&lt;/a&gt; and add a key with access to this bucket only, &lt;b&gt;Read and Write&lt;/b&gt;, with &lt;b&gt;Allow List All Bucket Names&lt;/b&gt; checked.&lt;/li&gt;&lt;li&gt;Copy both values here. Backblaze shows the key only once.&lt;/li&gt;&lt;/ol&gt;</source>
        <translation>&lt;h3&gt;Clé Backblaze B2&lt;/h3&gt;&lt;ol&gt;&lt;li&gt;Ouvrir &lt;a href="https://secure.backblaze.com/b2_buckets.htm"&gt;la page des buckets&lt;/a&gt; et en créer un &lt;b&gt;privé&lt;/b&gt;.&lt;/li&gt;&lt;li&gt;Ouvrir &lt;a href="https://secure.backblaze.com/app_keys.htm"&gt;Application Keys&lt;/a&gt; et ajouter une clé limitée à ce bucket, en &lt;b&gt;Read and Write&lt;/b&gt;, avec &lt;b&gt;Allow List All Bucket Names&lt;/b&gt; coché.&lt;/li&gt;&lt;li&gt;Copier les deux valeurs ici. Backblaze n'affiche la clé qu'une seule fois.&lt;/li&gt;&lt;/ol&gt;</translation>
    </message>
    <message>
        <source>keyID:</source>
        <translation>keyID :</translation>
    </message>
    <message>
        <source>applicationKey:</source>
        <translation>applicationKey :</translation>
    </message>
    <message>
        <source>Eden stores them encrypted: only your Windows account can read them.</source>
        <translation>Eden les enregistre chiffrées : seul le compte Windows actuel peut les lire.</translation>
    </message>
    <message>
        <source>&lt;h3&gt;Sign in to OneDrive&lt;/h3&gt;Your browser will open the page of Microsoft. Your password is typed there: Eden never sees it.&lt;br&gt;&lt;br&gt;You can take this access back at any time from &lt;a href="https://account.live.com/consent/Manage"&gt;your Microsoft account&lt;/a&gt;.</source>
        <translation>&lt;h3&gt;Connexion à OneDrive&lt;/h3&gt;La page de Microsoft va s'ouvrir dans le navigateur. Le mot de passe se tape sur cette page : Eden ne le voit jamais.&lt;br&gt;&lt;br&gt;Cet accès peut être retiré à tout moment depuis &lt;a href="https://account.live.com/consent/Manage"&gt;le compte Microsoft&lt;/a&gt;.</translation>
    </message>
    <message>
        <source>&lt;h3&gt;Eden folder&lt;/h3&gt;A single folder holds the saves of all your games. If you already use Cloud Save Sync, select its folder. Otherwise, go where you want it and create it.</source>
        <translation>&lt;h3&gt;Dossier Eden&lt;/h3&gt;Un seul dossier contient les sauvegardes de tous les jeux. Si la synchronisation est déjà utilisée ailleurs, sélectionner son dossier. Sinon, aller à l'endroit voulu et le créer.</translation>
    </message>
    <message>
        <source>Parent Folder</source>
        <translation>Dossier parent</translation>
    </message>
    <message>
        <source>Use the Selected Eden Folder</source>
        <translation>Utiliser le dossier Eden sélectionné</translation>
    </message>
    <message>
        <source>Create an Eden Folder Here...</source>
        <translation>Créer un dossier Eden ici...</translation>
    </message>
    <message>
        <source>Double-click a folder to open it.</source>
        <translation>Double-cliquer sur un dossier pour l'ouvrir.</translation>
    </message>
    <message>
        <source>Encrypt my saves before sending them</source>
        <translation>Chiffrer mes sauvegardes avant l'envoi</translation>
    </message>
    <message>
        <source>I wrote this password down in a safe place</source>
        <translation>J'ai noté ce mot de passe dans un endroit sûr</translation>
    </message>
    <message>
        <source>Password:</source>
        <translation>Mot de passe :</translation>
    </message>
    <message>
        <source>Password again:</source>
        <translation>Mot de passe, à nouveau :</translation>
    </message>
    <message>
        <source>Start Synchronizing</source>
        <translation>Démarrer la synchronisation</translation>
    </message>
    <message>
        <source>Open My Browser</source>
        <translation>Ouvrir mon navigateur</translation>
    </message>
    <message>
        <source>&lt;h3&gt;Encryption&lt;/h3&gt;Encrypted saves cannot be read by anyone else, not even by the cloud service.&lt;br&gt;&lt;br&gt;&lt;b&gt;If you lose this password, the saves kept in the cloud are lost too.&lt;/b&gt; Nobody can recover it. The saves on this computer are never encrypted.</source>
        <translation>&lt;h3&gt;Chiffrement&lt;/h3&gt;Personne d'autre ne peut lire des sauvegardes chiffrées, pas même le service cloud.&lt;br&gt;&lt;br&gt;&lt;b&gt;Si ce mot de passe est perdu, les sauvegardes du cloud sont perdues aussi.&lt;/b&gt; Personne ne peut le retrouver. Les sauvegardes de cet ordinateur ne sont jamais chiffrées.</translation>
    </message>
    <message>
        <source>&lt;h3&gt;Protected folder&lt;/h3&gt;Enter the password chosen when this Eden folder was created.</source>
        <translation>&lt;h3&gt;Dossier protégé&lt;/h3&gt;Saisir le mot de passe choisi à la création de ce dossier Eden.</translation>
    </message>
    <message>
        <source>Both values are needed.</source>
        <translation>Les deux valeurs sont nécessaires.</translation>
    </message>
    <message>
        <source>Your browser could not be opened.</source>
        <translation>Le navigateur n'a pas pu être ouvert.</translation>
    </message>
    <message>
        <source>You can close this page and go back to Eden.</source>
        <translation>Cette page peut être fermée. La suite se passe dans Eden.</translation>
    </message>
    <message>
        <source>Waiting for you to sign in, in your browser...</source>
        <translation>En attente de la connexion dans le navigateur...</translation>
    </message>
    <message>
        <source>Microsoft did not give access to Eden.</source>
        <translation>Microsoft n'a pas donné accès à Eden.</translation>
    </message>
    <message>
        <source>Reading your folders...</source>
        <translation>Lecture des dossiers...</translation>
    </message>
    <message>
        <source>Backblaze refused this key. Check both values, and that the key gives the access described here.</source>
        <translation>Backblaze a refusé cette clé. Vérifier les deux valeurs, et que la clé donne bien l'accès décrit ici.</translation>
    </message>
    <message>
        <source>This key gives access to no private bucket. Anyone could read your saves in a public one.</source>
        <translation>Cette clé ne donne accès à aucun bucket privé. Dans un bucket public, n'importe qui pourrait lire les sauvegardes.</translation>
    </message>
    <message>
        <source>Opening the folder...</source>
        <translation>Ouverture du dossier...</translation>
    </message>
    <message>
        <source>This Eden folder is not encrypted: anyone who gets into your cloud account can read your saves. If you had chosen a password for it, someone changed it: do not go on.

Use it anyway?</source>
        <translation>Ce dossier Eden n'est pas chiffré : toute personne qui entre dans le compte cloud peut lire les sauvegardes. Si un mot de passe avait été choisi pour ce dossier, quelqu'un l'a modifié : ne pas continuer.

L'utiliser quand même ?</translation>
    </message>
    <message>
        <source>"%1" is not an Eden folder. Open it if you want to create one inside, or create one next to it.</source>
        <translation>« %1 » n'est pas un dossier Eden. L'ouvrir pour en créer un à l'intérieur, ou en créer un à côté.</translation>
    </message>
    <message>
        <source>Name of the new folder:</source>
        <translation>Nom du nouveau dossier :</translation>
    </message>
    <message>
        <source>Creating the folder...</source>
        <translation>Création du dossier...</translation>
    </message>
    <message>
        <source>Choose a password of at least %1 characters.</source>
        <translation>Choisir un mot de passe d'au moins %1 caractères.</translation>
    </message>
    <message>
        <source>The two passwords are different.</source>
        <translation>Les deux mots de passe sont différents.</translation>
    </message>
    <message>
        <source>Write the password down first: without it, the cloud saves are lost.</source>
        <translation>Noter d'abord le mot de passe : sans lui, les sauvegardes du cloud sont perdues.</translation>
    </message>
    <message>
        <source>Preparing the Eden folder...</source>
        <translation>Préparation du dossier Eden...</translation>
    </message>
</context>
<context>
    <name>CloudSyncUi::Controller</name>
    <message>
        <source>Cloud Save S&amp;ync...</source>
        <translation>S&amp;ynchronisation des sauvegardes...</translation>
    </message>
    <message>
        <source>Reading the saves of this computer...</source>
        <translation>Lecture des sauvegardes de cet ordinateur...</translation>
    </message>
    <message>
        <source>A save could not be read to be sent. Eden will try again: %1</source>
        <translation>Une sauvegarde n'a pas pu être lue pour être envoyée. Eden va réessayer : %1</translation>
    </message>
    <message>
        <source>A save could not be recorded: %1</source>
        <translation>Une sauvegarde n'a pas pu être enregistrée : %1</translation>
    </message>
    <message>
        <source>Eden could not store its new access to OneDrive on this computer, and tries again. Check the free space of the disk before you close Eden: otherwise, you may have to connect again.</source>
        <translation>Eden n'a pas pu enregistrer son nouvel accès à OneDrive sur cet ordinateur, et réessaie. Vérifier l'espace libre du disque avant de fermer Eden : sinon, il faudra peut-être se reconnecter.</translation>
    </message>
    <message>
        <source>The game that runs was started without the synchronization. Its progress will be sent once you stop it: keep Eden open until then.</source>
        <translation>Le jeu en cours a été lancé sans la synchronisation. Sa progression sera envoyée à l'arrêt du jeu : garder Eden ouvert d'ici là.</translation>
    </message>
    <message>
        <source>These profiles are not linked to the cloud, and their saves are not sent: %1. Use "Send Now" to link them.</source>
        <translation>Ces profils ne sont pas reliés au cloud et leurs sauvegardes ne sont pas envoyées : %1. Utiliser « Envoyer maintenant » pour les relier.</translation>
    </message>
    <message>
        <source>Offline. Versions waiting to be sent: %1</source>
        <translation>Hors ligne. Versions en attente d'envoi : %1</translation>
    </message>
    <message>
        <source>Sending. Versions left: %1</source>
        <translation>Envoi en cours. Versions restantes : %1</translation>
    </message>
    <message>
        <source>The game that runs is followed. The other saves will be checked once you stop it.</source>
        <translation>Le jeu en cours est suivi. Les autres sauvegardes seront vérifiées à l'arrêt du jeu.</translation>
    </message>
    <message>
        <source>Checking what has to be sent...</source>
        <translation>Recherche de ce qu'il faut envoyer...</translation>
    </message>
    <message>
        <source>Everything is in the cloud.</source>
        <translation>Tout est dans le cloud.</translation>
    </message>
    <message>
        <source>Cloud: action needed</source>
        <translation>Cloud : action requise</translation>
    </message>
    <message>
        <source>Cloud: offline (%1 waiting)</source>
        <translation>Cloud : hors ligne (%1 en attente)</translation>
    </message>
    <message>
        <source>Cloud: sending (%1)</source>
        <translation>Cloud : envoi (%1)</translation>
    </message>
    <message>
        <source>Cloud: checking</source>
        <translation>Cloud : vérification</translation>
    </message>
    <message>
        <source>Cloud: up to date</source>
        <translation>Cloud : à jour</translation>
    </message>
    <message>
        <source>Cloud Save Sync</source>
        <translation>Synchronisation des sauvegardes</translation>
    </message>
    <message>
        <source>You are connected, but some saves of this computer could not be read: %1.
%2</source>
        <translation>Connexion réussie, mais certaines sauvegardes de cet ordinateur n'ont pas pu être lues : %1.
%2</translation>
    </message>
    <message>
        <source>You are connected.
%1</source>
        <translation>Connexion réussie.
%1</translation>
    </message>
    <message>
        <source>You are connected. The saves of this computer are being sent.

From now on, each save is compared with the cloud when you start its game, then sent whenever the game saves.</source>
        <translation>Connexion réussie. Les sauvegardes de cet ordinateur sont en cours d'envoi.

Désormais, chaque sauvegarde est comparée au cloud au lancement du jeu, puis envoyée dès que le jeu sauvegarde.</translation>
    </message>
    <message>
        <source>Play Anyway</source>
        <translation>Jouer quand même</translation>
    </message>
    <message>
        <source>Reading the profiles in the cloud...</source>
        <translation>Lecture des profils du cloud...</translation>
    </message>
    <message>
        <source>Skip</source>
        <translation>Passer</translation>
    </message>
    <message>
        <source>%1

New profiles cannot be linked to the cloud for now: their saves will stay on this computer until the next time you start the game with a connection.</source>
        <translation>%1

Les nouveaux profils ne peuvent pas être reliés au cloud pour l'instant : leurs sauvegardes resteront sur cet ordinateur jusqu'au prochain lancement du jeu avec une connexion.</translation>
    </message>
    <message>
        <source>%1 (from another computer, %2)</source>
        <translation>%1 (d'un autre ordinateur, %2)</translation>
    </message>
    <message>
        <source>None: "%1" is a new profile</source>
        <translation>Aucun : « %1 » est un nouveau profil</translation>
    </message>
    <message>
        <source>Which profile of the cloud matches "%1", on this computer?
Their saves will be synchronized together.</source>
        <translation>Quel profil du cloud correspond à « %1 », sur cet ordinateur ?
Leurs sauvegardes seront synchronisées ensemble.</translation>
    </message>
    <message>
        <source>The profile "%1" could not be linked to the cloud.</source>
        <translation>Le profil « %1 » n'a pas pu être relié au cloud.</translation>
    </message>
    <message>
        <source>Adding the profile to the cloud...</source>
        <translation>Ajout du profil dans le cloud...</translation>
    </message>
    <message>
        <source>The profile "%1" could not be added to the cloud.
%2</source>
        <translation>Le profil « %1 » n'a pas pu être ajouté au cloud.
%2</translation>
    </message>
    <message>
        <source>%1

Your progress will stay on this computer for now.</source>
        <translation>%1

La progression restera sur cet ordinateur pour l'instant.</translation>
    </message>
    <message>
        <source>Comparing your save with the cloud...</source>
        <translation>Comparaison de la sauvegarde avec le cloud...</translation>
    </message>
    <message>
        <source>Some versions of the save of %1 cannot be read in the cloud, and were ignored. A more recent save may be missing.

If you play, your progress will be sent as usual.</source>
        <translation>Certaines versions de la sauvegarde de %1 sont illisibles dans le cloud et ont été ignorées. Une sauvegarde plus récente manque peut-être.

En jouant maintenant, la progression sera envoyée comme d'habitude.</translation>
    </message>
    <message>
        <source>The cloud could not be checked: it may hold a more recent save.

You can play. Your progress will be sent when the connection is back. If another computer also made progress, both saves will be kept and you will choose.</source>
        <translation>Le cloud n'a pas pu être vérifié : il contient peut-être une sauvegarde plus récente.

Il est possible de jouer. La progression sera envoyée au retour de la connexion. Si un autre ordinateur a aussi progressé, les deux sauvegardes seront gardées et il faudra choisir.</translation>
    </message>
    <message>
        <source>The save of %1 could not be checked.
%2</source>
        <translation>La sauvegarde de %1 n'a pas pu être vérifiée.
%2</translation>
    </message>
    <message>
        <source>Putting your save in place...</source>
        <translation>Mise en place de la sauvegarde...</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Annuler</translation>
    </message>
    <message>
        <source>The save of %1 was not replaced.
%2</source>
        <translation>La sauvegarde de %1 n'a pas été remplacée.
%2</translation>
    </message>
    <message>
        <source>The game used a profile that is not linked to the cloud. This progress is only on this computer for now: it will be sent the next time you start the game.</source>
        <translation>Le jeu a utilisé un profil qui n'est pas relié au cloud. Cette progression n'est que sur cet ordinateur pour l'instant : elle sera envoyée au prochain lancement du jeu.</translation>
    </message>
    <message>
        <source>Eden is looking for progress that was not sent yet.
If you close now, it will be done the next time you open Eden.</source>
        <translation>Eden recherche une progression pas encore envoyée.
Si Eden est fermé maintenant, ce sera fait à la prochaine ouverture.</translation>
    </message>
    <message>
        <source>Your last progress is being sent to the cloud.
If you close now, it will be sent the next time you open Eden.</source>
        <translation>La dernière progression est en cours d'envoi vers le cloud.
Si Eden est fermé maintenant, elle sera envoyée à la prochaine ouverture.</translation>
    </message>
    <message>
        <source>Close Now</source>
        <translation>Fermer maintenant</translation>
    </message>
    <message>
        <source>Your last progress is only on this computer: it could not be sent.
Eden will try again the next time you open it.</source>
        <translation>La dernière progression n'est que sur cet ordinateur : elle n'a pas pu être envoyée.
Eden réessaiera à sa prochaine ouverture.</translation>
    </message>
</context>
<context>
    <name>CloudSyncUi::HistoryDialog</name>
    <message>
        <source>Go Back to This Version...</source>
        <translation>Revenir à cette version...</translation>
    </message>
    <message>
        <source>Download a Copy...</source>
        <translation>Télécharger une copie...</translation>
    </message>
    <message>
        <source>Saves and History</source>
        <translation>Sauvegardes et historique</translation>
    </message>
    <message>
        <source>Date</source>
        <translation>Date</translation>
    </message>
    <message>
        <source>Computer</source>
        <translation>Ordinateur</translation>
    </message>
    <message>
        <source>Size</source>
        <translation>Taille</translation>
    </message>
    <message>
        <source>Why</source>
        <translation>Raison</translation>
    </message>
    <message>
        <source>Kept in</source>
        <translation>Conservée dans</translation>
    </message>
    <message>
        <source>State</source>
        <translation>État</translation>
    </message>
    <message>
        <source>Reading the list of saves...</source>
        <translation>Lecture de la liste des sauvegardes...</translation>
    </message>
    <message>
        <source>Skip</source>
        <translation>Passer</translation>
    </message>
    <message>
        <source>%1
Only what is on this computer is shown.</source>
        <translation>%1
Seul le contenu de cet ordinateur est affiché.</translation>
    </message>
    <message>
        <source>Reading the history...</source>
        <translation>Lecture de l'historique...</translation>
    </message>
    <message>
        <source>Some versions cannot be read in the cloud. They are not shown.</source>
        <translation>Certaines versions sont illisibles dans le cloud. Elles ne sont pas affichées.</translation>
    </message>
    <message>
        <source>Cloud and computer</source>
        <translation>Cloud et ordinateur</translation>
    </message>
    <message>
        <source>Cloud</source>
        <translation>Cloud</translation>
    </message>
    <message>
        <source>This computer only</source>
        <translation>Cet ordinateur seulement</translation>
    </message>
    <message>
        <source>In use</source>
        <translation>Utilisée</translation>
    </message>
    <message>
        <source>Stop the game first.</source>
        <translation>Arrêter d'abord le jeu.</translation>
    </message>
    <message>
        <source>Go back to this version?
%1

It replaces the save in use, on all of your computers. The save in use stays in the history: you can go back to it too.</source>
        <translation>Revenir à cette version ?
%1

Elle remplace la sauvegarde utilisée, sur tous les ordinateurs. La sauvegarde utilisée reste dans l'historique : il sera aussi possible d'y revenir.</translation>
    </message>
    <message>
        <source>Download the Save in Use...</source>
        <translation>Télécharger la sauvegarde utilisée...</translation>
    </message>
    <message>
        <source>Putting your save in place...</source>
        <translation>Mise en place de la sauvegarde...</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Annuler</translation>
    </message>
    <message>
        <source>The save was put in place.</source>
        <translation>La sauvegarde est en place.</translation>
    </message>
    <message>
        <source>The save was not replaced.
%1</source>
        <translation>La sauvegarde n'a pas été remplacée.
%1</translation>
    </message>
</context>
<context>
    <name>CloudSyncUi::LaunchDialog</name>
    <message>
        <source>Cloud Save Sync</source>
        <translation>Synchronisation des sauvegardes</translation>
    </message>
    <message>
        <source>Version %1</source>
        <translation>Version %1</translation>
    </message>
    <message>
        <source>Download a Copy of the Save of This Computer...</source>
        <translation>Télécharger une copie de la sauvegarde de cet ordinateur...</translation>
    </message>
    <message>
        <source>The cloud could not be checked: only the saves kept on this computer are shown. The cloud may hold a more recent one.</source>
        <translation>Le cloud n'a pas pu être vérifié : seules les sauvegardes gardées sur cet ordinateur sont affichées. Le cloud en a peut-être une plus récente.</translation>
    </message>
    <message>
        <source>%1: there is a more recent save than the one in use on this computer.</source>
        <translation>%1 : il existe une sauvegarde plus récente que celle utilisée sur cet ordinateur.</translation>
    </message>
    <message>
        <source>More recent: %1</source>
        <translation>Plus récente : %1</translation>
    </message>
    <message>
        <source>In use on this computer: %1</source>
        <translation>Utilisée sur cet ordinateur : %1</translation>
    </message>
    <message>
        <source>Using the more recent save replaces the one in use on this computer. If you may need it later, download a copy first.</source>
        <translation>Utiliser la plus récente remplace celle de cet ordinateur. En cas de doute, télécharger d'abord une copie.</translation>
    </message>
    <message>
        <source>Use the More Recent Save</source>
        <translation>Utiliser la plus récente</translation>
    </message>
    <message>
        <source>Keep the Save in Use</source>
        <translation>Garder celle de cet ordinateur</translation>
    </message>
    <message>
        <source>Also make this save the current one in the cloud?

Your other computers will then use it. The more recent save stays in the history.

If you answer No, you will have to choose again once both have changed.</source>
        <translation>Mettre aussi le cloud à jour avec cette sauvegarde ?

Les autres ordinateurs l'utiliseront alors. La plus récente reste dans l'historique.

En répondant Non, il faudra choisir à nouveau quand les deux auront changé.</translation>
    </message>
    <message>
        <source>%1: the save is missing on this computer, but it can be put back.</source>
        <translation>%1 : la sauvegarde n'est plus sur cet ordinateur, mais elle peut être remise en place.</translation>
    </message>
    <message>
        <source>Save found: %1</source>
        <translation>Sauvegarde retrouvée : %1</translation>
    </message>
    <message>
        <source>Get It Back</source>
        <translation>La récupérer</translation>
    </message>
    <message>
        <source>Start Without It</source>
        <translation>Commencer sans elle</translation>
    </message>
    <message>
        <source>%1: there are several saves that progressed separately.</source>
        <translation>%1 : plusieurs sauvegardes ont progressé séparément.</translation>
    </message>
    <message>
        <source>Choose the save to play with. The others stay in the history: you can get them back at any time.</source>
        <translation>Choisir la sauvegarde avec laquelle jouer. Les autres restent dans l'historique et peuvent être récupérées à tout moment.</translation>
    </message>
    <message>
        <source>On this computer: %1</source>
        <translation>Sur cet ordinateur : %1</translation>
    </message>
    <message>
        <source>The save of this computer is replaced, unless you choose it. If you may need it later, download a copy first.</source>
        <translation>La sauvegarde de cet ordinateur est remplacée, sauf si elle est choisie. En cas de doute, télécharger d'abord une copie.</translation>
    </message>
    <message>
        <source>%1 (the save in use here)</source>
        <translation>%1 (la sauvegarde utilisée ici)</translation>
    </message>
    <message>
        <source>Do Not Play Now</source>
        <translation>Ne pas jouer maintenant</translation>
    </message>
</context>
<context>
    <name>QObject</name>
    <message>
        <source>Cloud Save Sync</source>
        <translation>Synchronisation des sauvegardes</translation>
    </message>
    <message>
        <source>Stopping...</source>
        <translation>Arrêt...</translation>
    </message>
</context>
<context>
    <name>CloudSyncText</name>
    <message>
        <source>This save is empty.</source>
        <translation>Cette sauvegarde est vide.</translation>
    </message>
    <message>
        <source>The save changed in the meantime. Try again.</source>
        <translation>La sauvegarde a changé entre-temps. Réessayer.</translation>
    </message>
    <message>
        <source>The save holds a file whose name cannot be stored safely.</source>
        <translation>La sauvegarde contient un fichier dont le nom ne peut pas être enregistré sans risque.</translation>
    </message>
    <message>
        <source>A file could not be read or written. Check the free space on the disk, and that no other program uses the save.</source>
        <translation>Un fichier n'a pas pu être lu ou écrit. Vérifier l'espace libre sur le disque et qu'aucun autre programme n'utilise la sauvegarde.</translation>
    </message>
    <message>
        <source>This save is a link to another disk: Eden cannot replace it safely. Nothing was changed.</source>
        <translation>Cette sauvegarde est un lien vers un autre disque : Eden ne peut pas la remplacer sans risque. Rien n'a été modifié.</translation>
    </message>
    <message>
        <source>The data is damaged, and was not used.</source>
        <translation>Les données sont abîmées et n'ont pas été utilisées.</translation>
    </message>
    <message>
        <source>The save was not found.</source>
        <translation>La sauvegarde est introuvable.</translation>
    </message>
    <message>
        <source>This save is being used, or its last replacement was interrupted. Close the game, then restart Eden.</source>
        <translation>Cette sauvegarde est utilisée, ou son dernier remplacement a été interrompu. Fermer le jeu, puis redémarrer Eden.</translation>
    </message>
    <message>
        <source>The cloud folder does not hold what was expected. It may have been moved or deleted.</source>
        <translation>Le dossier du cloud ne contient pas ce qui était attendu. Il a peut-être été déplacé ou supprimé.</translation>
    </message>
    <message>
        <source>The cloud cannot be reached. Check your Internet connection.</source>
        <translation>Le cloud est injoignable. Vérifier la connexion Internet.</translation>
    </message>
    <message>
        <source>The cloud service refused. Your access may have expired, or your storage may be full.</source>
        <translation>Le service cloud a refusé. L'accès a peut-être expiré, ou l'espace est peut-être plein.</translation>
    </message>
    <message>
        <source>Cloud Save Sync is off.</source>
        <translation>La synchronisation des sauvegardes est désactivée.</translation>
    </message>
    <message>
        <source>Cloud Save Sync is on.</source>
        <translation>La synchronisation des sauvegardes est activée.</translation>
    </message>
    <message>
        <source>Cloud Save Sync only works on Windows for now.</source>
        <translation>La synchronisation des sauvegardes ne fonctionne que sous Windows pour l'instant.</translation>
    </message>
    <message>
        <source>Another Eden window already synchronizes these saves. Close it first.</source>
        <translation>Une autre fenêtre d'Eden synchronise déjà ces sauvegardes. La fermer d'abord.</translation>
    </message>
    <message>
        <source>The connection settings cannot be read. Connect to the cloud again.</source>
        <translation>Les réglages de connexion sont illisibles. Se reconnecter au cloud.</translation>
    </message>
    <message>
        <source>The settings could not be written. Check the free space on the disk.</source>
        <translation>Les réglages n'ont pas pu être enregistrés. Vérifier l'espace libre sur le disque.</translation>
    </message>
    <message>
        <source>This is not an Eden folder.</source>
        <translation>Ce n'est pas un dossier Eden.</translation>
    </message>
    <message>
        <source>This Eden folder is protected by a password.</source>
        <translation>Ce dossier Eden est protégé par un mot de passe.</translation>
    </message>
    <message>
        <source>Wrong password.</source>
        <translation>Mot de passe incorrect.</translation>
    </message>
    <message>
        <source>This Eden folder is not encrypted, although you gave a password. Nothing was sent. To encrypt your saves, create another folder.</source>
        <translation>Ce dossier Eden n'est pas chiffré, alors qu'un mot de passe a été donné. Rien n'a été envoyé. Pour chiffrer les sauvegardes, créer un autre dossier.</translation>
    </message>
    <message>
        <source>This Eden folder was made by a more recent version of Eden.</source>
        <translation>Ce dossier Eden a été créé par une version plus récente d'Eden.</translation>
    </message>
    <message>
        <source>The information file of this Eden folder is damaged.</source>
        <translation>Le fichier d'information de ce dossier Eden est abîmé.</translation>
    </message>
    <message>
        <source>This computer could not prepare the encryption.</source>
        <translation>Cet ordinateur n'a pas pu préparer le chiffrement.</translation>
    </message>
    <message>
        <source>Saved by the game</source>
        <translation>Enregistrée par le jeu</translation>
    </message>
    <message>
        <source>During the game</source>
        <translation>Pendant le jeu</translation>
    </message>
    <message>
        <source>When the game stopped</source>
        <translation>À l'arrêt du jeu</translation>
    </message>
    <message>
        <source>Found on the computer</source>
        <translation>Trouvée sur l'ordinateur</translation>
    </message>
    <message>
        <source>Chosen by you</source>
        <translation>Choisie par l'utilisateur</translation>
    </message>
    <message>
        <source>Conflict settled by you</source>
        <translation>Conflit réglé par l'utilisateur</translation>
    </message>
    <message>
        <source>Yes</source>
        <translation>Oui</translation>
    </message>
    <message>
        <source>No</source>
        <translation>Non</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Annuler</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>Fermer</translation>
    </message>
    <message>
        <source>This computer</source>
        <translation>Cet ordinateur</translation>
    </message>
    <message>
        <source>Another computer</source>
        <translation>Un autre ordinateur</translation>
    </message>
    <message>
        <source>%1 - %2 - %3</source>
        <comment>date - computer - size</comment>
        <translation>%1 - %2 - %3</translation>
    </message>
    <message>
        <source>Save of a profile that is not on this computer (%1)</source>
        <translation>Sauvegarde d'un profil absent de cet ordinateur (%1)</translation>
    </message>
    <message>
        <source>%1 (%2)</source>
        <comment>game (profile)</comment>
        <translation>%1 (%2)</translation>
    </message>
    <message>
        <source>Where should the copy of the save be put?</source>
        <translation>Où mettre la copie de la sauvegarde ?</translation>
    </message>
    <message>
        <source>Copying the save...</source>
        <translation>Copie de la sauvegarde...</translation>
    </message>
    <message>
        <source>Cloud Save Sync</source>
        <translation>Synchronisation des sauvegardes</translation>
    </message>
    <message>
        <source>The save was copied to:
%1</source>
        <translation>La sauvegarde a été copiée dans :
%1</translation>
    </message>
    <message>
        <source>The save was not copied.
%1</source>
        <translation>La sauvegarde n'a pas été copiée.
%1</translation>
    </message>
</context>
</TS>
