"""Copie des vraies sauvegardes : commandes données au hook, jamais exécutées."""
import json
import subprocess
import sys
import unittest
from concurrent.futures import ThreadPoolExecutor

from tests.outils import DepotJetable

PRINCIPAL, WORKTREE = "depot", "worktree"
B, P = "Bash", "PowerShell"
# Remplacés par le dossier principal du dépôt jetable, tel quel ou avec ses espaces échappés.
RACINE, ECHAPPE = "@RACINE@", "@ECHAPPE@"
BK = "Artefact/sauvegardes-eden"
ABK = f"{RACINE}/{BK}"
# (dossier, outil, commande)
REFUS = [
    (WORKTREE, P, r"Get-ChildItem ..\..\.. -Recurse -Filter *.dat | Remove-Item"),
    (WORKTREE, B, "find ../../.. -name '*.dat' | xargs rm"),
    (WORKTREE, P, r"Get-ChildItem ..\..\..\Artefact\s* | Remove-Item -Recurse"),
    (WORKTREE, B, "P=../../..; find $P -name x | xargs rm"),
    (WORKTREE, B, "F=$(find ../../.. -name x); cd /tmp; rm $F"),
    (WORKTREE, B, "rm $(find \"$PWD/../../..\" -name x)"),
    (WORKTREE, B, "for f in ~/*; do rm \"$f\"; done"),
    (WORKTREE, B, "rm -rf \"$HOME\""),
    (WORKTREE, B, f"X='{ABK}/a'; rm $X"),
    (WORKTREE, B, f"ls {ECHAPPE} | xargs rm"),
    (PRINCIPAL, P, r"gci Artefact -Recurse | Move-Item -Destination C:\tmp"),
    (PRINCIPAL, P, r"gci Artefact -Recurse | Move-Item C:\tmp"),
    (PRINCIPAL, P, rf"$d='{BK}'; robocopy vide $d /MIR"),
    (PRINCIPAL, B, f"D={BK}; rsync -a --delete vide/ $D/"),
    (PRINCIPAL, P, rf"$d='{BK}'; Expand-Archive a.zip $d -Force"),
    (PRINCIPAL, B, f"D={BK}; tar -xf a.tar -C $D"),
    (WORKTREE, P, rf"$d='{ABK}'; Expand-Archive a.zip -DestinationPath $d -Force"),
    (PRINCIPAL, P, f"gci {BK} -Recurse -File | % {{ Set-Content $_.FullName 'x' }}"),
    (PRINCIPAL, B, f"D={BK}; echo x > $D/a"),
    (PRINCIPAL, B, f"X={BK}/a; echo > $X"),
    (PRINCIPAL, B, f"for f in {BK}/*; do sed -i s/a/b/ \"$f\"; done"),
    (PRINCIPAL, B, f"find {BK} -type f | xargs sed -i s/a/b/"),
    (PRINCIPAL, B, f"find {BK} -type f -exec sed -i s/a/b/ {{}} +"),
    (PRINCIPAL, B, f"find . -name x -exec cp y {BK}/ ;"),
    (PRINCIPAL, P, f"(Get-Item {BK}).Delete($true)"),
    (PRINCIPAL, P, "gci Artefact -Recurse -File | % { $_.Delete() }"),
    (PRINCIPAL, B, f"cp -T x {BK}/a"),
    (PRINCIPAL, B, "mv -T Artefact vieux"),
    (PRINCIPAL, B, f"cp -d x {BK}/a"),
    (PRINCIPAL, B, f"cp -rt {BK} x"),
    (PRINCIPAL, B, f"cp -t{BK} x"),
    (PRINCIPAL, B, f"echo {BK}/a | xargs cp x"),
    (PRINCIPAL, P, f"robocopy {BK} D:\\cle /MOVE /E"),
    (PRINCIPAL, P, f"robocopy {BK} D:\\cle /MOV"),
    (PRINCIPAL, B, f"rsync -a --remove-source-files {BK}/ /d/cle/"),
    (PRINCIPAL, B, f"tar --remove-files -czf x.tgz {BK}"),
    (PRINCIPAL, B, f"tar -czf {BK}/x.tgz build"),
    (PRINCIPAL, B, f"cd {BK} && tar -xf ../a.tar"),
    (PRINCIPAL, B, f"unzip -o a.zip -d {BK}"),
    (PRINCIPAL, B, f"7z x a.7z -o{BK}"),
    (PRINCIPAL, B, f"sed -i s/a/b/ {BK}/a"),
    (PRINCIPAL, B, f"chmod -R 000 {BK}"),
    (PRINCIPAL, B, "git stash --all"), (PRINCIPAL, B, "git stash push -a -m x"),
    (WORKTREE, B, f"python -c \"import shutil; shutil.rmtree('../../..')\""),
    (PRINCIPAL, P, f"Compress-Archive x {BK}\\a.zip -Force"),
    # Listes PowerShell.
    (PRINCIPAL, P, "Remove-Item build,Artefact -Recurse -Force"),
    (PRINCIPAL, P, "Remove-Item Artefact, build -Recurse -Force"),
    (PRINCIPAL, P, "Remove-Item Artefact , build -Recurse -Force"),
    (PRINCIPAL, P, 'Remove-Item -Path "build","Artefact" -Recurse'),
    (PRINCIPAL, P, f"Remove-Item {BK},build -Recurse"), (PRINCIPAL, P, "Remove-Item build\\*,* -Recurse"),
    (PRINCIPAL, P, "Remove-Item .\\Artefact,.\\build -Recurse"), (PRINCIPAL, P, "Move-Item Artefact,build D:\\x"),
    (PRINCIPAL, P, "Remove-Item @('build', 'Artefact') -Recurse"), (PRINCIPAL, P, "Remove-Item ,Artefact -Recurse"),
    (PRINCIPAL, P, "Remove-Item (Join-Path $PWD 'Artefact') -Recurse"),
    (PRINCIPAL, P, f"Copy-Item vide\\* {BK},build"), (PRINCIPAL, P, f"Set-Content build\\a, {BK}\\a 'x'"),
    (PRINCIPAL, P, f"Set-Content -Path build\\a,{BK}\\a -Value 'x'"),
    (WORKTREE, P, "Remove-Item ..\\..\\..\\Artefact,build -Recurse -Force"),
    (PRINCIPAL, P, "Remove-Item .claude/hooks,build -Recurse"),
    # Programme derrière une affectation, ou donné par un chemin contenant une variable.
    (PRINCIPAL, P, "$null = Remove-Item Artefact -Recurse -Force"),
    (PRINCIPAL, P, f"$r = Remove-Item -LiteralPath '{BK}' -Recurse -Force -PassThru"),
    (PRINCIPAL, P, f"[string]$r = robocopy vide {BK} /MIR"), (PRINCIPAL, P, "$r += cmd /c rd /s /q Artefact"),
    (PRINCIPAL, P, '& "$env:ProgramFiles\\Git\\usr\\bin\\rm.exe" -rf clean Artefact'),
    (PRINCIPAL, B, '"$BIN/rm" -rf merge Artefact'), (PRINCIPAL, B, f'"$X/usr/bin/mv" config {BK}/a'),
    # Affectation collée au programme.
    (PRINCIPAL, P, "$r=Remove-Item Artefact -Recurse"), (PRINCIPAL, P, "$null=Remove-Item build,Artefact -Recurse -Force"),
    (PRINCIPAL, P, rf"$r=robocopy vide {BK} /MIR"), (PRINCIPAL, P, "$a=$b=Remove-Item Artefact -Recurse"),
    (PRINCIPAL, P, "[string]$r=Remove-Item Artefact -Recurse"), (PRINCIPAL, P, "$r =Remove-Item Artefact -Recurse"),
    (PRINCIPAL, P, rf"$env:X=Copy-Item vide\* {BK} -Recurse -Force"),
    (PRINCIPAL, P, "$r = [IO.Directory]::Delete('Artefact', $true)"), (PRINCIPAL, P, "$r=[IO.Directory]::Delete('Artefact', $true)"),
    (WORKTREE, P, "[IO.Directory]::Delete($env:X, $true)"), (WORKTREE, P, "Get-ChildItem $env:X | % Delete $true"),
    (WORKTREE, P, r"$r = Set-Location -LiteralPath ..\..\..; ri * -r -fo"),
    (WORKTREE, B, "nohup env -C ../../.. rm -rf *"), (PRINCIPAL, P, "Remove-Item build,-x,Artefact -Recurse"),
    (PRINCIPAL, P, rf"$p=@{{Path='vide\*';Destination='{BK}'}}; Copy-Item @p"),
    (PRINCIPAL, P, "$r +=Remove-Item Artefact -Recurse"), (PRINCIPAL, P, "$r -=Remove-Item Artefact -Recurse"),
    (PRINCIPAL, P, "$r ??=Remove-Item Artefact -Recurse"),
    (WORKTREE, P, "(Get-ChildItem $env:X).ForEach('Delete', $true)"), (WORKTREE, P, "(Get-ChildItem $env:X).ForEach(\"Delete\", $true)"),
    (PRINCIPAL, P, "(gci Artefact -Recurse -File).ForEach('Delete')"),
    # Arguments rangés dans une variable.
    (PRINCIPAL, P, "$p = @{Path='Artefact'; Recurse=$true}; Remove-Item @p"),
    (WORKTREE, P, "$p = @{Path='..\\..\\..\\Artefact'; Recurse=$true}; Remove-Item @p"),
    (WORKTREE, P, "Get-ChildItem $env:X | % { $_.Delete($true) }"),
    # Suppression récursive de cible inconnue.
    (WORKTREE, P, "Get-ChildItem $env:DOSSIER | Remove-Item -Recurse -Force"),
    (WORKTREE, B, 'find "$DOSSIER" -mindepth 1 | xargs rm -rf'), (WORKTREE, B, 'find "$DOSSIER" -delete'),
    (WORKTREE, B, "rm -f a.txt // b"),  # « // » est la racine.
    (PRINCIPAL, B, "git mv Artefact Artefacts"), (WORKTREE, B, "git -C ../../.. mv Artefact x"),
    # Un « cd » peut échouer ou ne pas durer : l'ancien dossier reste possible.
    (PRINCIPAL, B, "cd build && rm -rf *"), (PRINCIPAL, B, "cd build && ls *.o | xargs rm"),
    (PRINCIPAL, B, "cd absent; (rm -rf *)"), (PRINCIPAL, B, "cd absent || (rm -rf *)"),
    (PRINCIPAL, B, "cd absent; x=$(rm -rf *)"), (PRINCIPAL, B, "test -f x && cd build; (rm -rf *)"),
    (PRINCIPAL, B, "cd build && make & rm -rf *"), (PRINCIPAL, B, "cd build && make &\nrm -rf *"),
    (PRINCIPAL, B, "if a; then if b; then c; fi; cd build; fi; rm -rf *"),
    (PRINCIPAL, B, "rm -rf build; cd build; rm -rf *"), (PRINCIPAL, B, "cd build; popd; rm -rf *"),
    (WORKTREE, B, "env -C ../../.. rm -rf *"), (WORKTREE, B, "cd ../../.. && rm -rf *"), (WORKTREE, B, "cd ..; cd ..; cd ..; ls | xargs rm"),
    (PRINCIPAL, B, "(cd build && make); rm -rf *"), (PRINCIPAL, B, "cd build && make && cd - && rm -rf *"),
    (PRINCIPAL, B, "cd Artefact && (cd logs && ls); rm -rf *"),
    (PRINCIPAL, B, "cd Artefact/logs && ls; cd - && rm -rf *"),
    (PRINCIPAL, B, "(cd /tmp && ls); find . -name '*.dat' -delete"), (PRINCIPAL, B, "cd -P Artefact && rm -rf *"),
    (PRINCIPAL, B, "bash -c 'cd build && make'; rm -rf *"), (PRINCIPAL, B, "x=$(cd build && pwd); rm -rf *"),
    (PRINCIPAL, B, 'x="$(cd build && pwd)"; rm -rf *'), (PRINCIPAL, B, "x=`cd build && pwd`; rm -rf *"),
    (PRINCIPAL, P, "Set-Location -Path:Artefact; Remove-Item * -Recurse"),
    (PRINCIPAL, P, "cmd /c 'cd build && dir'; Remove-Item * -Recurse"),
    (PRINCIPAL, B, "cd absent; rm -rf *"), (PRINCIPAL, B, "cd absent || rm -rf *"),
    (PRINCIPAL, B, "cd absent && make; rm -rf *"), (PRINCIPAL, B, "test -f x && cd build; rm -rf *"),
    (PRINCIPAL, B, "if test -f x; then cd build; fi; rm -rf *"),
    (WORKTREE, B, "for i in 1 2 3; do cd ..; done; rm -rf *"),
    (WORKTREE, B, "for i in 1 2 3; do cd .. && rm -rf *; done"),
    (PRINCIPAL, B, "cd build | cat; rm -rf *"), (PRINCIPAL, B, "cd build & rm -rf *"),
    (PRINCIPAL, P, "if ($x) { cd build }; Remove-Item * -Recurse"),
    (PRINCIPAL, P, "cd absent; Remove-Item * -Recurse"), (PRINCIPAL, B, "f() { cd build; }; rm -rf *"),
    (PRINCIPAL, B, "cd build && bash <<'E'\nls\nE\ncd .. && rm -rf *"),
    (PRINCIPAL, B, "bash <<'E'\nrm -rf *\nE\ncd build"),
    (PRINCIPAL, B, f"echo x >| {BK}/a"), (PRINCIPAL, B, "git stash --al"),
    (PRINCIPAL, P, "gci Artefact -Recurse -File | % Delete"),
]
ACCEPTE = [
    (WORKTREE, B, "grep -rn rm src"), (WORKTREE, P, "$v = Get-Content a.txt"),
    (WORKTREE, P, "$n +=1; $r +=Remove-Item build -Recurse"), (WORKTREE, P, "(gci build -File).ForEach('Name')"),
    (WORKTREE, P, "$r = Remove-Item build -Recurse"), (WORKTREE, P, "$r=Remove-Item build -Recurse; $n=1; $t=\"a=b\""),
    (WORKTREE, P, "$x -is [string]; [IO.Directory]::Delete('build', $true); [IO.File]::Delete('a.txt')"),
    (PRINCIPAL, P, "Remove-Item build,dist -Recurse -Force; Get-Content a, Artefact\\b"),
    (PRINCIPAL, P, f"Copy-Item {BK} -Destination D:\\cle -Include '*.dat','*.bin'"),
    (PRINCIPAL, P, "Set-Content build\\a 'x, Artefact'"), (PRINCIPAL, B, "git mv src/a.cpp src/b.cpp"),
    (PRINCIPAL, B, "cd build && make && rm -rf ./cache *.o"), (PRINCIPAL, B, "cd build; make; rm -rf build/*"),
    (WORKTREE, B, "cd build && rm -rf *"), (WORKTREE, B, "bash -c 'cd build && rm -rf *'"),
    (WORKTREE, B, "cd build && ls *.o | xargs rm -f"), (WORKTREE, B, "mkdir -p neuf && cd neuf && rm -rf *"),
    (WORKTREE, B, "cd ../../../Artefact/logs && rm -f essai*.log"),
    (WORKTREE, P, "Set-Location build; Remove-Item * -Recurse"),
    (WORKTREE, B, "(cd build && make); rm -rf *.tmp; x=$(cd build && pwd); rm -f a"),
    (WORKTREE, B, "if test -f x; then rm -f x; fi; rm -f y"),
    (PRINCIPAL, P, f"robocopy {BK} D:\\cle /MIR"), (PRINCIPAL, B, f"rsync -a --delete {BK}/ /d/cle/"),
    (PRINCIPAL, B, f"rsync -a --exclude x {BK}/ /d/cle/"),
    (PRINCIPAL, B, f"tar -czf x.tgz -C {BK} ."), (PRINCIPAL, B, f"tar -tf {BK}/a.tar"),
    (PRINCIPAL, B, f"cd {BK} && sha256sum * > ../../Artefact/logs/x && ls -R"),
    (PRINCIPAL, P, f"Copy-Item -Filter *.dat {BK} D:\\cle -Recurse"), (PRINCIPAL, P, f"gci {BK} | Copy-Item -Destination D:\\cle"),
    (PRINCIPAL, P, f"Compress-Archive -Path {BK} -DestinationPath D:\\cle\\x.zip"),
    (PRINCIPAL, B, f"sed -n 1p {BK}/a; grep -r x {BK}; diff -r {BK} /d/cle"),
    (PRINCIPAL, B, f"unzip -l {BK}/a.zip -d /tmp/x"), (PRINCIPAL, P, f"Get-ChildItem {BK} > $null"),
    (WORKTREE, B, "find . -name '*.orig' -delete; find build -name x -exec rm {} +"),
    (WORKTREE, B, "find build -name '*.o' | xargs rm -f"), (WORKTREE, B, "for f in *.tmp; do rm -f \"$f\"; done"),
    (WORKTREE, B, "L=/tmp/x; echo a > \"$L\"; sed -i 's/x$/y/' src/a.txt; sed 's/a$/b/' f > g"),
    (WORKTREE, B, "python -c \"import os; os.remove('a')\""), (WORKTREE, B, "tar -xf a.tar -C ../essai; unzip a.zip"),
    (WORKTREE, B, "echo a > ../../../Artefact/logs/x.log; tail ../../../Artefact/logs/x.log"),
    (WORKTREE, B, "rm -f ../../../Artefact/logs/x.log; cp a ../../../Artefact/tests/"),
    (WORKTREE, B, f"git -C '{RACINE}' merge -q --no-ff agent/x -m 'a: b'"),
    (WORKTREE, P, "Remove-Item build -Recurse -Force; Move-Item a.txt b.txt -ErrorAction Stop"),
    (WORKTREE, P, "gci build -Filter *.log | Remove-Item"), (WORKTREE, P, "gci -Recurse -Filter *.bak | % { Remove-Item $_.FullName }"),
    (WORKTREE, B, "git stash push -u -m x; git stash list; git stash apply abc"),
    (WORKTREE, B, "git commit -m \"$(cat <<'E'\nfix: ne plus appeler .Delete( sur Artefact\nE\n)\""),
    (WORKTREE, B, "chmod +x scripts/a.sh; mv src/a.cpp src/b.cpp; perl -pe 's/a$/b/' f"),
    (PRINCIPAL, B, "echo x > build/log; rm -f build/a.o; cp a b; tar -xf a.tar -C build"),
]



