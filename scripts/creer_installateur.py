"""Fabrique l'installateur Windows à partir des programmes déjà compilés dans build/bin/.

  python scripts/creer_installateur.py --version 0.1.0
  python scripts/creer_installateur.py --version 0.1.0 --preparer   contenu seulement, sans NSIS

Résultat : Artefact/installateurs/ du dossier principal. Les bibliothèques de Microsoft nécessaires
sont placées à côté d'eden.exe : rien d'autre n'est à installer sur le PC de l'utilisateur.
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from validation import Refus, dossier_principal
from vie_privee import ListeAbsente, binaire_personnel, noms_du_poste

RACINE = Path(__file__).resolve().parents[1]
PROGRAMMES = ("eden.exe", "eden-cli.exe")
IMPORT = re.compile(r"^\s*Name:\s*(\S+)", re.M)
# Fournies par Visual Studio, absentes d'un Windows neuf. Les api-ms-win-crt-* sont dans Windows.
SYSTEME = Path(os.environ.get("SystemRoot", "C:/Windows")) / "System32"
MICROSOFT = re.compile(r"^(?:msvcp|vcruntime|concrt|vccorlib)\d+\w*\.dll$", re.I)


def imports(programme):
    lecteur = shutil.which("llvm-readobj") or str(Path(os.environ["ProgramFiles"]) / "LLVM/bin/llvm-readobj.exe")
    r = subprocess.run([lecteur, "--coff-imports", str(programme)], capture_output=True, text=True, check=True)
    return {nom.lower() for nom in IMPORT.findall(r.stdout)}


def bibliotheques_microsoft():
    """Dossier redistribuable le plus récent : une version plus ancienne que le compilateur ne convient pas."""
    base = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio"
    dossiers = [d for d in base.glob("*/*/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT") if d.is_dir()]
    if not dossiers:
        raise Refus("bibliothèques redistribuables de Visual Studio introuvables.")
    return max(dossiers, key=lambda d: [int(n) for n in d.parents[1].name.split(".")])


def bibliotheques_requises(programmes, source):
    """Celles des programmes, puis celles dont elles dépendent elles-mêmes."""
    requises, a_lire = {}, list(programmes)
    while a_lire:
        for nom in imports(a_lire.pop()):
            if not MICROSOFT.match(nom):
                # Le reste doit venir de Windows, sinon Eden ne démarrerait pas ailleurs.
                if not nom.startswith(("api-ms-", "ext-ms-")) and not (SYSTEME / nom).is_file():
                    raise Refus(f"{nom} n'est ni dans Windows ni dans l'installateur.")
            elif nom not in requises:
                chemin = source / nom
                if not chemin.is_file():
                    raise Refus(f"{nom} est nécessaire mais absente de {source.name}.")
                requises[nom] = chemin
                a_lire.append(chemin)
    return sorted(requises.values())


def verifier_revision(contenu, commit, version):
    """Le programme affiche la révision lue à la configuration de CMake : elle doit être celle du commit livré."""
    attendue = commit[:10] + ("-" if "-" in version else "-cloud-sync-main")
    if attendue.encode() not in contenu:
        raise Refus(f"eden.exe n'affiche pas la révision {attendue}. Se placer sur la bonne branche, puis lancer "
                    "scripts/compiler.py --reconfigurer.")


def verifier_compilation(modifications, cache):
    """Un programme livré vient d'un commit exact et convient à tout processeur pris en charge par Eden."""
    if modifications.strip():
        raise Refus("des fichiers suivis par Git sont modifiés : commiter, puis recommencer.")
    reglage = re.search(r"^YUZU_BUILD_PRESET:\w+=(.*)$", cache, re.M)
    if not reglage or reglage.group(1).strip() not in ("custom", "generic") or re.search(r"[-/](?:march|mtune|mcpu|arch)[=:]|-m(?:avx|bmi|fma|sse4)", cache):
        raise Refus("compilation réservée à certains processeurs. Relancer scripts/compiler.py --reconfigurer.")


def git(*arguments):
    return subprocess.run(["git", *arguments], cwd=RACINE, capture_output=True, text=True, encoding="utf-8", check=True).stdout


