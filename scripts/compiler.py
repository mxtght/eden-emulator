"""Configure, compile et teste Eden sous Windows (clang-cl), avec les outils du projet ou du poste.

  python scripts/compiler.py                       configure si besoin et compile tout
  python scripts/compiler.py --cible tests         compile seulement les tests
  python scripts/compiler.py --tests               compile tout, puis lance toutes les suites
  python scripts/compiler.py --tests --filtre "[cloud_sync]"

Dossier de compilation : build/ du worktree courant. Les dépendances téléchargées
sont partagées dans .cache/cpm/ du dossier principal.

Les programmes compilés ici utilisent build/bin/user/, jamais le dossier de données de l'utilisateur.
"""
import argparse
import contextlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

from validation import Refus, dossier_principal
from vie_privee import ListeAbsente, binaire_personnel, noms_du_poste

RACINE = Path(__file__).resolve().parents[1]
BUILD = RACINE / "build"
LIMITE_TESTS = 900  # secondes, pour toute la suite d'Eden
ESSAIS = {"perte_donnees": "[cloud_perte]", "restauration": "[cloud_restauration]"}
OPTIONS = [
    "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_COMPILER=clang-cl", "-DCMAKE_CXX_COMPILER=clang-cl",
    "-DYUZU_TESTS=ON", "-DBUILD_TESTING=ON", "-DUSE_CCACHE=OFF",
    # Comme les versions officielles : interface dans la langue de l'utilisateur.
    "-DENABLE_QT_TRANSLATION=ON",
]


def environnement_msvc():
    """Variables de vcvars64 : en-têtes et bibliothèques Windows, nécessaires à clang-cl."""
    vswhere = Path(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)")) / "Microsoft Visual Studio/Installer/vswhere.exe"
    if not vswhere.is_file():
        raise Refus("Visual Studio Build Tools introuvable (charge « Desktop development with C++ »).")
    chemin = subprocess.run(
        [str(vswhere), "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
         "-property", "installationPath"], capture_output=True, text=True).stdout.strip()
    vcvars = Path(chemin) / "VC/Auxiliary/Build/vcvars64.bat"
    if not chemin or not vcvars.is_file():
        raise Refus("outils C++ x64 de Visual Studio introuvables.")
    sortie = subprocess.run(f'cmd /s /c ""{vcvars}" >nul && set"', capture_output=True, text=True, errors="replace").stdout
    env = dict(ligne.split("=", 1) for ligne in sortie.splitlines() if "=" in ligne and not ligne.startswith("="))
    if "INCLUDE" not in {c.upper() for c in env}:
        raise Refus("vcvars64.bat n'a pas défini l'environnement de compilation.")
    return env


def preparer_environnement(principal):
    env = environnement_msvc() if os.name == "nt" else dict(os.environ)
    outils = principal / "Artefact" / "outils"
    dossiers = [outils / "venv" / ("Scripts" if os.name == "nt" else "bin"),
                outils / "glslang" / "clang64" / "bin"]
    dossiers.append(Path(os.environ.get("ProgramFiles", "C:/Program Files")) / "LLVM" / "bin")
    nom = next(c for c in env if c.upper() == "PATH")
    env[nom] = os.pathsep.join([*(str(d) for d in dossiers if d.is_dir()), env[nom]])
    if os.name == "nt":
        masquer_chemins(env, principal)
    return env


def masquer_chemins(env, principal):
    """Les programmes contiennent les chemins des sources, donc le nom de session : les remplacer."""
    prefixes = []
    # clang applique la dernière règle qui convient : du chemin le plus général au plus précis.
    for dossier, nom in ((Path.home(), "home"), (principal, "eden"), (RACINE, "eden")):
        prefixes += [f'"/clang:-ffile-prefix-map={forme}={nom}"' for forme in (str(dossier), dossier.as_posix())]
    for variable in ("CFLAGS", "CXXFLAGS"):
        env[variable] = " ".join([env.get(variable, ""), *prefixes]).strip()
    env["LDFLAGS"] = " ".join([env.get("LDFLAGS", ""), "/PDBALTPATH:%_PDB%"]).strip()


