"""Hooks Claude Code, lancés avec la commande exacte de .claude/settings.json et un JSON sur stdin."""
import json
import subprocess
import unittest

from tests.outils import RACINE, DepotJetable

REGLAGES = json.loads((RACINE / ".claude/settings.json").read_text(encoding="utf-8"))
MESSAGE = "git commit -F - <<'EOF'\nfix(hooks): bloquer --no-verify\n\nRefuse git commit -n et core.hooksPath=x, l'essai.\nEOF"

# (outil, commande)
REFUSEES = (
    ("Bash", "git commit --no-verify -m x"),
    ("Bash", "git commit --no-ver -m x"),
    ("Bash", "git commit -n -m x"),
    ("Bash", "git commit -anm x"),
    ("Bash", "git add -A && git commit -m 'x' -n"),
    ("Bash", 'git -C "autre dossier" commit -n'),
    ("Bash", "GIT_EDITOR=: git commit -n"),
    ("Bash", "sudo env A=1 git commit -n"),
    ("Bash", 'bash -c "git commit -n -m x"'),
    ("Bash", "bash <<'EOF'\ngit commit -n\nEOF"),
    ("Bash", 'echo "$(git commit -n -m x)"'),
    ("Bash", "if true; then git push --no-verify; fi"),
    ("Bash", "git -c core.hooksPath=/dev/null commit -m x"),
    ("Bash", "git -c CORE.HOOKSPATH= commit -m x"),
    ("Bash", "git config core.hooksPath /dev/null"),
    ("Bash", "git config --unset core.hooksPath"),
    ("Bash", "git config unset core.hookspath"),
    ("Bash", "git config --global core.hooksPath autre"),
    ("Bash", "git config alias.vite 'commit --no-verify'"),
    ("Bash", "GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=core.hooksPath GIT_CONFIG_VALUE_0=x git commit -m x"),
    ("Bash", "git commit-tree HEAD^{tree} -m x"),
    ("Bash", "echo '[core]' >> .git/config"),
    ("Bash", "sed -i s/a/b/ .git/config"),
    ("Bash", "rm -rf .githooks"),
    ("Bash", "rm -rf .claude/"),
    ("Bash", "chmod -x .githooks/pre-commit"),
    ("Bash", "git commit -m 'non fermé"),
    ("Monitor", "git commit -n -m x"),
    ("PowerShell", "git commit -m 'x' --no-verify"),
    ("PowerShell", "& 'C:\\Program Files\\Git\\cmd\\git.exe' commit -n -m x"),
    ("PowerShell", "if ($?) { git commit -nm x }"),
    ("PowerShell", "$env:GIT_CONFIG_KEY_0='core.hooksPath'; git commit -m x"),
    ("PowerShell", "Remove-Item -Recurse .\\.claude\\hooks"),
    ("PowerShell", "powershell -EncodedCommand AAAA"),
    ("Bash", "echo `git commit -n -m x`"),
    ("Bash", "rm -rf Artefact/sauvegardes-eden"),
    ("Bash", 'rm "C:/projet/Artefact/sauvegardes-eden/2026.zip"'),
    ("Bash", "cd Artefact/sauvegardes-eden && rm -rf 2026"),
    ("Bash", "cd Artefact && rm -rf *"),
    ("Bash", "cd Artefact && rm -rf ./sauv*"),
    ("Bash", "rm -rf Artefact/sauv*"),
    ("PowerShell", "Set-Location Artefact; Remove-Item -Recurse *"),
    ("Bash", "rm -rf Artefact/*"),
    ("Bash", "echo x > Artefact/sauvegardes-eden/2026/main"),
    ("Bash", "cp faux Artefact/sauvegardes-eden/2026/main"),
    ("Bash", "find Artefact/sauvegardes-eden -type f -delete"),
    ("Bash", "git clean -fdx"),
    ("Bash", "cd Artefact/logs && rm -rf ../*"),
    ("Bash", "cd Artefact/logs && rm -rf .."),
    ("Bash", "rm -rf Artefact/logs/../sauv*"),
    ("Bash", "cd Artefact/logs && cd .. && rm -rf *"),
    ("Bash", "rm -rf ."),
    ("Bash", "rm -rf *"),
    ("Bash", "cd .. && rm -rf *"),
    ("Bash", "find Artefact -delete"),
    ("Bash", "cd Artefact && find . -delete"),
    ("Bash", "find . -name '*.dat' -exec rm {} +"),
    ("Bash", "cd Artefact && ls | xargs rm -rf"),
    ("Bash", "ls -d Artefact/sauvegardes-eden/* | xargs -I{} rm -rf {}"),
    ("PowerShell", "Get-ChildItem Artefact | Remove-Item -Recurse -Force"),
    ("Bash", "rm -rf Artefac?"),
    ("Bash", "rm -rf Arte?act/sauv*"),
    ("Bash", "rm -rf Artefact/{sauvegardes,x}-eden"),
    ("Bash", "rm -rf Artefact/{logs,sauvegardes-eden}"),
    ("PowerShell", "Remove-Item -Recurse -Path:Artefact\\sauvegardes-eden"),
    ("PowerShell", "cmd /c rmdir /s /q Artefact"),
    ("Bash", "cmd //c 'rmdir /s /q Artefact\\sauvegardes-eden'"),
    ("Bash", 'D=Artefact; rm -rf "$D"'),
    ("Bash", 'rm -rf "$RACINE/Artefact/sauvegardes-eden/2026"'),
    ("Bash", "python -c \"import shutil; shutil.rmtree('Artefact/sauvegardes-eden')\""),
    ("Bash", "mv Artefact ailleurs"),
    ("PowerShell", "Get-ChildItem Artefact\\sauvegardes-eden -Recurse -File | ForEach-Object { Remove-Item $_.FullName }"),
    ("PowerShell", "Get-ChildItem Artefact -Recurse -Filter *.dat | ForEach-Object { Remove-Item $_.FullName }"),
    ("Bash", 'find Artefact/sauvegardes-eden -type f | while read -r f; do rm -f "$f"; done'),
    ("Bash", 'for f in $(find Artefact -type f); do rm "$f"; done'),
    ("Bash", "X=Artefact/sauvegardes-eden/a; rm $X"),
    ("PowerShell", "Copy-Item x Artefact\\sauvegardes-eden\\a -Force -ErrorAction Stop"),
    ("PowerShell", "Copy-Item x Artefact\\sauvegardes-eden -Recurse -Filter *.dat"),
    ("PowerShell", "Copy-Item -Destination Artefact\\sauvegardes-eden -Path x -Recurse -Force"),
    ("Bash", "cp -t Artefact/sauvegardes-eden x"),
    ("Bash", "cp --target-directory=Artefact/sauvegardes-eden x"),
    ("PowerShell", "Move-Item -Destination vieux -Path Artefact"),
    ("PowerShell", "Move-Item Artefact vieux -ErrorAction Stop"),
    ("PowerShell", "robocopy vide Artefact\\sauvegardes-eden /MIR"),
    ("PowerShell", "robocopy vide Artefact /MIR"),
    ("Bash", "rsync -a --delete vide/ Artefact/"),
    ("PowerShell", "Expand-Archive a.zip -DestinationPath Artefact\\sauvegardes-eden -Force"),
    ("Bash", "tar -xf a.tar -C Artefact/sauvegardes-eden"),
    ("PowerShell", "[IO.Directory]::Delete('Artefact\\sauvegardes-eden', $true)"),
    ("Bash", "node -e \"fs.rmSync('Artefact/sauvegardes-eden', {recursive: true})\""),
    ("PowerShell", "Remove-Item -Recurse -Force 'Artefact\\sauvegardes-eden'"),
    ("PowerShell", "Move-Item Artefact\\sauvegardes-eden ailleurs"),
)
ACCEPTEES = (
    ("Bash", MESSAGE),
    ("Bash", "git commit -m \"$(cat <<'EOF'\nfix: refuser --no-verify\n\nL'option -n l'évite \"toujours\".\nEOF\n)\""),
    ("Bash", 'git commit -m "docs: expliquer --no-verify et -n"'),
    ("Bash", "git commit -m --no-verify"),
    ("Bash", "git commit -am 'non' -uno"),
    ("Bash", "git log -n 5 && git push -n origin essai && git merge -n essai"),
    ("Bash", "git config core.hooksPath .githooks"),
    ("Bash", "git config --get core.hooksPath"),
    ("Bash", "git config core.hooksPath"),
    ("Bash", "grep -rn -- '--no-verify' .githooks # l'option"),
    ("Bash", "ls .githooks 2>&1 | head -n 3; cat .git/config > /dev/null"),
    ("Bash", "echo 'non fermé"),
    ("Bash", "rm -rf .claude/worktrees/ancien"),
    ("Bash", "for f in a b; do echo \"${f}\" $((1+2)); done"),
    ("Monitor", "tail -f journal.log"),
    ("Bash", "cd Artefact/logs && rm -f *.log; rm -rf ../../Artefact/tests/essai*"),
    ("Bash", "ls -la Artefact/sauvegardes-eden; cp -r Artefact/sauvegardes-eden/2026 copie"),
    ("Bash", "cd Artefact/tests && rm -rf ./essai ../logs/vieux && find ../logs -name '*.log' -delete"),
    ("Bash", "rm -rf build/* && mv a.txt Artefact/logs/ && mv b.txt c.txt"),
    ("Bash", 'cd build && rm -f "$FICHIER"; for f in *.tmp; do rm "$f"; done; python -c "print(1)"'),
    ("PowerShell", "Copy-Item -Recurse Artefact\\sauvegardes-eden -Destination D:\\cle -Force -ErrorAction Stop"),
    ("PowerShell", "Expand-Archive Artefact\\sauvegardes-eden\\a.zip -DestinationPath C:\\essai"),
    ("PowerShell", "robocopy Artefact\\sauvegardes-eden D:\\cle /E; Move-Item a.txt b.txt -Force"),
    ("Bash", "tar -xf Artefact/sauvegardes-eden/a.tar -C ../essai; python -c 'print(1)'"),
    ("PowerShell", "Remove-Item -Recurse -Force C:\\ailleurs\\build; cmd /c dir"),
    ("Bash", "cd build && ls *.o | xargs rm"),
    ("Bash", "rm -rf Artefact/tests/essai; git clean -fdxn; git clean -fd"),
    ("PowerShell", "git commit -m @'\nfix: refuser --no-verify\n\nL'option -n est \"refusée\".\n'@"),
    ("PowerShell", "Get-ChildItem 'C:\\dossier\\' | Where-Object { $_.Name -eq \"git\" }"),
)


