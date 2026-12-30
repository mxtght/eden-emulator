# Relecture de 4e9d174694 : partie neuve créée avant la reprise d'une restauration

- **Contexte** : contrôle des [corrections précédentes](2026-12-31_0040_relecture-1fc954148a.md). Elles sont confirmées avec les deux compilateurs. Verdict négatif pour un défaut plus ancien et rare. Fabrication du zip `4e9d174694` arrêtée.
- **But** : ne jamais faire passer une partie neuve pour la suite d'une ancienne, et ne pas bloquer une reprise sans raison.
- **Défaut 1** : Eden s'arrête entre les deux renommages d'une restauration, puis un jeu est lancé avant la reprise, par exemple avec l'Eden officiel, et crée une partie neuve. La reprise annulait la restauration et effaçait l'ancienne sauvegarde mise de côté. La partie neuve était enregistrée comme sa suite, sans question. L'ancienne restait dans l'historique.
- **Correction** : si une sauvegarde mise de côté existe alors que le dossier est occupé, il a été recréé entre-temps.
  - Dossier sans progression : la restauration demandée est terminée.
  - Partie jouée : elle est gardée, et séparée de l'ancienne. La question est posée au lancement suivant.
  - Dans les deux cas, la sauvegarde mise de côté n'est effacée que si une version intacte et identique est dans l'historique. Sinon, rien n'est touché.
- **Défaut 2** : une reprise restait bloquée pour toujours alors qu'il n'y avait plus rien à protéger (journal abîmé ou valide, sans aucun dossier mis de côté). Elle se termine maintenant.
- **Fichiers touchés** : `src/cloud_sync/restorer.{h,cpp}`, `src/tests/cloud_sync/restorer.cpp`, `Documentation/reference/tests.json`, `Documentation/avancement.md`.
- **Vérifications** : deux nouveaux tests ; 125 tests de Cloud Sync avec le compilateur d'Eden, 121 tests du moteur avec clang-cl, 0 échec.
- **Limite restante** : journal abîmé avec des fichiers mis de côté. Rien n'est effacé, mais le message conseille de redémarrer Eden, ce qui ne suffit pas. Il faut un disque défectueux pour y arriver, car le journal est écrit de façon atomique.
- **Suite** : contrôle de cette correction, nouveau zip, validation, essais avec le propriétaire.
