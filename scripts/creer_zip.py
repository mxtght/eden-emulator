"""Compile Eden et fabrique son zip pour Windows amd64 v3, comme Eden-CI/Workflow : mêmes outils, options et noms.

  python scripts/creer_zip.py nightly            compile, contrôle et crée le zip
  python scripts/creer_zip.py nightly --tests    lance aussi les tests d'Eden compilés avec ces options

Résultat : Artefact/versions/ du dossier principal, jamais publié. Outils : MSYS2 et profil PGO, voir
.claude/skills/eden-build/SKILL.md. Seuls écarts avec Eden : mises à jour intégrées désactivées (elles
installeraient un Eden sans Cloud Sync), tests compilés mais non livrés, chemins du poste masqués.
"""
import argparse
import ctypes
import hashlib
import os
import re
import subprocess
import sys
import zipfile
from pathlib import Path

from compiler import partager_dependances
from validation import DEV, Refus, dossier_principal
from vie_privee import ListeAbsente, binaire_personnel, noms_du_poste

RACINE = Path(__file__).resolve().parents[1]
PROGRAMMES = ("eden.exe", "eden-cli.exe")
VARIANTE = "amd64-clang-pgo"
IMPORT = re.compile(r"^\s*DLL Name:\s*(\S+)", re.M)
SYSTEME = Path(os.environ.get("SystemRoot", "C:/Windows")) / "System32"
# Fournies par Visual Studio ou MSYS2, parfois déposées dans System32 par un autre logiciel.
AJOUTEES = re.compile(r"^(?:msvcp|vcruntime|concrt|vccorlib|libstdc|libgcc|libwinpthread|libc\+\+)", re.I)


def git(*arguments):
    return subprocess.run(["git", *arguments], cwd=RACINE, capture_output=True, text=True, encoding="utf-8", check=True).stdout.strip()


def chemin_court(chemin):
    """Nom sans espace fourni par Windows : windres ne sait pas lancer un programme dont le chemin en contient."""
    tampon = ctypes.create_unicode_buffer(1024)
    if not ctypes.windll.kernel32.GetShortPathNameW(str(chemin), tampon, len(tampon)) or " " in tampon.value:
        raise Refus(f"{chemin.name} : aucun chemin sans espace. Déplacer le projet dans un dossier sans espace.")
    return Path(tampon.value).as_posix()


def options(principal, msys):
    """Options de .ci/build/configure.sh et targets.sh, pour TARGET=amd64, COMPILER=clang et PGO_TARGET=pgo."""
    reglages = ["-march=x86-64-v3", "-mtune=generic", "-O3", f'"-fprofile-use={(msys.parent / "eden.profdata").as_posix()}"', "-Wno-backend-plugin",
                "-Wno-profile-instr-unprofiled", "-Wno-profile-instr-out-of-date"]
    # Du chemin le plus général au plus précis : clang applique la dernière règle qui convient.
    reglages += [f'"-ffile-prefix-map={forme}={nom}"' for dossier, nom in ((Path.home(), "home"), (principal, "eden"), (RACINE, "eden"))
                 for forme in (str(dossier).replace("\\", "\\\\"), dossier.as_posix())]
    drapeaux = " ".join(reglages)
    return ["-G", "Ninja", "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=Release", "-DYUZU_USE_QT_MULTIMEDIA=OFF",
            "-DYUZU_USE_QT_WEB_ENGINE=OFF", "-DENABLE_QT_TRANSLATION=ON", "-DENABLE_UPDATE_CHECKER=OFF", "-DUSE_CCACHE=OFF",
            "-DUSE_DISCORD_PRESENCE=ON", "-DYUZU_USE_BUNDLED_SIRIT=ON", "-DYUZU_USE_BUNDLED_FFMPEG=ON",
            "-DYUZU_USE_BUNDLED_MOLTENVK=ON", "-DYUZU_DISABLE_LLVM=ON", "-DYUZU_STATIC_BUILD=ON", "-DYUZU_USE_BUNDLED_QT=ON",
            "-DYUZU_CMD=ON", "-DYUZU_ROOM_STANDALONE=OFF", "-DBUILD_ID=amd64", "-DNIGHTLY_BUILD=ON",
            "-DYUZU_USE_BUNDLED_SDL3=ON", "-DYUZU_USE_BUNDLED_SDL2=ON", "-DYUZU_USE_BUNDLED_OPENSSL=ON",
            "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++",
            f"-DCMAKE_RC_COMPILER={chemin_court(msys / 'ucrt64/bin/windres.exe')}", "-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld",
            f"-DCMAKE_C_FLAGS={drapeaux}", f"-DCMAKE_CXX_FLAGS={drapeaux}", "-DYUZU_TESTS=ON"]