def verifier_confidentialite():
    """Refuse un programme qui contient une donnée personnelle : le verrou de validation refuse alors le commit."""
    noms = noms_du_poste(RACINE)
    fautifs = [f.name for f in sorted((BUILD / "bin").glob("*")) if f.suffix.lower() in (".exe", ".dll")
               and binaire_personnel(f.read_bytes(), noms)]
    if fautifs:
        print(f"REFUSÉ : {', '.join(fautifs)} contient une donnée personnelle. Relancer avec --reconfigurer.")
    return 1 if fautifs else 0


def trouver(nom, env):
    chemin = shutil.which(nom, path=next(v for c, v in env.items() if c.upper() == "PATH"))
    if not chemin:
        raise Refus(f"{nom} est introuvable : voir .claude/skills/eden-build/SKILL.md.")
    return chemin


def partager_dependances(principal):
    """.cache/cpm du worktree pointe vers celui du dossier principal, pour ne télécharger qu'une fois."""
    commun, local = principal / ".cache" / "cpm", RACINE / ".cache" / "cpm"
    commun.mkdir(parents=True, exist_ok=True)
    if local.exists() or RACINE == principal:
        return
    local.parent.mkdir(parents=True, exist_ok=True)
    if os.name == "nt":
        subprocess.run(["cmd", "/c", "mklink", "/J", str(local), str(commun)], check=True, stdout=subprocess.DEVNULL)
    else:
        local.symlink_to(commun, target_is_directory=True)


def isoler_donnees():
    """Eden préfère un dossier « user » voisin de l'exécutable à celui de l'utilisateur (path_util.cpp)."""
    if os.name != "nt":
        # Ailleurs, Eden le cherche dans le dossier courant : à traiter avant d'y lancer les tests.
        raise Refus("isolement des données prévu sous Windows seulement : tests non lancés.")
    (BUILD / "bin" / "user").mkdir(parents=True, exist_ok=True)


def lancer(commande, env, limite=None):
    # Priorité réduite : le poste reste utilisable pendant une compilation.
    options = {"creationflags": subprocess.BELOW_NORMAL_PRIORITY_CLASS} if os.name == "nt" else {}
    return subprocess.run(commande, cwd=RACINE, env=env, stdin=subprocess.DEVNULL, timeout=limite, **options).returncode


