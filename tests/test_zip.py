"""Zip Windows : contrôles faits avant de le livrer, et contenu identique à celui d'Eden."""
import os
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

RACINE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(RACINE / "scripts"))
import creer_zip  # noqa: E402

BON = ("NIGHTLY_BUILD:BOOL=ON\nYUZU_STATIC_BUILD:BOOL=ON\nENABLE_UPDATE_CHECKER:BOOL=OFF\n"
       "CMAKE_C_FLAGS:STRING=-march=x86-64-v3 -fprofile-use=p\nCMAKE_CXX_FLAGS:STRING=-march=x86-64-v3 -fprofile-use=p\n")


class Zip(unittest.TestCase):
    def test_depot(self):
        etats = {"status": "", "rev-parse": "a" * 40}
        with mock.patch.object(creer_zip, "git", lambda commande, *_: etats[commande]):
            creer_zip.verifier_depot("a" * 40)
            with self.assertRaises(creer_zip.Refus):
                creer_zip.verifier_depot("b" * 40)
            etats["status"] = " M src/a.cpp"
            with self.assertRaises(creer_zip.Refus):
                creer_zip.verifier_depot("a" * 40)

    def test_options(self):
        creer_zip.verifier_options(BON)
        creer_zip.verifier_options(BON.replace("STATIC_BUILD:BOOL", "STATIC_BUILD:UNINITIALIZED"))
        for ancien, nouveau in (("NIGHTLY_BUILD:BOOL=ON", "NIGHTLY_BUILD:BOOL=OFF"), ("ENABLE_UPDATE_CHECKER:BOOL=OFF", "ENABLE_UPDATE_CHECKER:BOOL=ON"),
                                ("YUZU_STATIC_BUILD:BOOL=ON\n", ""), ("CXX_FLAGS:STRING=-march=x86-64-v3", "CXX_FLAGS:STRING=-march=native"),
                                ("C_FLAGS:STRING=-march=x86-64-v3 -f", "C_FLAGS:STRING=-march=x86-64-v3 -march=znver4 -f"),
                                ("CXX_FLAGS:STRING=-march=x86-64-v3 -fprofile-use=p", "CXX_FLAGS:STRING=-march=x86-64-v3")):
            self.assertIn(ancien, BON)
            with self.assertRaises(creer_zip.Refus, msg=nouveau):
                creer_zip.verifier_options(BON.replace(ancien, nouveau, 1))

    def test_imports(self):
        with tempfile.TemporaryDirectory() as dossier:
            systeme = Path(dossier)
            for nom in ("KERNEL32.dll", "MSVCP140.dll"):
                (systeme / nom).touch()
            creer_zip.verifier_imports("eden.exe", {"KERNEL32.dll", "api-ms-win-crt-heap-l1-1-0.dll"}, systeme)
            # MSVCP140 peut se trouver sur ce poste sans être dans un Windows neuf.
            for imports in ({"KERNEL32.dll", "MSVCP140.dll"}, {"libstdc++-6.dll"}, {"Qt6Core.dll"}, set()):
                with self.assertRaises(creer_zip.Refus, msg=imports):
                    creer_zip.verifier_imports("eden.exe", imports, systeme)

    def test_contenu(self):
        with tempfile.TemporaryDirectory() as dossier:
            binaires = Path(dossier) / "bin"
            (binaires / "user").mkdir(parents=True)
            for nom in ("eden.exe", "tests.exe"):
                (binaires / nom).write_bytes(b"MZ")
            with self.assertRaises(creer_zip.Refus):
                creer_zip.contenu_du_zip(binaires, RACINE)
            (binaires / "eden-cli.exe").write_bytes(b"MZ")
            noms = [nom for _, nom in creer_zip.contenu_du_zip(binaires, RACINE)]
            self.assertEqual({n for n in noms if "/" not in n}, {"eden.exe", "eden-cli.exe", "LICENSE.txt", "README.md"})
            self.assertEqual({n.split("/")[0] for n in noms if "/" in n}, {"LICENSES"})
            self.assertIn("LICENSES/GPL-3.0-or-later.txt", noms)

    def test_ecriture(self):
        with tempfile.TemporaryDirectory() as dossier:
            source, final = Path(dossier) / "eden.exe", Path(dossier) / "Eden.zip"
            source.write_bytes(b"MZ\0 nomfictif ")
            with self.assertRaises(creer_zip.Refus):
                creer_zip.ecrire_zip([(source, "eden.exe")], final, {"nomfictif"})
            self.assertEqual(os.listdir(dossier), ["eden.exe"])
            creer_zip.ecrire_zip([(source, "eden.exe")], final, {"autrenom"})
            with zipfile.ZipFile(final) as archive:
                self.assertEqual(archive.read("eden.exe"), source.read_bytes())
            with self.assertRaises(creer_zip.Refus):
                creer_zip.ecrire_zip([(source, "eden.exe")], final, set())


if __name__ == "__main__":
    unittest.main()
