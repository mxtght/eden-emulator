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


def git_souple(*args):
    """Sortie texte de git, vide en cas d'échec."""
    resultat = subprocess.run(["git", *args], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    return resultat.stdout.decode("utf-8", "replace").strip() if resultat.returncode == 0 else ""


def commit_eden():
    """Vrai pendant le report (cherry-pick) d'un commit déjà présent dans upstream/master."""
    commit = git_souple("rev-parse", "-q", "--verify", "CHERRY_PICK_HEAD")
    return bool(commit) and subprocess.run(
        ["git", "merge-base", "--is-ancestor", commit, "refs/remotes/upstream/master"], stderr=subprocess.DEVNULL
    ).returncode == 0


def fusion_en_cours():
    chemin = git("rev-parse", "--git-path", "MERGE_HEAD").decode("utf-8").strip()
    return os.path.exists(chemin)


def refuser(titre, problemes):
    print(f"\nCOMMIT REFUSÉ ({titre})", file=sys.stderr)
    for probleme in problemes:
        print(f"  - {probleme}", file=sys.stderr)
    print("Corriger puis relancer le commit. Ne pas contourner le hook.\n", file=sys.stderr)
    sys.exit(1)
