# Eden complet avec Cloud Sync

- **But** : compiler Eden entier avec la fonction et lancer toutes les suites.
- **Fait** : correction du test `cloud_save.cpp`, qui passait mal un tampon au vrai `IFile`.
- **Résultat** : compilation réussie, `eden.exe` compris. Toutes les suites passent, dont les tests avec les vrais `IFileSystem` et `IFile` du jeu. Contrôle des données personnelles dans les programmes : rien trouvé.
- **Doutes** : `eden.exe` pas encore ouvert.
- **Suite** : essai des fenêtres avec de fausses sauvegardes et un faux service.
