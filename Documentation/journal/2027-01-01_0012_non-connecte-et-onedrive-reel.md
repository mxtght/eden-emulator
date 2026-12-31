# Libellé « Non connecté », réglage non enregistré et essai réel de OneDrive

- **Contexte** : essai du zip `f5c6e74c9c` par le propriétaire. Il demande « Cloud : Non connecté », en jaune et sans gras, au lieu de « action requise ». Il autorise les essais avec son OneDrive, uniquement dans le dossier choisi pour la sauvegarde.
- **But** : appliquer sa demande, traiter le défaut inscrit avant la version candidate, essayer la rétention sur un vrai OneDrive.

| Sujet | Fait |
| --- | --- |
| Libellé | « Non connecté » si la connexion est absente, illisible ou refusée dès le départ. « Action requise », en rouge, reste pour une connexion qui a fonctionné |
| Réglage impossible à enregistrer | Message affiché, ménage du PC suspendu (`SharedLimitsState::unsaved`). Sans la correction, le nouveau test perd 10 versions du PC |
| Taille du dossier OneDrive | Découverte : actualisée 40 secondes à 5 minutes après un changement. Eden compte ses envois et suppressions, puis mesure à nouveau 10 minutes plus tard (`CloudProvider::MeasureDelay`). Backblaze, exact tout de suite, ne change pas |

- **Essai réel OneDrive** : réussi avec et sans chiffrement. Envoi, sauvegarde effacée puis restaurée, second PC, ancienne version, nettoyage de 6 à 3 versions, réglages communs, suppression. Premier envoi de 20 Mio : 8 à 9 s ; petite sauvegarde ensuite : 3 à 4 s.
- **Précautions** : sous-dossier neuf à l'intérieur du dossier choisi, mis à la corbeille à la fin, même en cas d'échec. Les cinq restes des premiers essais y sont aussi. Les vraies sauvegardes n'ont pas été touchées.
- **Piste écartée** : l'état « lent » vu au premier essai venait de l'horloge accélérée du test, plus rapide qu'un relevé OneDrive. Reproduit aussi sur Backblaze. L'horloge du test attend maintenant la fin d'un relevé ; l'état normal reste exigé.
- **Artefacts à conserver** : `Artefact/copies-avant-essai/2026-12-31_2242`, copie verrouillée de la progression et de l'historique, 126 fichiers contrôlés par empreinte. Accès OneDrive : voir `Secrets/README.md`.
- **Fichiers** : `shared_limits`, `sync_manager`, `cloud_cleaner`, `cloud_provider`, `cloud_folder`, `onedrive.h`, `controller`, traduction, tests, minimum de tests (250 à 252).
- **Vérifications** : tests du moteur réussis avec clang-cl et avec le compilateur du zip ; textes réussis ; Backblaze réel réussi ; libellé vu à l'écran dans un Eden d'essai.
- **Doutes** : message du réglage non enregistré non vu à l'écran. Deux vrais PC en même temps non essayés.
- **Suite** : relectures, validation officielle, nouveau zip.
- **Libellé** : commit séparé, dans `src/yuzu/cloud_sync/`.