def preparer(contenu, version):
    binaires = RACINE / "build" / "bin"
    programmes = [binaires / nom for nom in PROGRAMMES]
    absents = [p.name for p in programmes if not p.is_file()]
    if absents:
        raise Refus(f"{', '.join(absents)} absent de build/bin : lancer scripts/compiler.py.")
    verifier_compilation(git("status", "--porcelain", "--untracked-files=no"),
                         (RACINE / "build/CMakeCache.txt").read_text(encoding="utf-8", errors="replace"))
    # Sans effet si tout est à jour : écarte un programme compilé avant le dernier changement.
    if subprocess.run([sys.executable, "-B", str(RACINE / "scripts/compiler.py")], stdout=subprocess.DEVNULL).returncode:
        raise Refus("la compilation a échoué : lancer scripts/compiler.py.")
    verifier_revision(programmes[0].read_bytes(), git("rev-parse", "HEAD").strip(), version)
    for fichier in [*programmes, *bibliotheques_requises(programmes, bibliotheques_microsoft()),
                    RACINE / "LICENSE.txt"]:
        shutil.copyfile(fichier, contenu / fichier.name)
    shutil.copytree(RACINE / "LICENSES", contenu / "LICENSES")
    noms = noms_du_poste(RACINE)
    fautifs = [f.name for f in contenu.rglob("*") if f.is_file() and binaire_personnel(f.read_bytes(), noms)]
    if fautifs:
        raise Refus(f"donnée personnelle dans {', '.join(fautifs)} : installateur non fabriqué.")


def liste_de_desinstallation(contenu):
    """Un par un : un dossier choisi par l'utilisateur peut contenir autre chose que nos fichiers."""
    fichiers = sorted(f.relative_to(contenu) for f in contenu.rglob("*") if f.is_file())
    dossiers = sorted((d.relative_to(contenu) for d in contenu.rglob("*") if d.is_dir()), reverse=True)
    return "".join([*(f'Delete "$INSTDIR\\{f}"\n' for f in fichiers), *(f'RMDir "$INSTDIR\\{d}"\n' for d in dossiers)])


def trouver_nsis(principal):
    chemin = principal / "Artefact/outils/nsis/makensis.exe"
    if not chemin.is_file():
        raise Refus("NSIS (makensis.exe) introuvable : lancer scripts/outils.py.")
    return chemin


def main():
    for flux in (sys.stdout, sys.stderr):
        flux.reconfigure(encoding="utf-8", errors="replace")
    analyse = argparse.ArgumentParser(description="Fabrique l'installateur Windows.")
    analyse.add_argument("--version", required=True)
    analyse.add_argument("--preparer", action="store_true", help="contenu seulement, sans installateur")
    choix = analyse.parse_args()
    if os.name != "nt":
        raise Refus("Windows seulement.")
    if not re.fullmatch(r"\d+(?:\.\d+){1,3}(?:-[a-z0-9.]+)?", choix.version):
        raise Refus("version attendue : 1.2.3 ou 1.2.3-essai.")

    principal = dossier_principal(RACINE)
    sortie = principal / "Artefact" / "installateurs"
    sortie.mkdir(parents=True, exist_ok=True)
    nom = f"Eden-Cloud-Sync-{choix.version}-windows-x64"
    with tempfile.TemporaryDirectory(prefix=".preparation-", dir=sortie) as temporaire:
        contenu = Path(temporaire) / nom
        contenu.mkdir()
        preparer(contenu, choix.version)
        if choix.preparer:
            final = sortie / nom
            if final.exists():
                raise Refus(f"{final.name} existe déjà.")
            contenu.rename(final)
        else:
            liste = Path(temporaire) / "fichiers.nsh"
            liste.write_text(liste_de_desinstallation(contenu), encoding="utf-8-sig")
            final = sortie / f"{nom}-installateur.exe"
            subprocess.run([str(trouver_nsis(principal)), "/V2", "/WX", "/INPUTCHARSET", "UTF8",
                            f"/DPRODUCT_VERSION={choix.version}", f"/DSOURCE_DIR={contenu}", f"/DFILES_LIST={liste}",
                            f"/DREPOSITORY={RACINE}", f"/DOUTPUT={final}", str(RACINE / "scripts/installateur.nsi")],
                           check=True)
            # Le contenu, compressé ici, a été contrôlé avant l'assemblage. Reste ce que NSIS ajoute.
            if binaire_personnel(final.read_bytes(), noms_du_poste(RACINE)):
                final.unlink()
                raise Refus("l'installateur contient une donnée personnelle : supprimé.")
            print(f"SHA-256 : {hashlib.sha256(final.read_bytes()).hexdigest()}")
    print(f"Prêt : Artefact/installateurs/{final.name}")


if __name__ == "__main__":
    try:
        main()
    except (Refus, ListeAbsente, OSError, subprocess.SubprocessError) as erreur:
        sys.exit(f"ERREUR : {erreur}")
