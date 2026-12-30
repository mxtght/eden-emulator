"""PreToolUse : restriction au fork et verrou de fusion, avec un faux gh et sans réseau."""
import json
import os


import unittest

from tests.test_hooks_claude import HooksClaude
from tests.test_publication import DEV, MAIN, TEST, URL_FORK, Publication

lancer_hook = HooksClaude.lancer
FORK = "mxtght/eden-emulator"
R = f"--repo {FORK}"
LECTURES = (
    "gh auth status", f"gh pr list {R}", "gh pr view 3", "gh repo view eden-emulator/mirror", "gh repo clone boostorg/headers",
    "gh issue list -R eden-emulator/mirror", f"gh api repos/{FORK}/pulls", "gh api rate_limit",
    "gh api repos/eden-emulator/mirror/commits --jq '.[0].sha'",
    "gh api graphql -f query='query { repository(owner: \"mxtght\", name: \"eden-emulator\") { id } }'",
    "curl -s https://api.github.com/repos/eden-emulator/mirror", "curl -LO https://github.com/a/b/archive/x.zip",
    "git remote -v", "git fetch upstream", "git config --get remote.origin.url",
    "git remote set-url --push upstream DESACTIVE", f"git remote set-url origin {URL_FORK}",
    "cat Artefact/validations/x.json", "git push --dry-run origin cloud-sync-dev",
)
ECRITURES = (
    f"gh pr create {R} --base {TEST} --head {DEV} --title t --body b", f"gh pr create {R} -B {MAIN} -H {TEST} -f",
    f"gh pr comment 3 {R} --body 'voir Artefact/validations'", f"gh pr close 3 -R {FORK} -c raison",
    f"gh api repos/{FORK}/issues/3/comments -f body=x", f"gh run rerun 5 {R}",
)
REFUS = (
    "gh auth token", "gh auth status --show-token", "gh auth login", "gh auth logout", "gh auth refresh", "gh auth switch",
    "gh pr create --title t", f"gh pr create {R} --base eden-main --head {DEV}", f"gh pr create {R} --base {MAIN} --head {DEV}",
    "gh pr create --repo eden-emulator/mirror --base master --head x", "gh pr comment 3 --body x",
    "gh issue create -R eden-emulator/mirror -t x", "gh issue create -Reden-emulator/mirror -t x",
    f"gh pr comment https://github.com/eden-emulator/mirror/pull/1 {R} -b x", f"gh pr comment 1 {R} -R eden-emulator/mirror -b x",
    "gh repo view mxtght/autre", "gh repo list", f"gh repo delete {FORK} --yes", f"gh repo edit {FORK} --visibility private",
    "gh repo create x", "gh repo set-default eden-emulator/mirror", "gh secret set X", "gh alias set x y", "gh extension install a/b",
    f'GH="/c/x/gh.exe"; "$GH" pr merge 3 {R} --squash --admin', '"$GH" pr create --repo eden-emulator/mirror --base master',
    "G=git; $G push --force origin cloud-sync-dev", f"gh pr update-branch 3 {R}", f"gh release create v1 {R}",
    "gh api user/repos", "gh api repos/mxtght/autre", f"gh api -X DELETE repos/{FORK}", f"gh api -X PATCH repos/{FORK} -f visibility=private",
    f"gh api -XPUT repos/{FORK}/pulls/3/merge", f"gh api --method=PUT repos/{FORK}/contents/a", f"gh api repos/{FORK}/merges -f base=x",
    f"gh api repos/{FORK}/git/refs -f ref=x", "gh api repos/eden-emulator/mirror/issues -f title=x",
    "gh api graphql -f query='mutation { x }'", "gh api graphql -F query=@f.graphql", "gh api graphql --input f",
    "GH_REPO=eden-emulator/mirror gh pr list", "export GH_REPO=a/b", "GH_TOKEN=x gh pr list", "env GH_HOST=x gh pr list",
    "git push", "git push origin", "git push upstream master", "git push https://github.com/a/b x", "git push --force origin cloud-sync-dev",
    "git push -f origin cloud-sync-dev", "git push origin +cloud-sync-dev", "git push origin :cloud-sync-dev", "git push --delete origin x",
    "git push --all origin", "git push origin $BRANCHE", "cd $X && git push origin cloud-sync-dev",
    "git remote add autre https://github.com/a/b", "git remote set-url origin https://github.com/a/b", "git remote remove origin",
    "git config remote.origin.pushurl x", "git config url.x.insteadOf y", "git -c url.x.insteadOf=y push origin cloud-sync-dev",
    "git credential fill", "curl -X POST https://api.github.com/repos/mxtght/eden-emulator/pulls",
    "curl -H 'Authorization: x' https://api.github.com/user", "curl -d x https://api.github.com/graphql",
    "python -c \"import urllib; urllib.request.urlopen('https://api.github.com/x')\"",
    "echo x > Artefact/validations/a.json", "rm Artefact/validations/a.json", "cp x Artefact\\\\validations\\\\a.json",
    "cat Secrets/validation.key", "cd Artefact/validations && echo x", "bash -c 'gh auth token'", "echo $(gh auth token)",
)