def lancer(msys, commande):
    """Dans l'environnement UCRT64 de MSYS2, sans les outils du poste. Priorité réduite, le poste reste utilisable."""
    env = {**os.environ, "MSYSTEM": "UCRT64", "MSYS2_PATH_TYPE": "minimal", "CHERE_INVOKING": "1", "LANG": "C.UTF-8",
           "MSYS2_ARG_CONV_EXCL": "*",
           # La liste propre à UCRT64 reste vide quand le chemin du projet contient une espace.
           "SSL_CERT_FILE": (msys / "usr/ssl/certs/ca-bundle.crt").as_posix()}
    for nom in ("CFLAGS", "CXXFLAGS", "LDFLAGS", "CC", "CXX"):
        env.pop(nom, None)
    r = subprocess.run([str(msys / "usr/bin/bash.exe"), "-lc", 'exec "$@"', "_", *commande], cwd=RACINE, env=env,
                       stdin=subprocess.DEVNULL, creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS)
    if r.returncode:
        raise Refus(f"{commande[0]} a échoué (code {r.returncode}).")


def compiler(msys, construction, principal, commit):
    """Eden lit la révision affichée dans ces deux fichiers, comme dans ses propres fabrications."""
    revision = {RACINE / "GIT-COMMIT": commit, RACINE / "GIT-REFSPEC": DEV}
    if any(f.exists() for f in revision):
        raise Refus("GIT-COMMIT ou GIT-REFSPEC existe déjà : les retirer, puis recommencer.")
    try:
        for fichier, texte in revision.items():
            fichier.write_text(texte + "\n", encoding="utf-8")
        lancer(msys, ["cmake", "-S", ".", "-B", construction.name, *options(principal, msys)])
    finally:
        for fichier in revision:
            fichier.unlink(missing_ok=True)
    taches = str(max(2, (os.cpu_count() or 4) * 4 // 5))
    lancer(msys, ["cmake", "--build", construction.name, "--parallel", taches])


def verifier_options(cache):
    """Le programme doit convenir à tout processeur v3, et ne jamais se remplacer par un Eden sans Cloud Sync."""
    for option, valeur in (("NIGHTLY_BUILD", "ON"), ("YUZU_STATIC_BUILD", "ON"), ("ENABLE_UPDATE_CHECKER", "OFF")):
        # CMake note le type UNINITIALIZED quand Eden fixe l'option avant de la déclarer.
        if not re.search(rf"^{option}:\w+={valeur}$", cache, re.M):
            raise Refus(f"option absente de la compilation : {option}={valeur}.")
    for langage in ("C", "CXX"):
        reglage = re.search(rf"^CMAKE_{langage}_FLAGS:\w+=(.*)$", cache, re.M)
        if not reglage or set(re.findall(r"-m(?:arch|cpu)=\S+", reglage.group(1))) != {"-march=x86-64-v3"}:
            raise Refus("compilation non prévue pour tous les processeurs amd64 v3.")
        if "-fprofile-use=" not in reglage.group(1):
            raise Refus("compilation sans le profil PGO d'Eden.")


def verifier_imports(nom, imports, systeme=SYSTEME):
    """Aucune bibliothèque n'accompagne eden.exe : toutes doivent être dans un Windows neuf."""
    absentes = sorted(i for i in imports if not i.lower().startswith(("api-ms-", "ext-ms-"))
                      and (AJOUTEES.match(i) or not (systeme / i).is_file()))
    if absentes or not imports:
        raise Refus(f"{nom} dépend de bibliothèques absentes d'un Windows neuf : {', '.join(absentes) or 'liste vide'}.")


def contenu_du_zip(binaires, racine):
    """Celui d'Eden : programmes, LICENSE* et README* de la racine."""
    fichiers = [(binaires / nom, nom) for nom in PROGRAMMES]
    for source in sorted([*racine.glob("LICENSE*"), *racine.glob("README*")]):
        for f in sorted(source.rglob("*")) if source.is_dir() else [source]:
            if f.is_file():
                fichiers.append((f, f.relative_to(racine).as_posix()))
    absents = [nom for f, nom in fichiers if not f.is_file()]
    if absents:
        raise Refus(f"absent de la compilation : {', '.join(absents)}.")
    return fichiers


def ecrire_zip(fichiers, final, noms):
    """Contrôle chaque fichier, puis écrit à côté et renomme : un zip interrompu ne passe jamais pour complet."""
    if final.exists():
        raise Refus(f"{final.name} existe déjà.")
    fautifs = [nom for f, nom in fichiers if binaire_personnel(f.read_bytes(), noms)]
    if fautifs:
        raise Refus(f"donnée personnelle dans {', '.join(fautifs)} : zip non fabriqué.")
    provisoire = final.with_suffix(".partiel")
    with zipfile.ZipFile(provisoire, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for f, nom in fichiers:
            archive.write(f, nom)
    with zipfile.ZipFile(provisoire) as archive:
        if archive.testzip() or archive.namelist() != [nom for _, nom in fichiers]:
            raise Refus("le zip écrit est incorrect.")
    provisoire.rename(final)


def verifier_depot(commit):
    """Avant et après la compilation : le zip porte le nom d'un commit et ne doit contenir que lui."""
    if git("status", "--porcelain"):
        raise Refus("des fichiers ne sont pas commités : commiter, puis recommencer.")
    if git("rev-parse", "HEAD") != commit:
        raise Refus("un commit a été ajouté pendant la compilation : recommencer.")


def main():
    for flux in (sys.stdout, sys.stderr):
        flux.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
    analyse = argparse.ArgumentParser(description="Fabrique le zip Windows amd64 v3 d'Eden.")
    analyse.add_argument("canal", choices=("nightly",), help="la stable demande d'abord le portage sur v0.2.1")
    choix = analyse.parse_args()
    if os.name != "nt":
        raise Refus("Windows seulement.")
    principal = dossier_principal(RACINE)
    msys = principal / "Artefact/outils/msys2"
    for outil in (msys / "ucrt64/bin/clang.exe", msys.parent / "eden.profdata"):
        if not outil.is_file():
            raise Refus(f"{outil.name} introuvable : voir .claude/skills/eden-build/SKILL.md.")
    commit = git("rev-parse", "HEAD")
    verifier_depot(commit)
    sortie = principal / "Artefact/versions"
    sortie.mkdir(parents=True, exist_ok=True)
    final = sortie / f"Eden-Windows-{commit[:10]}-{VARIANTE}.zip"
    if final.exists():
        raise Refus(f"{final.name} existe déjà.")

    construction = RACINE / f"build-{choix.canal}"
    partager_dependances(principal)
    compiler(msys, construction, principal, commit)
    binaires = construction / "bin"
    # Eden préfère ce dossier à celui de l'utilisateur : aucun essai ne touche de vraies sauvegardes.
    (binaires / "user").mkdir(exist_ok=True)
    verifier_options((construction / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace"))
    fichiers = contenu_du_zip(binaires, RACINE)
    for nom in PROGRAMMES:
        lecture = subprocess.run([str(msys / "ucrt64/bin/objdump.exe"), "-p", str(binaires / nom)], capture_output=True, text=True, check=True)
        verifier_imports(nom, set(IMPORT.findall(lecture.stdout)))
    if commit[:10].encode() not in (binaires / "eden.exe").read_bytes():
        raise Refus("eden.exe n'affiche pas la révision de ce commit.")
    code = subprocess.run([str(binaires / "tests.exe")], cwd=binaires, stdin=subprocess.DEVNULL, timeout=900).returncode
    if code:
        raise Refus(f"tests d'Eden en échec (code {code}).")
    verifier_depot(commit)
    ecrire_zip(fichiers, final, noms_du_poste(RACINE))
    print(f"SHA-256 : {hashlib.sha256(final.read_bytes()).hexdigest()}")
    print(f"Prêt : Artefact/versions/{final.name}")


if __name__ == "__main__":
    try:
        main()
    except (Refus, ListeAbsente, OSError, subprocess.SubprocessError) as erreur:
        sys.exit(f"ERREUR : {erreur}")
