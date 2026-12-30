"""Lancement de la suite d'Eden par scripts/compiler.py, avec un faux programme de tests."""
import os
import sys
import unittest
from unittest import mock

from tests.outils import RACINE

sys.path.append(str(RACINE / "scripts"))
import compiler  # noqa: E402

PROGRAMME = """
import sys, time
rapport = next(a for a in sys.argv if a.startswith("XML::out=")).split("=", 1)[1]
with open(rapport, "w", encoding="utf-8") as f:
    f.write('<Catch2TestRun><TestCase name="Premier"><OverallResult success="true"/></TestCase>')
    if "echec" in sys.argv:
        f.write('<TestCase name="Sauvegarde perdue"><OverallResult success="false"/></TestCase>')
    f.write('<TestCase name="Second">')
    f.flush()
    if "fige" in sys.argv or "echec" in sys.argv:
        time.sleep(60)
    f.write('<OverallResult success="true"/></TestCase></Catch2TestRun>')
"""


class SuiteEden(unittest.TestCase):
    def lancer(self, limite, filtre=None):
        with mock.patch.object(compiler, "programme_tests", lambda: [sys.executable, "-c", PROGRAMME]), \
                mock.patch.object(compiler, "LIMITE_TESTS", limite):
            return compiler.suite_eden(dict(os.environ), filtre)

    def test_suite_figee(self):
        """Un test figé est un échec qui porte son nom."""
        suite = self.lancer(12, "fige")
        self.assertEqual((suite["reussis"], suite["echecs"], suite["code"]), (1, 1, 1))
        self.assertIn("Second", suite["liste_echecs"][0])

    def test_echec_avant_le_blocage(self):
        """Un vrai échec survenu avant le blocage reste dans le rapport."""
        suite = self.lancer(12, "echec")
        self.assertEqual((suite["reussis"], suite["echecs"], suite["code"]), (1, 2, 1))
        self.assertEqual(suite["liste_echecs"][0], "Sauvegarde perdue")
        self.assertIn("Second", suite["liste_echecs"][1])

    def test_suite_normale(self):
        suite = self.lancer(60)
        self.assertEqual((suite["reussis"], suite["echecs"], suite["code"]), (2, 0, 0))


if __name__ == "__main__":
    unittest.main()