class GardeGithub(HooksClaude):
    """Hérite des outils de HooksClaude ; ses tests sont neutralisés ici pour ne pas être lancés deux fois."""

    def commandes(self, cas, code):
        self.git("branch", "-f", DEV)
        self.verifier(cas, code, "Bash")

    def verifier(self, cas, code, outil):
        for commande in cas:
            with self.subTest(commande=commande):
                r = self.outil(outil, {"command": commande})
                self.assertEqual(r.returncode, code, commande + "\n" + r.stderr)
                self.assertNotIn("contrôle impossible", r.stderr)

    def test_lectures_permises(self):
        self.commandes(LECTURES, 0)

    def test_ecritures_permises(self):
        self.commandes(ECRITURES, 0)

    def test_refus_1(self):
        self.commandes(REFUS[0::6], 2)

    def test_refus_2(self):
        self.commandes(REFUS[1::6], 2)

    def test_refus_3(self):
        self.commandes(REFUS[2::6], 2)

    def test_refus_4(self):
        self.commandes(REFUS[3::6], 2)

    def test_refus_5(self):
        self.commandes(REFUS[4::6], 2)

    def test_refus_6(self):
        self.commandes(REFUS[5::6], 2)

    def test_powershell(self):
        self.verifier((
            f"gh pr comment 3 {R} --body (Get-Content fuite.md -Raw)", f"gh pr comment 3 {R} --body ('Merci ' + 'x')",
            f"gh pr comment 3 {R} --body ([IO.File]::ReadAllText('fuite.md'))", f"gh issue create {R} --title (Get-Content a)",
            f"gh pr create {R} --base {TEST} --head {DEV} --title x --body (python scripts/valider.py resume | Out-String)",
            f"gh pr close 3 {R} -c (Get-Content fuite.md)", f"gh pr comment 3 {R} --body $texte", f"gh pr comment 3 {R} @options",
            f"$gh = 'gh.exe'; & $gh pr comment 3 {R} --body-file fuite.md", f"& (Get-Command gh) pr merge 3 {R} --admin",
            "$git = 'git'; & $git push --force origin cloud-sync-dev",
            "$git = 'git'; & $git -C . -c a.b=c push --force origin cloud-sync-dev",
            "$out = git push origin cloud-sync-dev --force 2>&1", "$r = git commit --no-verify -m x", "$j = gh auth token",
            "if ($x) { $r = git commit --no-verify -m x }", "$r = git clean -fdx", "$r = git config core.hooksPath x",
            f"$url = gh pr comment 3 {R} --body (Get-Content a)", f"[string]$r = gh pr merge 3 {R} --squash --admin",
            "$r = gh pr create --repo eden-emulator/mirror --base master", "$r =git push --force origin cloud-sync-dev",
            "$r=git push --force origin cloud-sync-dev", f"$r=gh pr merge 3 {R} --admin",
            '& "$env:SystemRoot\\System32\\cmd.exe" /c git push --force origin cloud-sync-dev',
            '& "$PSHOME\\powershell.exe" -Command git commit --no-verify -m x',
            '& "$PSHOME\\powershell.exe" -Command git clean -fdx',
            "git commit -m 'x', --no-verify", "git commit -m 'feat: x', '--no-verify'", "git push origin cloud-sync-dev, --force",
        ), 2, "PowerShell")
        self.verifier((
            f"gh pr comment 3 {R} --body 'appelle Commit() une fois, puis a, b'", "gh pr list --json number,title",
            "$gh = 'gh.exe'; & $gh pr list", "$r = gh pr list", "$v = git log --oneline -3", "Get-Command git",
        ), 0, "PowerShell")
        self.verifier(("gh auth token", "$env:GH_REPO = 'a/b'; gh pr list", "Invoke-RestMethod -Method Post https://api.github.com/x",
                       "Set-Content Artefact\\validations\\a.json x"), 2, "PowerShell")
        self.verifier(("gh auth status", "Get-Content Artefact\\validations\\a.json"), 0, "PowerShell")

    def test_mcp(self):
        for nom, parametres, serveur, code in (
            ("mcp__github__create_issue", {"owner": "mxtght", "repo": "eden-emulator"}, None, 2),
            ("mcp__github__merge_pull_request", {}, None, 2),
            ("mcp__abc__merge_pull_request", {}, {"name": "GitHub"}, 2),
            ("mcp__abc__create_pull_request", {"owner": "mxtght", "repo": "eden-emulator"}, None, 2),
            ("mcp__github__get_issue", {"owner": "mxtght", "repo": "autre"}, None, 2),
            ("mcp__github__get_issue", {"owner": "eden-emulator", "repo": "mirror"}, None, 0),
            ("mcp__ccd_pr__set_auto_merge", {"enabled": True}, None, 2),
            ("mcp__visualize__show_widget", {"title": "x"}, None, 0),
        ):
            with self.subTest(nom=nom, parametres=parametres):
                r = self.lancer("PreToolUse", {"tool_name": nom, "tool_input": parametres, "mcp_server": serveur})
                self.assertEqual(r.returncode, code, r.stderr)

    def test_relecteur_distinct_de_l_auteur(self):
        def avis(agent, identite):
            commande = f"python scripts/valider.py relecture --cible {TEST} --agent {agent} --verdict positif"
            return self.lancer("PreToolUse", {"tool_name": "Bash", "tool_input": {"command": commande}, "agent_id": identite})

        self.assertEqual(avis("b", "b").returncode, 0)
        self.assertEqual(avis("autre", "b").returncode, 2)
        self.lancer("PreToolUse", {"tool_name": "Write", "tool_input": {"file_path": "/p/src/a.cpp", "content": "x"}, "agent_id": "b"})
        self.assertEqual(avis("b", "b").returncode, 2)
        self.assertEqual(avis("c", "c").returncode, 0)