class HooksClaude(DepotJetable):
    def setUp(self):
        super().setUp()
        # Un « cd » vers un dossier absent échoue : ceux-ci doivent exister.
        for dossier in ("build", "Artefact/logs", "Artefact/tests"):
            (self.depot / dossier).mkdir(parents=True, exist_ok=True)

    def lancer(self, evenement, entree, cwd=None, projet=None, brut=None):
        commande = REGLAGES["hooks"][evenement][0]["hooks"][0]["command"]
        cwd = cwd or self.depot
        donnees = brut if brut is not None else json.dumps(
            {"session_id": "essai", "hook_event_name": evenement, "cwd": str(cwd), **entree}
        )
        env = {**self.env, "CLAUDE_PROJECT_DIR": str(projet or self.depot)}
        return subprocess.run(
            [bash(), "-c", commande], cwd=cwd, env=env, input=donnees, capture_output=True, text=True,
            encoding="utf-8", errors="replace",
        )

    def outil(self, nom, parametres, **options):
        return self.lancer("PreToolUse", {"tool_name": nom, "tool_input": parametres}, **options)

    def verifier_lot(self, cas, code):
        for nom, commande in cas:
            with self.subTest(outil=nom, commande=commande):
                resultat = self.outil(nom, {"command": commande})
                self.assertEqual(resultat.returncode, code, resultat.stderr)
                if code == 2:
                    self.assertIn("Corriger la cause", resultat.stderr)

    def test_contournements_refuses_1(self):
        self.verifier_lot(REFUSEES[::3], 2)

    def test_contournements_refuses_2(self):
        self.verifier_lot(REFUSEES[1::3], 2)

    def test_contournements_refuses_3(self):
        self.verifier_lot(REFUSEES[2::3], 2)

    def test_commandes_acceptees_1(self):
        self.verifier_lot(ACCEPTEES[::2], 0)

    def test_commandes_acceptees_2(self):
        self.verifier_lot(ACCEPTEES[1::2], 0)

    def test_pre_tool_use_depuis_worktree(self):
        for projet in (self.depot, self.worktree):
            options = {"cwd": self.worktree, "projet": projet}
            self.assertEqual(self.outil("Bash", {"command": "git commit -n"}, **options).returncode, 2)
            self.assertEqual(self.outil("Bash", {"command": "git status"}, **options).returncode, 0)

    def test_sauvegardes_par_chemin_complet(self):
        """Le dossier du projet et ses parents, vus d'ailleurs."""
        for cible in (self.depot, self.depot.parent, self.depot / "Artefact" / "logs" / ".."):
            commande = {"command": f'rm -rf "{cible.as_posix()}"'}
            self.assertEqual(self.outil("Bash", commande, cwd=self.worktree).returncode, 2, cible)
        racine = self.depot.as_posix()
        for nom, texte in (
            ("Bash", f'find "{racine}" -name "*.dat" | xargs rm -f'), ("Bash", f'ls -d "{racine}"/* | xargs rm -rf'),
            ("PowerShell", f'Get-ChildItem "{self.depot}" | Remove-Item -Recurse -Force'),
        ):
            self.assertEqual(self.outil(nom, {"command": texte}, cwd=self.worktree).returncode, 2, texte)
        commande = {"command": f'rm -rf "{(self.depot / "build").as_posix()}"; rm -rf build/*; find . -name x -delete'}
        resultat = self.outil("Bash", commande, cwd=self.worktree)
        self.assertEqual(resultat.returncode, 0, resultat.stderr)

    def test_ecriture_de_fichiers(self):
        reglages = "C:\\projet\\.claude\\settings.json"
        for chemin, texte, code in (
            ("C:\\projet\\.git\\config", "x", 2),
            ("/projet/.git/hooks/pre-commit", "x", 2),
            (reglages, '{"disableAllHooks": true}', 2),
            (reglages, '{"autoMemoryEnabled": false}', 0),
            ("C:\\projet\\Artefact\\sauvegardes-eden\\2026\\main", "x", 2),
            ("C:\\projet\\code.py", "core.hooksPath --no-verify", 0),
        ):
            with self.subTest(chemin=chemin, texte=texte):
                resultat = self.outil("Write", {"file_path": chemin, "content": texte})
                self.assertEqual(resultat.returncode, code, resultat.stderr)

    def test_entree_illisible_bloquee(self):
        for evenement in ("PreToolUse", "Stop", "SubagentStop"):
            for brut in ("", "pas du json", "[]"):
                with self.subTest(evenement=evenement, brut=brut):
                    self.assertEqual(self.lancer(evenement, {}, brut=brut).returncode, 2)
        self.assertEqual(self.outil("Bash", {}).returncode, 2)

    def test_script_absent_bloque(self):
        # CLAUDE_PROJECT_DIR erroné : le lanceur est introuvable.
        for evenement in ("PreToolUse", "Stop"):
            self.assertEqual(self.lancer(evenement, {}, projet=self.temporaire).returncode, 2)

    def test_fin_de_tour(self):
        for evenement in ("Stop", "SubagentStop"):
            for cwd in (self.depot, self.worktree):
                with self.subTest(evenement=evenement, cwd=cwd.name):
                    entree = {"stop_hook_active": False}
                    self.assertEqual(self.lancer(evenement, entree, cwd=cwd).returncode, 0)
                    fichier = self.ecrire("oublié.txt", cwd=cwd)
                    refus = self.lancer(evenement, entree, cwd=cwd)
                    self.assertEqual(refus.returncode, 2)
                    self.assertIn("oublié.txt", refus.stderr)
                    relance = self.lancer(evenement, {"stop_hook_active": True}, cwd=cwd)
                    self.assertEqual(relance.returncode, 0, relance.stderr)
                    fichier.unlink()

    def test_session_start(self):
        self.ecrire("Documentation/journal/2026-01-02_0304_essai.md", "# Titre témoin\n", self.worktree)
        for valeur in (".githooks", "ailleurs", None):
            with self.subTest(valeur=valeur):
                if valeur:
                    self.git("config", "core.hooksPath", valeur)
                else:
                    self.git("config", "--unset", "core.hooksPath")
                resultat = self.lancer("SessionStart", {"source": "startup"}, cwd=self.worktree)
                self.assertEqual(resultat.returncode, 0, resultat.stderr)
                contexte = json.loads(resultat.stdout)["hookSpecificOutput"]["additionalContext"]
                self.assertEqual("rétabli" in contexte, valeur != ".githooks")
                self.assertEqual(self.git("config", "core.hooksPath").stdout.strip(), ".githooks")
                self.assertIn("Titre témoin", contexte)
                self.assertIn("## essai", contexte)
                self.assertIn("dépôt principal\n", contexte.replace("\\", "/"))

    def test_rappel(self):
        resultat = self.lancer("UserPromptSubmit", {"prompt": "bonjour"})
        self.assertEqual(resultat.returncode, 0, resultat.stderr)
        self.assertIn("règle 4", json.loads(resultat.stdout)["hookSpecificOutput"]["additionalContext"])


def bash():
    """Git Bash sous Windows : le bash.exe du PATH peut être celui de WSL."""
    import os
    import shutil
    from pathlib import Path

    if os.name != "nt":
        return shutil.which("bash") or "sh"
    prefixe = subprocess.run(["git", "--exec-path"], capture_output=True, text=True, check=True).stdout.strip()
    return str(next(p / "bin/bash.exe" for p in Path(prefixe).parents if (p / "bin/bash.exe").is_file()))


if __name__ == "__main__":
    unittest.main()
