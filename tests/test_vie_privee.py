"""Données personnelles : refusées à chaque étape, commit, push, GitHub et programmes compilés."""
import subprocess
import sys
import unittest

from tests.outils import CORPS, RACINE
from tests.test_hooks_claude import HooksClaude
from tests.test_publication import DEV, Publication

sys.path.append(str(RACINE / "scripts"))
from vie_privee import binaire_personnel, contenu_personnel, donnee_personnelle, noms_du_poste  # noqa: E402

lancer_hook = HooksClaude.lancer
R = "--repo mxtght/eden-emulator"
JOURNAL = "Documentation/journal/2026-01-01_0000_essai.md"


class Fonctions(unittest.TestCase):
    def test_binaire(self):
        for contenu, attendu in (
            (b"\0\1 C:\\Zorglub\\x", True), (b"\0" + "Zorglub".encode("utf-16-le") + b"\0\0", True),
            (b"\0" + "xzorglub".encode("utf-16-le"), False), (b"\0zorglubs", False), (b"\0rien", False),
        ):
            with self.subTest(contenu=contenu):
                self.assertEqual(bool(binaire_personnel(contenu, {"zorglub"})), attendu)

    def test_binaire_accents(self):
        for mot in ("zôrglüb", "ZÔRGLÜB", "Zo\u0302rglub"):
            for codage in ("utf-8", "utf-16-le", "cp1252", "cp850"):
                if "\u0302" in mot and codage.startswith("cp"):
                    continue
                for debut in (b"\0", b"\0\0"):
                    with self.subTest(mot=mot, codage=codage, debut=debut):
                        self.assertTrue(binaire_personnel(debut + mot.encode(codage) + b"\0\0", {"zorglub"}))

    def test_texte_ancien(self):
        for codage in ("cp1252", "cp850"):
            self.assertTrue(contenu_personnel("note de zôrglüb\n".encode(codage), {"zorglub"}), codage)
        self.assertFalse(contenu_personnel("été\n".encode("cp1252"), {"zorglub"}))

    def test_termes_composes_et_utf16(self):
        noms = {"jean zorglub"}
        for texte in ("Jean.Zorglub", "jean  zorglub", "JEAN-ZORGLUB"):
            with self.subTest(texte=texte):
                self.assertTrue(donnee_personnelle(texte, noms))
                for codage in ("utf-8", "utf-16-le"):
                    self.assertTrue(binaire_personnel(b"\0\0" + texte.encode(codage) + b"\0\0", noms))
        self.assertFalse(binaire_personnel(b"\0jean\0zorglub\0", noms))
        adresse = "quelqu.un" + "@" + "fournisseur.fr"
        self.assertTrue(binaire_personnel(adresse.encode("utf-16"), noms))
        self.assertFalse(binaire_personnel("rien à signaler".encode("utf-16"), noms))

    def test_depot_reel(self):
        """Audit de tout ce que nous avons ajouté à Eden : contenu, binaires et noms de fichiers."""
        def git(*args):
            return subprocess.run(["git", *args], cwd=RACINE, check=True, stdout=subprocess.PIPE).stdout

        noms = noms_du_poste(RACINE)
        base = git("merge-base", "HEAD", "refs/remotes/upstream/master").decode().strip()
        fautes, courant = [], "?"
        for nom in filter(None, git("diff", "--name-only", "--no-renames", "--diff-filter=d", "-z", base).decode().split("\0")):
            contenu = (RACINE / nom).read_bytes()
            if donnee_personnelle(nom, noms) or contenu_personnel(contenu, noms):
                fautes.append(nom)
        for ligne in git("diff", "--no-renames", "--no-ext-diff", "--unified=0", base).decode("utf-8", "replace").split("\n"):
            if ligne.startswith("+++ "):
                courant = ligne[6:]
            elif ligne.startswith("+") and donnee_personnelle(ligne[1:], noms):
                fautes.append(courant)
        self.assertEqual(sorted(set(fautes)), [])


