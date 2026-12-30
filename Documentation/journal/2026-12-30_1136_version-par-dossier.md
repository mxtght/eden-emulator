# Une version courante par dossier de sauvegarde

- **Contexte** : relecture de `1ad26ee579`. Avis négatif sur le code (deux défauts bloquants, un moyen), négatif sur la sécurité à cause des hooks seulement.
- **But** : traiter la cause commune au lieu d'ajouter un cas particulier.

## Eden

- **Découverte** : Eden supposait que le dossier contenait la suite de la dernière version vue pour cette sauvegarde. C'est faux dans trois cas :
  - les sauvegardes avaient été déplacées sur un autre disque, qui meurt, et l'ancien dossier est repris dans les réglages ;
  - un profil est relié au mauvais profil du cloud, puis au bon ;
  - la sauvegarde a disparu et le jeu recommence de zéro sans Internet.
  L'ancienne version restait dans l'historique, mais une progression plus faible passait devant sans question.
- **Décision** : la version courante appartient au dossier, plus à la sauvegarde. `cloud_sync/store/directories/` retient, pour chaque dossier réel, une seule version d'une seule sauvegarde. Cela remplace `head` et le dossier `owners/` ajouté à 10:48, qui ne couvrait que le profil recréé.
- **Dossier vide au lancement** : la version du dossier est oubliée. Une nouvelle partie commence une progression séparée.
- **Versions gardées sur le PC** : elles sont comparées à chaque lancement, même sans Internet. Eden peut donc rendre une sauvegarde disparue hors ligne, en précisant que le cloud n'a pas été vérifié.
- **Textes** : la fenêtre de choix ne dit plus « le cloud a », car la version peut venir du PC.
- **Conséquence assumée** : après « Commencer sans elle », la question revient une fois au lancement suivant. Les deux progressions existent alors vraiment.
- **Test modifié** : une sauvegarde supprimée avant envoi devait donner « cloud injoignable » hors ligne. Elle est maintenant proposée. L'attente est plus exigeante, pas plus faible.

## Hooks

- **Corrigés** : affectation collée (`$r=Remove-Item`), méthodes .NET de suppression, copie avec options groupées, changement de dossier derrière une affectation, `env -C` derrière un autre lanceur, liste contenant une option.
- **Comparaison** : 1 055 commandes simulées, données aux versions `1450491d4d`, `d076ff3af6`, `1ad26ee579` et à la nouvelle. Refusées : 443, 512, 791, puis 811. Aucun refus perdu. Les seules lignes signalées viennent de `cpmfile.json`, absent des deux copies d'essai récentes.
- **Refus à tort laissés en place** : `which git gh`, `Get-Command gh -ErrorAction …`, `grep -rn rm .` depuis le dossier principal, `echo git push`. Les accepter assouplirait un hook, ce qui demande l'accord du propriétaire.
- Un script de modification a été refusé à tort pendant ce travail. Les changements ont été faits avec l'outil d'édition.

## Suivi

- **Fichiers** : `src/cloud_sync/`, `src/yuzu/cloud_sync/`, `src/tests/cloud_sync/`, `.claude/hooks/`, `tests/`.
- **Vérifications** : 89 tests rapides du moteur et 74 tests d'outils réussis. Protections retirées une à une : trois tests échouent si les dossiers sont confondus, un si le dossier vide n'est pas oublié. Retirer le contrôle du nom de sauvegarde ne fait échouer aucun test : une autre protection couvre le même cas.
- **Doutes** : un dossier dont le contenu est remplacé à la main par une ancienne copie reste pris pour le plus récent. Cette limite est dans `avancement.md`.
- **En attente du propriétaire** : verrou par les droits de fichiers Windows, téléchargement de NSIS.
- **Suite** : compilation complète, essai des fenêtres, validation, nouvelle relecture.
