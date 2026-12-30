# Inscrire l'application OneDrive

**Fait le 30 décembre 2026** par le propriétaire, avec un compte neutre. Les utilisateurs n'ont rien à inscrire.

| Réglage | Valeur |
| --- | --- |
| Application (client) ID | `061f87db-4d57-4ba3-bf82-513a9a8c3b8c` (public par nature) |
| Comptes | Personnels seulement : point d'accès `https://login.microsoftonline.com/consumers` |
| Adresse de retour | `http://localhost`, client public, port libre |
| Permissions déléguées | `Files.ReadWrite`, `offline_access`. `User.Read`, ajoutée par défaut, n'est pas demandée par Eden |
| Secrets et certificats | Aucun |

## Ce qui est visible

| Donnée | Utilisateur | Curieux avec des outils |
| --- | --- | --- |
| Nom de l'application, « non vérifiée », permissions | Oui | Oui |
| Date de création, adresse de retour (`http://localhost`), domaine de l'éditeur | Selon disponibilité | Oui |
| Nom et domaine de l'annuaire | Non mentionné par Microsoft | **Oui**, à partir de l'identifiant public de l'application |
| Nom, e-mail, téléphone, carte du propriétaire | Non mentionné par Microsoft | Non mentionné par Microsoft |

Risque principal : le domaine initial de l'annuaire (`….onmicrosoft.com`) ne se change pas et, d'après des témoignages, il est tiré de l'e-mail d'inscription. D'où un **compte Microsoft neuf avec une adresse neutre**.

## Étapes

1. Créer un compte `outlook.com` neutre : ni nom, ni entreprise dans l'adresse. Activer la double authentification.
2. Avec ce compte, dans une fenêtre privée, ouvrir un compte Azure gratuit. Carte et téléphone demandés par Microsoft pour vérification. Ne pas passer au paiement à l'usage.
3. Sur <https://entra.microsoft.com>, **Entra ID > Overview** : vérifier que le nom et le domaine ne contiennent rien de personnel. Sinon, s'arrêter avant l'inscription.
4. **Entra ID > App registrations > New registration** : nom `Eden Cloud Sync`, type **Personal accounts only**, puis **Register**.
5. **Authentication > Add Redirect URI > Mobile and desktop applications** : `http://localhost`.
6. **API permissions > Microsoft Graph > Delegated permissions** : `Files.ReadWrite` et `offline_access`.
7. Relever **Application (client) ID**. Ce n'est pas un secret : il sera dans le programme.

Ne créer ni secret, ni certificat : un programme distribué ne peut pas les protéger. La connexion utilise le code d'autorisation avec PKCE.

## Durée de vie

- L'essai Azure se termine après 30 jours : l'abonnement est désactivé. L'inscription de l'application dépend de l'annuaire, pas de l'abonnement, et devrait donc rester. C'est une réponse de modérateur, pas une garantie de Microsoft.
- Des témoignages décrivent un annuaire bloqué pour inactivité, après environ 200 jours, puis supprimé environ 20 jours plus tard. Se connecter chaque mois à <https://entra.microsoft.com> avec le compte neutre, et lire les e-mails de Microsoft. L'effet de cette connexion sur le délai n'est pas confirmé.
- Si l'application disparaissait, les sauvegardes resteraient dans le OneDrive des utilisateurs. Il faudrait une nouvelle inscription, une nouvelle version d'Eden et une reconnexion.

Témoignages : [application après l'essai](https://learn.microsoft.com/en-ie/answers/questions/6071881/will-my-entra-app-registration-and-microsoft-graph), [blocage pour inactivité](https://learn.microsoft.com/en-us/answers/questions/5533648/aadsts5000225-this-tenant-has-been-blocked-due-to).

## Avant toute diffusion

- Se connecter avec un **autre** compte et relever tout ce que montre l'écran de consentement.
- Les essais utilisent le OneDrive vide du compte neutre, jamais celui du propriétaire.

Sources : [écran de consentement](https://learn.microsoft.com/en-us/entra/identity-platform/application-consent-experience), [informations d'un annuaire](https://learn.microsoft.com/en-us/graph/api/tenantrelationship-findtenantinformationbytenantid?view=graph-rest-1.0), [annuaire de l'application](https://learn.microsoft.com/en-us/graph/api/resources/serviceprincipal?view=graph-rest-1.0), [domaine initial](https://learn.microsoft.com/en-us/entra/fundamentals/add-custom-domain), [inscription](https://learn.microsoft.com/en-us/entra/identity-platform/quickstart-register-app), [adresse de retour](https://learn.microsoft.com/en-us/entra/identity-platform/reply-url), [compte Azure](https://azure.microsoft.com/en-us/pricing/purchase-options/azure-account), [témoignages sur le domaine](https://learn.microsoft.com/en-us/answers/questions/1862995/rename-email-verified-default-domain-in-azure-subs).
