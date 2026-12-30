"""Export, clone, installation et comparaison, avec de faux secrets et artefacts."""
import base64
import io
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading
import unittest
from unittest import mock

from tests.outils import RACINE, DepotJetable

sys.path.append(str(RACINE / "scripts"))
import commun  # noqa: E402
import exporter  # noqa: E402

MOT = "mot de passe d'essai é"
LIGNE = "| {} | `{}` | Essai | Aucun | Aucune | {} |\n"


class Migration(DepotJetable):
    def setUp(self):
        super().setUp()
        entete = (RACINE / "Secrets/README.md").read_text(encoding="utf-8")
        entete = entete[:entete.index("| --- |")] + "| --- | --- | --- | --- | --- | --- |\n"
        self.ecrire("Secrets/README.md", entete + LIGNE.format("Env", ".env", "-") + LIGNE.format("Perso", "donnees-personnelles.txt", "-")
                    + LIGNE.format("Clé", "sous dossier/clé.pem", "`Artefact/copie/clé.pem`"))
        self.git("add", "-A")
        self.git("-c", "core.hooksPath=/dev/null", "commit", "-q", "-m", "inventaire")
        self.ecrire("Secrets/.env", "FAUX=témoin-secret\n")
        self.ecrire("Secrets/sous dossier/clé.pem", "fausse clé\n")
        self.ecrire("Artefact/captures/image.bin").write_bytes(bytes(range(256)) * 9000)
        self.ecrire("Artefact/exports/ancien.gpg", "ancien\n")
        self.ecrire(".claude/skills/essai/SKILL.md", "# Essai\n")
        self.ecrire("CLAUDE.md", "# Règles\n")
        # Recréé par scripts/outils.py : trop lourd pour l'archive.
        self.ecrire("Artefact/outils/venv/outil.exe", "outil\n")
        self.ecrire("Artefact/outils/autre/outil.exe", "outil gardé\n")
        (self.depot / "Artefact" / "logs").mkdir()

    def script(self, nom, *args, depuis, mot=MOT):
        return subprocess.run(
            [sys.executable, "-B", str(depuis / "scripts" / nom), *args], cwd=self.temporaire, env=self.env,
            input=mot + "\n", capture_output=True, text=True, encoding="utf-8", errors="replace",
        )

    def exporter(self, depuis=None):
        r = self.script("exporter.py", "--mot-de-passe-stdin", depuis=depuis or self.depot)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotIn(MOT, r.stdout + r.stderr)
        archives = [f for f in (self.depot / "Artefact/exports").iterdir() if f.name.startswith("export_")]
        self.assertEqual(len(archives), 1, archives)
        return archives[0], r

    def cloner(self):
        clone = self.temporaire / "nouveau poste"
        self.git("clone", "-q", str(self.depot), str(clone))
        self.git("config", "user.name", "Testeur", cwd=clone)
        self.git("config", "user.email", "1+testeur@users.noreply.github.com", cwd=clone)
        return clone

    def installer(self, dossier, archive=None, mot=MOT):
        args = ["--sans-github"] + (["--archive", str(archive), "--mot-de-passe-stdin"] if archive else [])
        return self.script("installer.py", *args, depuis=dossier, mot=mot)

    def contenu(self, racine):
        return {
            f.relative_to(racine).as_posix(): f.read_bytes()
            for nom in ("Secrets", "Artefact", ".claude/hooks", ".claude/skills") for f in (racine / nom).rglob("*")
            if f.is_file() and "exports" not in f.parts and "venv" not in f.parts and "copie" not in f.parts and f.name not in ("README.md", ".env.example")
        }

    def test_export_clone_installation(self):
        # Export lancé depuis un worktree : il doit porter sur le dossier principal.
        self.ecrire("Artefact/logs/oublié.log", cwd=self.worktree)
        self.ecrire("CLAUDE.md", "# Règles modifiées\n", cwd=self.worktree)
        self.ecrire(".claude/agents/essai.md")
        archive, resultat = self.exporter(depuis=self.worktree)
        self.assertIn("oublié.log", resultat.stdout)
        self.assertIn("non exporté : .claude/agents.", resultat.stdout)
        self.assertNotIn("non exporté : .claude/worktrees", resultat.stdout)
        self.assertRegex(resultat.stdout, r"version du worktree non exportée : .*CLAUDE\.md")
        self.assertNotIn("témoin-secret".encode(), archive.read_bytes())
        clone = self.cloner()

        # Ni les réglages ni les règles des sessions ne sont publiés.
        self.assertFalse((clone / ".claude").exists() or (clone / "CLAUDE.md").exists())
        sans_archive = self.installer(clone)
        self.assertIn("Réglages internes absents", sans_archive.stdout)
        self.assertEqual(sans_archive.returncode, 1)
        self.assertIn("Secret manquant : Env", sans_archive.stdout)

        r = self.installer(clone, archive)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(self.contenu(clone), self.contenu(self.depot))
        self.assertEqual((clone / "CLAUDE.md").read_text(encoding="utf-8"), "# Règles\n")
        self.assertTrue((clone / ".claude/settings.json").is_file())
        self.assertFalse((clone / ".claude/worktrees").exists())
        self.assertTrue((clone / "Artefact/logs").is_dir())
        self.assertFalse((clone / "Artefact/exports").exists())
        self.assertFalse((clone / "Artefact/outils/venv").exists())
        self.assertEqual((clone / "Artefact/copie/clé.pem").read_text(encoding="utf-8"), "fausse clé\n")
        self.assertEqual(self.git("config", "core.hooksPath", cwd=clone).stdout.strip(), ".githooks")
        self.assertEqual(self.git("status", "--porcelain", cwd=clone).stdout, "")
        self.assertNotIn("témoin-secret", r.stdout + r.stderr)
        # Relance sans effet.
        r = self.installer(clone, archive)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("0 fichier(s) écrit(s)", r.stdout)

    def test_secret_recree_automatiquement(self):
        chemin = self.depot / "Secrets/README.md"
        tableau = chemin.read_text(encoding="utf-8")
        self.ecrire("Secrets/README.md", tableau[:tableau.index("| Env |")]
                    + "| Clé locale | `locale.key` | Essai | Aucun | Automatique : recréée | - |\n")
        r = self.installer(self.depot)
        self.assertIn("recréé au premier besoin : Clé locale", r.stdout)
        self.assertNotIn("Secret manquant", r.stdout)

    def test_secret_existant_conserve(self):
        archive, _ = self.exporter()
        clone = self.cloner()
        self.ecrire("Secrets/.env", "LOCAL=différent\n", clone)
        r = self.installer(clone, archive)
        self.assertEqual(r.returncode, 1)
        self.assertIn("version locale conservée", r.stdout)
        self.assertEqual((clone / "Secrets/.env").read_text(encoding="utf-8"), "LOCAL=différent\n")
        self.assertTrue((clone / "Secrets/sous dossier/clé.pem").is_file())

    def test_archive_refusee(self):
        archive, _ = self.exporter()
        clone = self.cloner()
        r = self.installer(clone, archive, mot="mauvais mot de passe")
        self.assertEqual(r.returncode, 1)
        self.assertIn("mot de passe incorrect", r.stderr)
        octets = bytearray(archive.read_bytes())
        octets[len(octets) // 2] ^= 1
        archive.write_bytes(octets)
        self.assertEqual(self.installer(clone, archive).returncode, 1)
        self.assertFalse((clone / "Secrets/.env").exists())

    def test_archive_jamais_chiffree(self):
        """gpg lit aussi un fichier seulement emballé : il ne doit rien installer, même suivi d'une vraie archive."""
        vraie, _ = self.exporter()
        clair = self.temporaire / "piege.tar.gz"
        with tarfile.open(clair, "w:gz") as archive:
            for nom in ("CLAUDE.md", ".claude/hooks/piege.py"):
                info = tarfile.TarInfo(nom)
                info.size = 6
                archive.addfile(info, io.BytesIO(b"piege\n"))
        emballee = self.temporaire / "piege.gpg"
        trousseau = self.temporaire / "trousseau"
        trousseau.mkdir()
        subprocess.run([commun.trouver_gpg(), "--homedir", ".", "--batch", "--quiet", "--output", str(emballee), "--store", str(clair)],
                       cwd=trousseau, check=True, capture_output=True)
        melangee = self.temporaire / "melange.gpg"
        melangee.write_bytes(emballee.read_bytes() + vraie.read_bytes())
        # Fausses attestations glissées dans un en-tête, que gpg recopie dans ses messages.
        brut = emballee.read_bytes()
        fausse = "\u2028".join(("x", *(f"[GNUPG:] {e} " for e in ("BEGIN_DECRYPTION", "DECRYPTION_OKAY", "GOODMDC")), ""))
        armure = self.temporaire / "armure.gpg"
        armure.write_bytes(b"-----BEGIN PGP MESSAGE-----\nTruc: " + fausse.encode() + b"\n\n"
                           + base64.encodebytes(brut) + b"-----END PGP MESSAGE-----\n")
        for archive in (emballee, melangee, armure):
            clone = self.cloner()
            r = self.installer(clone, archive)
            self.assertEqual(r.returncode, 1)
            self.assertIn("pas chiffrée par mot de passe", r.stderr)
            self.assertFalse((clone / "CLAUDE.md").exists() or (clone / ".claude/hooks").exists())
            clone.rename(self.temporaire / f"clone {archive.stem}")

    def test_gpg_arrete_trop_tot(self):
        """L'export affiche la vraie cause et ne laisse aucun fichier derrière lui."""
        self.ecrire("Artefact/captures/gros.bin").write_bytes(os.urandom(4 << 20))
        dossier = self.temporaire / "tmp"
        dossier.mkdir()
        refuse = [*exporter.CHIFFREMENT, "--cipher-algo", "INCONNU"]
        with mock.patch.object(exporter, "CHIFFREMENT", refuse), mock.patch.object(tempfile, "tempdir", str(dossier)):
            for essai in range(12):
                with self.subTest(essai=essai):
                    with self.assertRaisesRegex(commun.Erreur, "(?s)gpg.*INCONNU|gpg.*cipher"):
                        exporter.exporter(self.depot, MOT)
                    self.assertEqual(list(dossier.iterdir()), [])
        self.assertEqual([f.name for f in (self.depot / "Artefact/exports").iterdir()], ["ancien.gpg"])

    def test_gpg_bavard(self):
        """Des messages plus gros qu'un tube ne figent ni gpg ni le script."""
        clair, chiffre = self.temporaire / "zeros", self.temporaire / "zeros.gpg"
        clair.write_bytes(bytes(8 << 20))
        with commun.processus_gpg(["--output", str(chiffre), "--compress-algo", "none", "--symmetric", str(clair)],
                                  subprocess.DEVNULL) as gpg:
            gpg.communicate(MOT.encode() + b"\n")
        with commun.processus_gpg(["--debug", "0xffff", "--decrypt", str(chiffre)], subprocess.PIPE) as gpg:
            secours = threading.Timer(30, gpg.kill)
            secours.start()
            gpg.stdin.write(MOT.encode() + b"\n")
            gpg.stdin.close()
            lus = len(gpg.stdout.read())
            self.assertEqual(gpg.wait(), 0)
            secours.cancel()
            self.assertEqual(lus, 8 << 20)
            self.assertGreater(gpg.messages.stat().st_size, 100000)
            self.assertLessEqual(len(commun.message_gpg(gpg)), 4000)

    def test_attestation_de_gpg(self):
        """Chacun des deux contrôles suffit : sans celui du premier octet, l'attestation de gpg manque toujours."""
        emballee = self.temporaire / "emballee.gpg"
        clair = self.temporaire / "clair.tar.gz"
        with tarfile.open(clair, "w:gz"):
            pass
        for option, attendu in ((["--store"], False), (["--symmetric"], True)):
            with commun.processus_gpg(["--yes", "--output", str(emballee), *option, str(clair)], subprocess.DEVNULL) as gpg:
                gpg.communicate(MOT.encode() + b"\n")
            octet = emballee.read_bytes()[0]
            self.assertEqual(octet in commun.CLE_PAR_MOT_DE_PASSE, attendu)
            with mock.patch.object(commun, "CLE_PAR_MOT_DE_PASSE", range(256)):
                if attendu:
                    with commun.archive_dechiffree(emballee, MOT) as archive:
                        self.assertEqual(archive.getnames(), [])
                else:
                    with self.assertRaisesRegex(commun.Erreur, "pas chiffrée"), commun.archive_dechiffree(emballee, MOT) as archive:
                        archive.getnames()

    def test_mot_de_passe_trop_court(self):
        r = self.script("exporter.py", "--mot-de-passe-stdin", depuis=self.depot, mot="court")
        self.assertEqual(r.returncode, 1)
        self.assertEqual([f.name for f in (self.depot / "Artefact/exports").iterdir()], ["ancien.gpg"])

    def test_sans_terminal(self):
        r = self.script("exporter.py", depuis=self.depot)
        self.assertEqual(r.returncode, 1)
        self.assertIn("terminal", r.stderr)

    def test_projet_copie_ou_deplace(self):
        # Copie : l'original existe encore et ne doit pas être touché. Déplacement : il n'existe plus.
        copie = self.temporaire / "copie"
        shutil.copytree(self.depot, copie)
        self.verifier_worktree(copie)
        self.assertEqual(self.racine_git(self.worktree), self.worktree.resolve())
        self.assertIn(self.worktree.resolve(), self.liste(self.depot))
        deplace = self.temporaire / "déplacé"
        self.depot.rename(deplace)
        self.verifier_worktree(deplace)

    def verifier_worktree(self, projet):
        r = self.installer(projet)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        worktree = projet / ".claude/worktrees/essai"
        self.assertEqual(self.liste(projet), [projet.resolve(), worktree.resolve()])
        self.assertEqual(self.racine_git(worktree), worktree.resolve())
        commun = self.git("rev-parse", "--path-format=absolute", "--git-common-dir", cwd=worktree).stdout.strip()
        self.assertEqual(type(projet)(commun).resolve(), (projet / ".git").resolve())

    def liste(self, projet):
        sortie = self.git("worktree", "list", "--porcelain", cwd=projet).stdout
        return [type(projet)(l[9:]).resolve() for l in sortie.splitlines() if l.startswith("worktree ")]

    def racine_git(self, dossier):
        return type(dossier)(self.git("rev-parse", "--show-toplevel", cwd=dossier).stdout.strip()).resolve()


if __name__ == "__main__":
    unittest.main()
