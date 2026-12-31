# Place prise par l'historique des sauvegardes

- **Contexte** : le propriétaire constate que toutes les versions sont gardées et craint de saturer l'espace.
- **But** : mesurer, puis proposer une règle de conservation.
- **Constat** : la conception ne supprime jamais rien, ni sur le PC ni dans le cloud. Aucune règle de conservation n'était prévue : c'est un manque.
- **Mesures** (lecture seule, un seul jeu) : 70 versions en une journée, 87,3 Mio sur le PC, soit 1,25 Mio par version, toutes envoyées. La fenêtre affiche 2,46 MiB par version, car elle compte aussi les fichiers inchangés, stockés une seule fois. Avec 10 Go gratuits chez Backblaze : environ 7 600 versions, soit un peu plus de 100 jours à ce rythme.
- **Pistes chiffrées** :
  - compression : aucun gain, le contenu est incompressible ;
  - stockage par morceaux modifiés : 22,1 Mio en morceaux de 16 Kio, 10,4 Mio en 4 Kio. Gain de 4 à 8 fois, mais bien plus de fichiers dans le cloud, et la taille augmente toujours sans limite ;
  - conservation limitée : taille plafonnée. Demande une suppression dans le cloud, aujourd'hui interdite par la conception.
- **Proposition** : garder les 20 dernières versions, puis une par jour pendant 30 jours, puis une par mois pendant 12 mois, soit 62 versions au maximum et environ 80 Mio pour ce jeu. Jamais supprimées : version actuelle, version non envoyée, versions en conflit, dernière version de chaque PC.
- **Fichiers touchés** : documentation seulement.
- **Vérifications** : aucun nouvel arrêt brutal d'Eden signalé par Windows depuis 7 h 45.
- **Doutes** : suppression à étudier avec deux PC qui nettoient en même temps, un PC resté longtemps hors ligne, et une clé Backblaze sans droit de suppression.
- **Suite** : décision du propriétaire, puis mise à jour de la conception, des règles et des tests avant tout code.