# Les tests hérités restent dans test_hooks_claude.
for _nom in [n for n in dir(HooksClaude) if n.startswith("test_")]:
    if _nom not in vars(GardeGithub):
        setattr(GardeGithub, _nom, None)


class VerrouDeFusion(Publication):
    def setUp(self):
        super().setUp()
        fork = self.temporaire / "fork.git"
        self.git("init", "-q", "--bare", str(fork))
        self.env.update(GIT_CONFIG_COUNT="2", GIT_CONFIG_KEY_1=f"url.{fork.as_uri()}.insteadOf", GIT_CONFIG_VALUE_1=URL_FORK)
        self.fork = fork
        faux = self.temporaire / "bin"
        faux.mkdir()
        self.reponse = faux / "pr.json"
        if os.name == "nt":
            (faux / "gh.cmd").write_text('@if not exist "%~dp0pr.json" exit /b 1\n@type "%~dp0pr.json"\n')
        else:
            (faux / "gh").write_text('#!/bin/sh\ncat "$(dirname "$0")/pr.json"\n')
            os.chmod(faux / "gh", 0o755)
        cle = next(c for c in self.env if c.upper() == "PATH")
        self.env[cle] = str(faux) + os.pathsep + self.env[cle]
        self.sha_valide = self.installer_faux_compilateur()
        self.publier(TEST, self.origine)
        self.publier(MAIN, self.origine)
        self.publier(DEV, self.sha_valide)

    def publier(self, branche, sha):
        self.git("-c", "core.hooksPath=/dev/null", "push", "-q", "-f", str(self.fork), f"{sha}:refs/heads/{branche}")

    def pr(self, base=TEST, tete=DEV, sha=None, commentaire=None, **options):
        self.reponse.write_text(json.dumps({
            "headRefOid": sha or self.sha_valide, "baseRefName": base, "headRefName": tete, "state": "OPEN",
            "isCrossRepository": False, "comments": [{"body": commentaire or ""}], **options}), encoding="utf-8")

    def preparer(self, cible=TEST, relecture="positif", securite="positif"):
        self.valider("tests", "--cible", cible)
        for nature, verdict in (("relecture", relecture), ("securite", securite)):
            extra = ["--probleme", "x"] if verdict == "negatif" else []
            extra += ["--documentation", "a-jour"] if nature == "relecture" else []
            self.valider(nature, "--cible", cible, "--agent", "relecteur", "--verdict", verdict, *extra)
        return self.valider("resume", "--cible", cible).stdout

    def fusion(self, options="--merge", sha=None):
        commande = f"gh pr merge 3 {R} {options} --match-head-commit {sha or self.sha_valide}"
        return lancer_hook(self, "PreToolUse", {"tool_name": "Bash", "tool_input": {"command": commande}})

    def refusee(self, extrait, **options):
        r = self.fusion(**options)
        self.assertEqual(r.returncode, 2, r.stderr)
        self.assertIn(extrait, r.stderr)

    def test_cas_valide(self):
        self.pr(commentaire=self.preparer())
        r = self.fusion()
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_options(self):
        self.pr(commentaire=self.preparer())
        for options in ("--squash", "--rebase", "--merge --auto", "--merge --admin", "--merge --delete-branch", "--merge -d", "-s", ""):
            with self.subTest(options=options):
                self.assertEqual(self.fusion(options).returncode, 2)
        commande = f"gh pr merge 3 {R} --merge"
        r = lancer_hook(self, "PreToolUse", {"tool_name": "Bash", "tool_input": {"command": commande}})
        self.assertIn("--match-head-commit", r.stderr)

    def test_rapport_absent_ou_github_injoignable(self):
        self.pr()
        self.refusee("aucun rapport")
        self.reponse.unlink()
        self.refusee("injoignable")

    def test_avis_negatifs(self):
        self.pr(commentaire=self.preparer(relecture="negatif"))
        self.refusee("relecture négative")
        self.pr(commentaire=self.preparer(securite="negatif"))
        self.refusee("sécurité négative")

    def test_test_en_echec(self):
        self.sha_valide = self.resultats(echecs=1)
        self.pr(commentaire=self.preparer())
        self.refusee("test(s) en échec")

    def test_commit_ajoute_apres_validation(self):
        texte = self.preparer()
        nouveau = self.commiter("Documentation/b.md")
        self.pr(sha=nouveau, commentaire=texte)
        self.refusee("la validation ne vaut plus")
        self.refusee("aucun rapport", sha=nouveau)

    def test_rapport_modifie(self):
        self.pr(commentaire=self.preparer(securite="negatif"))
        fichier = self.rapport(self.sha_valide, TEST)
        fichier.write_text(fichier.read_text(encoding="utf-8").replace("négatif", "positif"), encoding="utf-8")
        self.refusee("modifié à la main")

    def test_rapport_non_publie_et_branches(self):
        texte = self.preparer()
        self.pr()
        self.refusee("pas publié")
        self.pr(commentaire=texte, tete="autre")
        self.refusee("ne suivent pas")
        self.pr(commentaire=texte, isCrossRepository=True)
        self.refusee("ne suivent pas")

    def test_cible_avec_changement_propre(self):
        texte = self.preparer()
        self.git("checkout", "-q", "-b", "cible", self.origine)
        self.publier(TEST, self.commiter("intrus.txt"))
        self.git("checkout", "-q", DEV)
        self.pr(commentaire=texte)
        self.refusee("absents de la branche")

    def test_vers_main(self):
        self.pr(base=MAIN, tete=TEST, commentaire=self.preparer(MAIN))
        self.refusee("tag local")
        self.git("tag", "avant-v1", self.origine)
        r = self.fusion()
        self.assertEqual(r.returncode, 0, r.stderr)


for _nom in [n for n in dir(Publication) if n.startswith("test_")]:
    if _nom not in vars(VerrouDeFusion):
        setattr(VerrouDeFusion, _nom, None)
del HooksClaude, Publication  # Sinon la découverte des tests les relancerait dans ce module.

if __name__ == "__main__":
    unittest.main()
