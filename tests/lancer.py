"""Lance tous les tests en parallèle, un processus par test. Filtre facultatif : python tests/lancer.py fusion"""
import os
import subprocess
import sys
import time
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

RACINE = Path(__file__).resolve().parents[1]


def identifiants(suite):
    for element in suite:
        if isinstance(element, unittest.TestSuite):
            yield from identifiants(element)
        else:
            yield element.id()


def executer(test):
    return test, subprocess.run(
        [sys.executable, "-B", "-X", "utf8", "-m", "unittest", test], cwd=RACINE, stdin=subprocess.DEVNULL,
        capture_output=True, text=True, encoding="utf-8", errors="replace",
    )


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.path.insert(0, str(RACINE))
    if not (RACINE / ".claude" / "hooks").is_dir():
        sys.exit("Réglages internes absents (.claude/) : ils ne sont pas publiés. Les restaurer avec "
                 "« python scripts/installer.py --archive ... », puis relancer.")
    debut = time.monotonic()
    decouverts = identifiants(unittest.TestLoader().discover(str(RACINE / "tests"), top_level_dir=str(RACINE)))
    tests = [t for t in decouverts if all(filtre in t for filtre in sys.argv[1:])]
    if not tests:
        sys.exit("Aucun test trouvé.")
    # Les trois quarts des cœurs, pour laisser le poste utilisable.
    ouvriers = max(2, min(15, (os.cpu_count() or 2) * 3 // 4))
    echecs = 0
    with ThreadPoolExecutor(ouvriers) as groupe:
        for test, resultat in groupe.map(executer, tests):
            print("ok    " if resultat.returncode == 0 else "ÉCHEC ", test)
            if resultat.returncode:
                echecs += 1
                print(resultat.stderr)
    print(f"{len(tests)} tests, {echecs} échec(s), {time.monotonic() - debut:.0f} s")
    sys.exit(1 if echecs else 0)


if __name__ == "__main__":
    main()
