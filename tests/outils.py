"""Dépôt jetable pour les tests, créé dans Artefact/tests/ puis supprimé."""
import os
import shutil
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path

RACINE = Path(__file__).resolve().parents[1]
EMAIL = "1+testeur@users.noreply.github.com"
CORPS = "Décrit la modification, sa raison et son impact."


def supprimer(dossier):
    def forcer(fonction, chemin, _):
        os.chmod(chemin, stat.S_IWRITE)
        fonction(chemin)

    shutil.rmtree(dossier, onerror=forcer)


def environnement():
    env = {cle: v for cle, v in os.environ.items() if not cle.startswith(("GIT_", "CLAUDE_", "GH_"))}
    env.update(GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")
    return env


class DepotJetable(unittest.TestCase):
    """Fournit self.depot (dossier principal) et self.worktree, tous deux avec les hooks actifs."""

    def setUp(self):
        parent = RACINE / "Artefact" / "tests"
        parent.mkdir(parents=True, exist_ok=True)
        self.temporaire = Path(tempfile.mkdtemp(prefix="essai ", dir=parent))
        self.addCleanup(supprimer, self.temporaire)
        self.env = environnement()
        self.depot = self.temporaire / "dépôt principal"
        self.depot.mkdir()
        for nom in (".githooks", ".claude/hooks", ".claude/settings.json", "scripts", "Secrets/README.md",
                    "Secrets/.env.example", "Artefact/README.md", ".gitignore", ".gitattributes",
                    "hooks/pre-commit", "cpmfile.json"):
            source, cible = RACINE / nom, self.depot / nom
            if source.is_dir():
                shutil.copytree(source, cible, ignore=shutil.ignore_patterns("__pycache__"))
            elif source.exists():
                cible.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source, cible)
        self.ecrire("Secrets/donnees-personnelles.txt", "# Essai\nzorglub\nprénom.fictif\n")
        self.git("init", "-q", "-b", "principal")
        self.git("config", "user.name", "Testeur")
        self.git("config", "user.email", EMAIL)
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "init")
        self.git("update-ref", "refs/remotes/upstream/master", "HEAD")
        self.git("config", "core.hooksPath", ".githooks")
        self.worktree = self.depot / ".claude" / "worktrees" / "essai"
        self.git("worktree", "add", "-q", "-b", "essai", str(self.worktree))
        # Ignorés par Git : .worktreeinclude les fait copier à la création d'un worktree.
        shutil.copytree(self.depot / ".claude" / "hooks", self.worktree / ".claude" / "hooks")
        shutil.copy2(self.depot / ".claude" / "settings.json", self.worktree / ".claude")

    def git(self, *args, cwd=None, ok=True, env=None):
        resultat = subprocess.run(
            ["git", *args], cwd=cwd or self.depot, env={**self.env, **(env or {})}, stdin=subprocess.DEVNULL,
            capture_output=True, text=True, encoding="utf-8", errors="replace",
        )
        if ok:
            self.assertEqual(resultat.returncode, 0, resultat.stderr)
        return resultat

    def ecrire(self, chemin, texte="contenu\n", cwd=None):
        cible = Path(cwd or self.depot) / chemin
        cible.parent.mkdir(parents=True, exist_ok=True)
        cible.write_bytes(texte.encode("utf-8"))
        return cible
