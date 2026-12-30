# Stockage local adapté aux décisions du propriétaire

- **Contexte** : le propriétaire a validé la conception et donné son feu vert le 30 décembre 2026.
- **But** : appliquer ses choix au prototype du stockage et du coordinateur.
- **Fait** :
  - Plus de copie de sécurité automatique avant un remplacement. En échange, le remplacement est refusé si la sauvegarde présente contient une progression enregistrée nulle part : elle a changé entre la question et la réponse. La décision est alors redemandée.
  - Garder la sauvegarde locale quand le cloud est plus récent : elle devient la plus récente, sans réécrire le dossier. La version du cloud reste dans l'historique.
  - Accusés d'envoi propres à chaque dossier cloud : changer de dossier renvoie tout.
- **Décisions techniques** :
  - HTTP : WinHTTP derrière une interface. `hydrocarbon` n'a pas de délai de lecture, suit les redirections avec les identifiants et refuse les blocs de plus de 1 Mo.
  - JSON : `yyjson`, déjà fourni par `jacinth`, qui annonce lui-même une gestion des erreurs limitée.
- **Fichiers** : `src/cloud_sync/`, `src/tests/cloud_sync/`.
- **Vérifications** : 35 cas de test réussis avec le lanceur rapide, puis 20 passages dans un ordre aléatoire.
- **Doutes** : pas encore compilé dans Eden complet.
- **Suite** : chiffrement facultatif, puis services cloud.
