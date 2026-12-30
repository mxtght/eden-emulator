"""Fonctions partagées par les hooks Git."""
import os
import subprocess
import sys


def preparer_sorties():
    for flux in (sys.stdout, sys.stderr):
        flux.reconfigure(encoding="utf-8", errors="replace")


def git(*args):
    """Sortie de git en octets ; lève une exception en cas d'échec (le hook bloque alors)."""
    return subprocess.run(
        ["git", *args], check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE
    ).stdout


def fusion_en_cours():
    chemin = git("rev-parse", "--git-path", "MERGE_HEAD").decode("utf-8").strip()
    return os.path.exists(chemin)


def refuser(titre, problemes):
    print(f"\nCOMMIT REFUSÉ ({titre})", file=sys.stderr)
    for probleme in problemes:
        print(f"  - {probleme}", file=sys.stderr)
    print("Corriger puis relancer le commit. Ne pas contourner le hook.\n", file=sys.stderr)
    sys.exit(1)
