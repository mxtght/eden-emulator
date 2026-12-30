"""Hooks Git : cas acceptés et refusés, dans le dossier principal et dans un worktree."""
import unittest

from tests.outils import CORPS, DepotJetable

JOURNAL = "Documentation/journal/2026-01-02_0304_essai.md"
SUJET = "feat(essai): ajouter un élément"


class HooksGit(DepotJetable):
    def commit(self, message=f"{SUJET}\n\n{CORPS}", cwd=None, **options):
        return self.git("commit", "-m", message, cwd=cwd, ok=False, **options)

    def accepte(self, resultat):
        self.assertEqual(resultat.returncode, 0, resultat.stderr)

    def refuse(self, resultat, extrait):
        self.assertNotEqual(resultat.returncode, 0, "le commit aurait dû être refusé")
        self.assertIn(extrait, resultat.stderr)

    def preparer(self, chemin="code.txt", texte="contenu\n", cwd=None, journal=True, forcer=False):
        self.ecrire(chemin, texte, cwd)
        self.git("add", *(["-f"] if forcer else []), "--", chemin, cwd=cwd)
        if journal:
            self.ecrire(JOURNAL, f"# Essai {chemin}\n", cwd)
            self.git("add", JOURNAL, cwd=cwd)

    def dans_les_deux(self):
        for nom, cwd in (("principal", self.depot), ("worktree", self.worktree)):
            with self.subTest(dossier=nom):
                yield cwd
                self.git("reset", "-q", "--hard", cwd=cwd)

    def test_commit_valide(self):
        for cwd in self.dans_les_deux():
            self.preparer(cwd=cwd)
            self.accepte(self.commit(cwd=cwd))

    def test_messages_refuses(self):
        cas = (
            ("ajout d'un élément\n\n" + CORPS, "Format invalide"),
            ("feature: ajouter\n\n" + CORPS, "Format invalide"),
            (SUJET, "Corps absent"),
            (f"{SUJET}\n\nReviewed-by: Testeur <t@exemple.invalid>", "Corps absent"),
            (f"{SUJET}\n{CORPS}", "ligne vide"),
            (f"{SUJET}\n\n{CORPS}\n\nCo-Authored-By: Claude <x@exemple.invalid>", "Mention interdite"),
            (f"{SUJET}\n\n{CORPS} Relu par Anthropic.", "Mention interdite"),
            (f"{SUJET}\n\nCode produit par une IA.", "Mention interdite"),
            (f"{SUJET}\n\nCode produit grâce à l'IA.", "Mention interdite"),
            (f"{SUJET}\n\n{CORPS}\n# Claude", "Mention interdite"),
        )
        for cwd in self.dans_les_deux():
            self.preparer(cwd=cwd)
            for message, extrait in cas:
                with self.subTest(message=message):
                    self.refuse(self.commit(message, cwd=cwd), extrait)

    def test_messages_acceptes(self):
        for numero, message in enumerate((
            "docs: préciser CLAUDE.md\n\nMet à jour CLAUDE.md et .claude/settings.json, comme j'ai prévu.",
            f"fix(api)!: corriger l'appel\n\n{CORPS}\n\nReviewed-by: Testeur <t@exemple.invalid>",
        )):
            self.preparer(f"f{numero}.txt")
            with self.subTest(message=message):
                self.accepte(self.commit(message))

    def test_auteur_ia_refuse(self):
        self.preparer()
        self.refuse(self.commit(env={"GIT_AUTHOR_NAME": "Claude"}), "GIT_AUTHOR_IDENT")
        resultat = self.git("commit", "--author=Claude <c@exemple.invalid>", "-m", f"{SUJET}\n\n{CORPS}", ok=False)
        self.refuse(resultat, "GIT_AUTHOR_IDENT")
        self.refuse(self.commit(env={"GIT_COMMITTER_EMAIL": "moi@exemple.invalid"}), "noreply")

    def test_donnees_personnelles(self):
        chemin = "C:" + "\\Users\\" + "quelquun\\x"
        for texte, extrait in (
            (f"dossier = {chemin}\n", "chemin personnel"),
            ("/home" + "/quelquun/x\n", "chemin personnel"),
            ("contact : prenom.nom@" + "fournisseur.fr\n", "adresse e-mail"),
        ):
            with self.subTest(texte=texte):
                self.preparer("notes.txt", texte)
                self.refuse(self.commit(), extrait)
        self.preparer("notes.txt", "C:" + "\\Users\\Public et a@exemple.invalid et @media\n")
        self.accepte(self.commit())
        self.preparer("b.txt")
        self.refuse(self.commit(f"{SUJET}\n\n{CORPS} Voir {chemin}."), "Message, ligne 3")

    def test_hook_eden_appele(self):
        self.preparer("src/a.cpp", "int a;   \n")
        self.refuse(self.commit(), "hook d'Eden")
        self.preparer("src/a.cpp", "int a;\n")
        self.accepte(self.commit())

    def test_commit_eden_exempte(self):
        self.git("checkout", "-q", "-b", "eden")
        self.ecrire("eden.txt", "auteur@" + "eden-exemple.dev\n")
        self.git("add", "-A")
        self.git("-c", "core.hooksPath=/dev/null", "commit", "-q", "-m", "[core] Fix")
        self.git("update-ref", "refs/remotes/upstream/master", "HEAD")
        self.git("checkout", "-q", "principal")
        self.git("cherry-pick", "eden")
        # Une fusion d'Eden n'est pas bloquée par les données déjà publiques d'Eden.
        self.git("reset", "-q", "--hard", "HEAD~1")
        self.preparer()
        self.accepte(self.commit())
        self.accepte(self.git("merge", "--no-edit", "eden", ok=False))

    def test_journal_obligatoire(self):
        for cwd in self.dans_les_deux():
            self.preparer(cwd=cwd, journal=False)
            self.refuse(self.commit(cwd=cwd), "Aucune entrée de journal")
            self.preparer("Documentation/journal/sans-date.md", cwd=cwd, journal=False)
            self.refuse(self.commit(cwd=cwd), "Aucune entrée de journal")

    def test_amend_du_message(self):
        self.preparer()
        self.accepte(self.commit())
        self.accepte(self.git("commit", "--amend", "-m", f"fix: renommer\n\n{CORPS}", ok=False))

    def test_dossiers_reserves(self):
        for cwd in self.dans_les_deux():
            for chemin in ("Secrets/notes.txt", "Artefact/logs/essai.log"):
                self.preparer(chemin, cwd=cwd, forcer=True)
                self.refuse(self.commit(cwd=cwd), chemin)
                self.git("rm", "-q", "--cached", chemin, cwd=cwd)
            self.preparer("Secrets/README.md", "# Inventaire modifié\n", cwd=cwd)
            self.accepte(self.commit(cwd=cwd))

    def test_modele_env_sans_valeur(self):
        self.preparer("Secrets/.env.example", "# Modèle\nCLE=\n")
        self.accepte(self.commit())
        self.preparer("Secrets/.env.example", "# Modèle\nCLE=valeur\n")
        self.refuse(self.commit(), "valeur renseignée")

    def test_secrets_evidents(self):
        # Valeurs assemblées à l'exécution pour ne pas déclencher le hook sur ce fichier.
        valeurs = (
            "-----BEGIN RSA " + "PRIVATE KEY-----",
            "AKIA" + "Q" * 16,
            "ghp_" + "a1" * 18,
            "password" + ' = "' + "tresSecret42" + '"',
        )
        for valeur in valeurs:
            with self.subTest(valeur=valeur[:8]):
                self.preparer("config.txt", f"ligne\n{valeur}\n")
                resultat = self.commit()
                self.refuse(resultat, "config.txt:2")
                self.assertNotIn(valeur, resultat.stderr)
        self.preparer("config.txt", 'password = "changeme-ici"\ntoken = lire_jeton()\n')
        self.accepte(self.commit())
        self.preparer("prod.keys")
        self.refuse(self.commit(), "type de fichier secret")

    def test_fusions(self):
        self.preparer("a.txt")
        self.accepte(self.commit())
        self.ecrire("b.txt", cwd=self.worktree)
        self.ecrire("Documentation/journal/2026-01-02_0305_b.md", cwd=self.worktree)
        self.git("add", "-A", cwd=self.worktree)
        self.accepte(self.commit(cwd=self.worktree))
        # Fusion automatique avec le message par défaut de Git.
        self.accepte(self.git("merge", "--no-ff", "--no-edit", "essai", ok=False))
        # Un message de fusion ne peut pas contenir de mention.
        self.git("branch", "claude/x", "HEAD~1")
        self.git("checkout", "-q", "-b", "autre", "HEAD~1")
        self.preparer("c.txt", journal=False)
        self.ecrire("Documentation/journal/2026-01-02_0306_c.md")
        self.git("add", "-A")
        self.accepte(self.commit())
        self.refuse(self.git("merge", "--no-edit", "-m", "Merge branch 'claude/x'", "essai", ok=False), "Mention interdite")
        self.accepte(self.commit("Merge branch 'essai'"))

    def test_fusion_avec_conflit(self):
        self.preparer("a.txt", "un\n")
        self.accepte(self.commit())
        self.ecrire("a.txt", "deux\n", self.worktree)
        self.ecrire("Documentation/journal/2026-01-02_0305_b.md", cwd=self.worktree)
        self.git("add", "-A", cwd=self.worktree)
        self.accepte(self.commit(cwd=self.worktree))
        self.assertNotEqual(self.git("merge", "essai", ok=False).returncode, 0)
        self.ecrire("a.txt", "résolu\n")
        self.git("add", "a.txt")
        self.accepte(self.git("commit", "--no-edit", ok=False))

    def test_fusion_avec_secret_refusee(self):
        self.preparer("a.txt")
        self.accepte(self.commit())
        self.ecrire("cle.pem", cwd=self.worktree)
        self.git("add", "-A", cwd=self.worktree)
        self.git("-c", "core.hooksPath=/dev/null", "commit", "-q", "-m", "x", cwd=self.worktree)
        self.refuse(self.git("merge", "--no-edit", "essai", ok=False), "cle.pem")


if __name__ == "__main__":
    unittest.main()