def compiler(env, cible, reconfigurer):
    cmake = trouver("cmake", env)
    trouver("ninja", env)
    if reconfigurer or not (BUILD / "build.ninja").is_file():
        # --fresh : sans lui, CMake garde les anciens outils et les anciennes options de compilation.
        code = lancer([cmake, "--fresh", "-S", ".", "-B", "build", *OPTIONS], env)
        if code:
            return code
    taches = str(max(2, (os.cpu_count() or 4) * 4 // 5))
    return lancer([cmake, "--build", "build", "--parallel", taches, *(["--target", cible] if cible else [])], env)


def programme_tests():
    return [str(BUILD / "bin" / ("tests.exe" if os.name == "nt" else "tests"))]


def compter(tests, code):
    suite = {"nom": "eden", "reussis": 0, "echecs": 0, "ignores": 0, "liste_echecs": [], "liste_ignores": [], "code": code}
    for test in tests:
        resultat = test.find("OverallResult")
        if resultat is None or resultat.get("success") != "true":
            suite["echecs"] += 1
            suite["liste_echecs"].append(test.get("name"))
        elif int(resultat.get("skips", "0")):
            suite["ignores"] += 1
            suite["liste_ignores"].append(test.get("name"))
        else:
            suite["reussis"] += 1
    return suite


def tests_commences(rapport):
    """Tests terminés d'un rapport coupé, et nom de celui qui était en cours."""
    termines, en_cours = [], None
    lecteur = ET.XMLPullParser(("start", "end"))
    with contextlib.suppress(OSError, ET.ParseError):
        lecteur.feed(rapport.read_bytes())
        for evenement, element in lecteur.read_events():
            if element.tag == "TestCase" and evenement == "start":
                en_cours = element.get("name")
            elif element.tag == "TestCase":
                termines.append(element)
                en_cours = None
    return termines, en_cours


def suite_eden(env, filtre):
    """Tests Catch2 : un rapport XML, dont les chiffres sont recoupés avec le code de retour."""
    with tempfile.TemporaryDirectory(prefix="tests-") as dossier:
        rapport = Path(dossier) / "rapport.xml"
        try:
            code = lancer([*programme_tests(), *([filtre] if filtre else []), "--reporter", f"XML::out={rapport}",
                           "--reporter", "console::out=-", "--allow-running-no-tests"], env, LIMITE_TESTS)
        except subprocess.TimeoutExpired:
            # Un test figé est un échec : le nommer, avec les échecs déjà survenus.
            termines, en_cours = tests_commences(rapport)
            suite = compter(termines, 1)
            suite["echecs"] += 1
            suite["liste_echecs"].append(f"suite figée, arrêtée après {LIMITE_TESTS} s, pendant : {en_cours or 'inconnu'}")
            print("\n".join(suite["liste_echecs"]))
            return suite
        try:
            arbre = ET.parse(rapport)
        except (OSError, ET.ParseError):
            suite = compter([], code or 1)
            suite.update(echecs=1, liste_echecs=["rapport de tests absent ou illisible"])
            return suite
    return compter(arbre.iter("TestCase"), code)


def suite_outils():
    """Tests des hooks et des scripts."""
    r = subprocess.run([sys.executable, "-B", str(RACINE / "tests" / "lancer.py")], cwd=RACINE, stdin=subprocess.DEVNULL,
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    print(r.stdout[-3000:])
    echecs = re.findall(r"^ÉCHEC\s+(\S+)", r.stdout, re.M)
    return {"nom": "outils", "reussis": len(re.findall(r"^ok\s", r.stdout, re.M)), "echecs": len(echecs), "ignores": 0,
            "liste_echecs": echecs, "liste_ignores": [], "code": r.returncode}


def main():
    for flux in (sys.stdout, sys.stderr):
        flux.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
    analyse = argparse.ArgumentParser(description="Compile et teste Eden.")
    analyse.add_argument("--cible", help="cible CMake (tout par défaut)")
    analyse.add_argument("--reconfigurer", action="store_true")
    analyse.add_argument("--tests", action="store_true", help="lancer aussi les suites de tests")
    analyse.add_argument("--filtre", help="filtre Catch2 : seulement ces tests d'Eden, sans la suite des outils")
    analyse.add_argument("--essai", choices=sorted(ESSAIS), help="essai obligatoire avant main")
    analyse.add_argument("--resultats", type=Path, help="fichier JSON des résultats, lu par valider.py")
    choix = analyse.parse_args()

    principal = dossier_principal(RACINE)
    env = preparer_environnement(principal)
    partager_dependances(principal)
    if os.name == "nt" or choix.tests:
        isoler_donnees()
    code = compiler(env, choix.cible, choix.reconfigurer)
    if code == 0 and os.name == "nt":
        code = verifier_confidentialite()
    resultats = {"compilation": "réussie" if code == 0 else "échouée", "suites": []}
    if code == 0 and choix.tests:
        filtre = ESSAIS[choix.essai] if choix.essai else choix.filtre
        resultats["suites"].append(suite_eden(env, filtre))
        if not filtre:
            resultats["suites"].append(suite_outils())
        for suite in resultats["suites"]:
            print(f"{suite['nom']} : {suite['reussis']} réussis, {suite['echecs']} échoués, {suite['ignores']} ignorés")
            code = code or suite["code"] or (1 if suite["echecs"] else 0)
    if choix.resultats:
        choix.resultats.write_text(json.dumps(resultats, ensure_ascii=False), encoding="utf-8")
    sys.exit(code)


if __name__ == "__main__":
    try:
        main()
    except (Refus, ListeAbsente, OSError, subprocess.SubprocessError) as erreur:
        sys.exit(f"ERREUR : {erreur}")