class GardeSauvegardes(DepotJetable):
    def lancer(self, cas):
        dossier, outil, commande = cas
        dossier = getattr(self, dossier)
        racine = self.depot.as_posix()
        commande = commande.replace(RACINE, racine).replace(ECHAPPE, racine.replace(" ", "\\ "))
        entree = {"session_id": "essai", "hook_event_name": "PreToolUse", "cwd": str(dossier), "tool_name": outil,
                  "tool_input": {"command": commande}}
        return subprocess.run(
            [sys.executable, "-B", str(self.depot / ".claude" / "hooks" / "pre_tool_use.py")], cwd=dossier,
            env={**self.env, "CLAUDE_PROJECT_DIR": str(self.depot)}, input=json.dumps(entree), capture_output=True,
            text=True, encoding="utf-8", errors="replace",
        )

    def verifier(self, cas, code):
        with ThreadPoolExecutor(4) as groupe:
            for un, resultat in zip(cas, groupe.map(self.lancer, cas)):
                with self.subTest(cas=un):
                    self.assertEqual(resultat.returncode, code, resultat.stderr)

    def test_refusees(self):
        self.verifier(REFUS, 2)

    def test_acceptees(self):
        self.verifier(ACCEPTE, 0)


if __name__ == "__main__":
    unittest.main()
