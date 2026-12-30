"""Hook pre-push et rapports de validation, avec un faux compilateur et sans réseau."""
import json
import subprocess
import sys
import unittest

from tests.outils import CORPS, DepotJetable

sys.path.append(str(__import__("pathlib").Path(__file__).resolve().parents[1] / "scripts"))
from validation import URL_EDEN, URL_FORK  # noqa: E402

ZERO = "0" * 40
EDEN, DEV, TEST, MAIN = "eden-main", "cloud-sync-dev", "cloud-sync-test", "main"
COMPILATEUR = '''import json, os, sys
from pathlib import Path
r = json.loads(Path(__file__).with_name("faux.json").read_text(encoding="utf-8"))
if "--essai" in sys.argv: r = r["essais"][sys.argv[sys.argv.index("--essai") + 1]]
Path(sys.argv[sys.argv.index("--resultats") + 1]).write_text(json.dumps(r), encoding="utf-8")
sys.exit(r.get("code", 0))
'''


def resultat(reussis=10, echecs=0, ignores=0, code=0, compilation="réussie"):
    suite = {"nom": "eden", "reussis": reussis, "echecs": echecs, "ignores": ignores, "code": 1 if echecs else 0,
             "liste_echecs": ["test fautif"] * echecs}
    return {"compilation": compilation, "code": code, "suites": [suite]}


