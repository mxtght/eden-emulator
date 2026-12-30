"""Installateur Windows : contrôles faits avant de le fabriquer."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "scripts"))
import creer_installateur  # noqa: E402

COMMIT = "0123456789abcdef"


class Revision(unittest.TestCase):
    def test_revision(self):
        verifier = creer_installateur.verifier_revision
        verifier(b"..0123456789-agent/x..", COMMIT, "0.1.0-essai1")
        verifier(b"..0123456789-cloud-sync-main..", COMMIT, "0.1.0")
        for contenu, version in ((b"..aaaaaaaaaa-agent/x..", "0.1.0-essai1"), (b"..0123456789-agent/x..", "0.1.0")):
            with self.assertRaises(creer_installateur.Refus):
                verifier(contenu, COMMIT, version)

    def test_compilation(self):
        verifier = creer_installateur.verifier_compilation
        verifier("", "A:STRING=x\nYUZU_BUILD_PRESET:STRING=custom\n")
        for modifications, cache in ((" M src/a.cpp", "YUZU_BUILD_PRESET:STRING=custom"), ("", "YUZU_BUILD_PRESET:STRING=native"),
                                     ("", "YUZU_BUILD_PRESET:STRING=custom\nCMAKE_CXX_FLAGS:STRING=-march=native"),
                                     ("", "YUZU_BUILD_PRESET:STRING=custom\nCMAKE_CXX_FLAGS:STRING=/O2 -mavx2"), ("", "")):
            with self.assertRaises(creer_installateur.Refus):
                verifier(modifications, cache)


if __name__ == "__main__":
    unittest.main()