class ViePrivee(Publication):
    def commit(self, chemin="a.txt", contenu=b"rien\n", message=f"feat: ajouter un essai\n\n{CORPS}"):
        self.ecrire(JOURNAL)
        (self.depot / chemin).parent.mkdir(parents=True, exist_ok=True)
        (self.depot / chemin).write_bytes(contenu)
        self.git("add", "-A")
        return self.git("commit", "-q", "-m", message, ok=False)

    def test_commit(self):
        for cas in (
            {"contenu": "Merci à Zôrglub.\n".encode()}, {"contenu": b"prenom.fictif\n"},
            {"chemin": "zorglub.txt"}, {"chemin": "image.png", "contenu": b"\x89PNG\0 par Zorglub"},
            {"message": f"feat: ajouter un essai\n\n{CORPS} Demande de Zorglub."},
        ):
            with self.subTest(cas=cas):
                self.refuse(self.commit(**cas), "personnel")
                self.git("reset", "-q", "--hard")
                self.git("clean", "-qfd")
        self.accepte(self.commit(chemin="image.png", contenu=b"\x89PNG\0 neutre"))

    def test_liste_absente(self):
        (self.depot / "Secrets/donnees-personnelles.txt").unlink()
        self.refuse(self.commit(), "donnees-personnelles.txt est absent")
        self.refuse(self.pousser(DEV, distant=self.origine, sha=self.commiter("b.txt")), "donnees-personnelles.txt est absent")

    def test_push_de_commits_sans_hooks(self):
        self.commiter("image.png", "\0 zorglub")
        self.refuse(self.pousser(DEV, distant=self.origine), "fichier binaire")
        self.git("reset", "-q", "--hard", self.origine)
        # Fusion dont le résultat contient une ligne absente des deux parents.
        self.commiter("a.txt", "gauche\n")
        self.git("checkout", "-q", "-b", "autre", self.origine)
        self.commiter("a.txt", "droite\n")
        self.git("checkout", "-q", DEV)
        self.git("merge", "-q", "--no-commit", "autre", ok=False)
        self.commiter("a.txt", "gauche\ndroite\nzorglub\n", message=f"feat: fusionner\n\n{CORPS}")
        self.assertEqual(len(self.git("show", "-s", "--format=%P").stdout.split()), 2)
        self.refuse(self.pousser(DEV, distant=self.origine), "personnel")

    def test_github(self):
        self.ecrire("propre.md", "Rien.\n")
        self.ecrire("fuite.md", "Rien.\nMerci Zorglub.\n")
        for commande, code in (
            (f"gh pr comment 3 {R} --body 'vu par Zorglub'", 2), (f"gh pr comment 3 {R} --body-file fuite.md", 2),
            (f"gh pr comment 3 {R} --body-file propre.md", 0), (f"gh pr comment 3 {R} --body-file absent.md", 2),
            # Le fichier contrôlé doit être celui qui part : rien d'autre dans la commande.
            (f"echo zorglub > propre.md; gh pr comment 3 {R} --body-file propre.md", 2),
            (f"cat > propre.md <<'E'\nzorglub\nE\ngh pr comment 3 {R} --body-file propre.md", 2),
            (f"cp fuite.md propre.md && gh pr comment 3 {R} --body-file propre.md", 2),
            (f'cd "$D" && gh pr comment 3 {R} --body-file propre.md', 2),
            (f"cd - && gh pr create {R} --base cloud-sync-test --head cloud-sync-dev -t x --body-file propre.md", 2),
            (f"bash -c 'cp fuite.md propre.md; gh pr comment 3 {R} --body-file propre.md'", 2),
            (f"cp fuite.md propre.md; gh api repos/mxtght/eden-emulator/issues/3/comments -F body=@propre.md", 2),
            (f"gh api repos/mxtght/eden-emulator/issues/3/comments -F body=@propre.md", 0),
            ("gh api repos/mxtght/eden-emulator/issues/3/comments -f body='Zorglub : curl -d fichier=@a'", 2),
            ("gh api repos/mxtght/eden-emulator/issues/3/comments -F body='Zorglub : curl -d fichier=@a'", 2),
            (f"nouveau-lanceur gh pr comment 3 {R} --body-file fuite.md", 2),
            (f"nouveau-lanceur gh pr create {R} --base cloud-sync-test --head cloud-sync-dev -t x --body 'Merci Zorglub'", 2),
            (f"env -C autre gh pr comment 3 {R} --body-file propre.md", 2),
            (f"pwsh -WorkingDirectory autre -Command 'gh pr comment 3 {R} --body-file propre.md'", 2),
            (f"gh pr comment 3 {R} --body-file -", 2), (f'gh pr comment 3 {R} --body "$(cat fuite.md)"', 2),
            (f'gh pr comment 3 {R} --body "`cat fuite.md`"', 2), (f"gh pr comment 3 {R} --body `cat fuite.md`", 2),
            (f"gh pr comment 3 {R} --body 'appelle Commit() une fois'", 0),
            (f'gh pr comment 3 {R} --body "$TEXTE"', 2), (f"gh pr edit 3 {R} --title 'Zorglub'", 2),
            ("gh api repos/mxtght/eden-emulator/issues/3/comments -f body=zorglub", 2),
            ("gh api repos/mxtght/eden-emulator/issues/3/comments -F body=@fuite.md", 2),
            ("gh api repos/mxtght/eden-emulator/issues/3/comments --input fuite.md", 2),
            ("gh release upload v1 eden.exe", 2),
        ):
            with self.subTest(commande=commande):
                resultat = lancer_hook(self, "PreToolUse", {"tool_name": "Bash", "tool_input": {"command": commande}})
                self.assertEqual(resultat.returncode, code, resultat.stderr)


# Les tests hérités sont déjà lancés par test_publication.
for _nom in [n for n in dir(Publication) if n.startswith("test_")]:
    if _nom not in vars(ViePrivee):
        setattr(ViePrivee, _nom, None)
del HooksClaude, Publication  # Sinon la découverte des tests les relancerait dans ce module.