class Publication(DepotJetable):
    def setUp(self):
        super().setUp()
        self.git("branch", "-m", "principal", DEV)
        self.git("remote", "add", "origin", URL_FORK)
        # Faux Eden local à la place du vrai dépôt d'origine.
        eden = self.temporaire / "eden.git"
        self.git("clone", "-q", "--bare", str(self.depot), str(eden))
        self.git("update-ref", "refs/heads/master", "HEAD", cwd=eden)
        self.env.update(GIT_CONFIG_COUNT="1", GIT_CONFIG_KEY_0=f"url.{eden.as_uri()}.insteadOf", GIT_CONFIG_VALUE_0=URL_EDEN)
        self.origine = self.sha()

    def sha(self, revision="HEAD"):
        return self.git("rev-parse", revision).stdout.strip()

    def commiter(self, chemin, texte="contenu\n", message=None, hooks=False):
        self.ecrire(chemin, texte)
        self.git("add", "-f", "--", chemin)
        args = [] if hooks else ["-c", "core.hooksPath=/dev/null"]
        self.git(*args, "commit", "-q", "-m", message or f"feat: ajouter {chemin.split('/')[-1]}\n\n{CORPS}")
        return self.sha()

    def pousser(self, branche, sha=None, distant=ZERO, nom="origin", url=URL_FORK, ref=None):
        ligne = f"refs/heads/x {sha or self.sha()} {ref or 'refs/heads/' + branche} {distant}\n"
        return subprocess.run(
            [sys.executable, "-B", ".githooks/pre_push.py", nom, url], cwd=self.depot, env=self.env, input=ligne,
            capture_output=True, text=True, encoding="utf-8", errors="replace",
        )

    def accepte(self, r):
        self.assertEqual(r.returncode, 0, r.stderr)

    def refuse(self, r, extrait):
        self.assertNotEqual(r.returncode, 0, "aurait dû être refusé")
        self.assertIn(extrait, r.stderr + r.stdout)

    def installer_faux_compilateur(self, **options):
        self.ecrire("scripts/compiler.py", COMPILATEUR)
        self.ecrire("Documentation/reference/tests.json", '{"suites": {"eden": 10}}')
        return self.resultats(**options)

    def resultats(self, essais=None, **options):
        r = resultat(**options)
        r["essais"] = {n: resultat(2) for n in ("perte_donnees", "restauration")} | (essais or {})
        self.ecrire("scripts/faux.json", json.dumps(r))
        self.git("add", "-A")
        self.git("-c", "core.hooksPath=/dev/null", "commit", "-q", "--allow-empty", "-m", f"test: régler\n\n{CORPS}")
        return self.sha()

    def valider(self, *args):
        return subprocess.run(
            [sys.executable, "-B", "scripts/valider.py", *args], cwd=self.depot, env=self.env, capture_output=True,
            text=True, encoding="utf-8", errors="replace",
        )

    def rapport(self, sha, cible):
        return self.depot / "Artefact/validations" / f"{sha}_{cible}.json"

    def test_destinations(self):
        sha = self.commiter("Documentation/a.md")
        self.accepte(self.pousser(DEV))
        self.refuse(self.pousser(DEV, nom="upstream", url=URL_EDEN), "destination interdite")
        self.refuse(self.pousser(DEV, url="https://github.com/mxtght/autre.git"), "destination interdite")
        self.refuse(self.pousser("agent/x"), "n'est pas publiable")
        self.refuse(self.pousser(DEV, ref="refs/tags/v1"), "n'est pas publiable")
        self.refuse(self.pousser(DEV, sha=ZERO, distant=sha), "suppression")
        self.refuse(self.pousser(DEV, sha=self.origine, distant=sha), "push forcé")
        self.refuse(self.pousser(DEV, distant="1" * 40), "a avancé sur le fork")

    def test_copie_eden(self):
        self.accepte(self.pousser(EDEN, sha=self.origine))
        self.refuse(self.pousser("master", sha=self.origine), "n'est pas publiable")
        self.refuse(self.pousser(EDEN, sha=self.commiter("Documentation/a.md")), "copie exacte")

    def test_branches_protegees(self):
        sha = self.commiter("Documentation/a.md")
        for branche in (TEST, MAIN):
            self.accepte(self.pousser(branche))
            self.refuse(self.pousser(branche, sha=self.origine), "même point")
            self.refuse(self.pousser(branche, distant=self.origine), "par une PR validée")
        self.assertNotEqual(sha, self.origine)

    def test_commits_non_conformes(self):
        base = self.sha()
        for chemin, texte, message, extrait in (
            ("a.txt", "p@" + "fournisseur.fr\n", None, "adresse e-mail"),
            ("Artefact/x.log", "x\n", None, "fichier interdit"),
            ("Secrets/cle.pfx", "\0x", None, "fichier interdit"), ("Artefact/sauve.bin", "\0x", None, "fichier interdit"),
            ("Secrets/clé.txt", "x\n", None, "fichier interdit"), (".claude/x.md", "x\n", None, "fichier interdit"),
            ("CLAUDE.md", "x\n", None, "fichier interdit"), ("CLAUDE.md.bak", "x\n", None, "fichier interdit"),
            ("docs/CLAUDE.local.md", "x\n", None, "fichier interdit"), ("src/.claude/x.json", "x\n", None, "fichier interdit"), ("a/clé.pfx", "\0x", None, "fichier interdit"),
            ("a.txt", "++ AKIA" + "Q" * 16 + "\n", None, "clé AWS"), ("a.txt", "++ p@" + "fournisseur.fr\n", None, "adresse e-mail"),
            ("a.txt", "AKIA" + "Q" * 16 + "\n", None, "clé AWS"),
            ("a.txt", "x\n", "feat: x\n\nCo-Authored-By: Claude", "mention interdite"),
        ):
            with self.subTest(extrait=extrait):
                self.commiter(chemin, texte, message)
                # Retiré ensuite : l'historique publié le contiendrait quand même.
                self.git("rm", "-q", "-f", chemin)
                self.git("-c", "core.hooksPath=/dev/null", "commit", "-q", "-m", f"fix: retirer\n\n{CORPS}")
                self.refuse(self.pousser(DEV), extrait)
                self.git("reset", "-q", "--hard", base)

    def test_dossiers_interdits(self):
        """Sous-dépôts et fusions compris. Retirer un fichier interdit reste permis."""
        base = self.sha()
        def forcer(chemin):
            self.git("update-index", "--add", "--cacheinfo", f"160000,{'1' * 40},{chemin}")
            self.git("-c", "core.hooksPath=/dev/null", "commit", "-q", "-m", f"feat: essai\n\n{CORPS}")
        for chemin in ("Artefact/outils/depot", "Secrets/depot", "a/x.key"):
            with self.subTest(chemin=chemin):
                forcer(chemin)
                self.refuse(self.pousser(DEV, distant=self.origine), "fichier interdit")
                self.git("reset", "-q", "--hard", base)
        self.commiter("Secrets/ancien.bin", "\0x")
        avant = self.sha()
        self.git("rm", "-q", "-f", "Secrets/ancien.bin")
        self.git("-c", "core.hooksPath=/dev/null", "commit", "-q", "-m", f"fix: retirer\n\n{CORPS}")
        self.git("update-ref", f"refs/remotes/origin/{DEV}", avant)
        self.accepte(self.pousser(DEV, distant=avant))
        self.git("update-ref", "-d", f"refs/remotes/origin/{DEV}")
        # Fusion qui ajoute elle-même le fichier, absent de ses deux parents.
        self.git("reset", "-q", "--hard", base)
        self.git("checkout", "-q", "-b", "autre")
        self.commiter("Documentation/b.md")
        self.git("checkout", "-q", DEV)
        self.commiter("Documentation/c.md")
        self.git("-c", "core.hooksPath=/dev/null", "merge", "-q", "--no-commit", "--no-ff", "autre")
        self.ecrire("Secrets/fusion.bin", "\0x")
        self.git("add", "-f", "Secrets/fusion.bin")
        self.git("-c", "core.hooksPath=/dev/null", "commit", "-q", "-m", f"feat: fusionner\n\n{CORPS}")
        self.refuse(self.pousser(DEV, distant=self.origine), "fichier interdit")

    def test_nom_illisible(self):
        """Un nom qui n'est pas en UTF-8 : le contenu du fichier ne pourrait pas être relu."""
        objet = subprocess.run(["git", "hash-object", "-w", "--stdin"], cwd=self.depot, env=self.env, input=b"\0x",
                               capture_output=True, check=True).stdout.strip()
        subprocess.run(["git", "update-index", "-z", "--index-info"], cwd=self.depot, env=self.env,
                       input=b"100644 " + objet + b"\tDocumentation/caf\xe9.png\0", capture_output=True, check=True)
        self.git("-c", "core.hooksPath=/dev/null", "commit", "-q", "-m", f"feat: essai\n\n{CORPS}")
        self.refuse(self.pousser(DEV, distant=self.origine), "nom de fichier illisible")

    def test_dev_exige_une_validation(self):
        self.commiter("src/a.cpp")
        self.refuse(self.pousser(DEV), "avant la compilation de référence")
        self.installer_faux_compilateur()
        self.refuse(self.pousser(DEV), "aucune validation")
        self.accepte(self.valider("tests", "--cible", DEV))
        self.accepte(self.pousser(DEV))
        self.commiter("Documentation/suite.md")
        self.accepte(self.pousser(DEV))
        self.commiter("src/b.cpp")
        self.refuse(self.pousser(DEV), "aucune validation")
        self.resultats(echecs=1)
        self.assertEqual(self.valider("tests", "--cible", DEV).returncode, 1)
        self.refuse(self.pousser(DEV), "test(s) en échec")

    def test_rapports(self):
        sha = self.installer_faux_compilateur()
        self.ecrire("oublié.txt")
        self.refuse(self.valider("tests", "--cible", TEST), "non commitées")
        (self.depot / "oublié.txt").unlink()
        self.refuse(self.valider("relecture", "--cible", TEST, "--agent", "a", "--verdict", "positif"), "aucun rapport")
        self.accepte(self.valider("tests", "--cible", TEST))
        self.refuse(self.valider("verifier", "--cible", TEST), "relecture absente")
        avis = ("--cible", TEST, "--agent", "relecteur")
        self.refuse(self.valider("relecture", *avis, "--verdict", "positif", "--probleme", "x"), "ne peut pas lister")
        self.accepte_ou_incomplet(self.valider("relecture", *avis, "--verdict", "positif", "--documentation", "a-jour"))
        self.refuse(self.valider("securite", *avis, "--verdict", "negatif", "--probleme", "fuite"), "sécurité négative")
        self.accepte(self.valider("securite", *avis, "--verdict", "positif"))
        self.accepte(self.valider("verifier", "--cible", TEST))
        resume = self.valider("resume", "--cible", TEST).stdout
        self.assertIn("POSITIF", resume)
        empreinte = json.loads(self.rapport(sha, TEST).read_text(encoding="utf-8"))["controles"]
        self.assertIn(f"empreinte `{empreinte}`", resume)
        self.ecrire(".claude/hooks/stop.py", "# modifié\n")
        self.accepte(self.valider("tests", "--cible", DEV))
        self.assertNotEqual(json.loads(self.rapport(sha, DEV).read_text(encoding="utf-8"))["controles"], empreinte)
        fichier = self.rapport(sha, TEST)
        fichier.write_text(fichier.read_text(encoding="utf-8").replace('"reussis": 10', '"reussis": 11'), encoding="utf-8")
        self.refuse(self.valider("verifier", "--cible", TEST), "modifié à la main")

    def accepte_ou_incomplet(self, r):
        self.assertIn("Avis enregistré", r.stdout, r.stderr)

    def test_ecarts_et_essais(self):
        avis = ("--agent", "relecteur", "--verdict", "positif")
        self.installer_faux_compilateur(reussis=8, ignores=1, essais={"restauration": resultat(1, echecs=1)})
        self.accepte(self.valider("tests", "--cible", MAIN))
        self.valider("securite", "--cible", MAIN, *avis)
        r = self.valider("relecture", "--cible", MAIN, *avis, "--documentation", "a-jour")
        for extrait in ("ignoré(s) sans justification", "nombre de tests baisse", "essai obligatoire non réussi : restauration"):
            self.refuse(r, extrait)
        r = self.valider("relecture", "--cible", MAIN, *avis, "--documentation", "a-jour", "--ignores-justifies", "a",
                         "--baisse-justifiee", "b")
        self.assertNotIn("justification", r.stdout)
        self.refuse(r, "restauration")


if __name__ == "__main__":
    unittest.main()
