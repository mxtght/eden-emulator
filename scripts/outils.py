"""Installe dans Artefact/outils/ les outils de compilation portables, à des versions et empreintes figées.

  python scripts/outils.py                 installe ce qui manque
  python scripts/outils.py --dossier <d>   installe ailleurs (essai)

Les composants à installer soi-même (Visual Studio Build Tools, LLVM) sont dans Documentation/README.md.
Windows seulement : ailleurs, utiliser les paquets du système (docs/Deps.md).
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path

from validation import Refus, dossier_principal

PIP = {
    "cmake==4.5.2": "e09c9d6a270c6c2dbf3cc281003c2e9b99d6675a17256b6ea8bbf27be88c88e4",
    "ninja==1.13.0": "fb8ee8719f8af47fed145cced4a85f0755dd55d45b2bddaf7431fa89803c5f3e",
}
MSYS2 = "https://mirror.msys2.org/mingw/clang64/mingw-w64-clang-x86_64-"
GLSLANG = {
    "glslang-16.7.0-1-any.pkg.tar.zst": "b4af5d5708ba219f52a310e58f438861ed2cac0d989a83abc1e81c509e0a32c1",
    "spirv-tools-3~1.4.370.0-1-any.pkg.tar.zst": "0d2001fb1f5563fbd1b1c0282527f6f1c2b6046e379e9df15009914bd28e641b",
    "libc++-runtime-23.1.8-1-any.pkg.tar.zst": "4a5930642e2763b04c2d217d2c65fd07cf803ea5e99c4c190a7f73ecc14bc7c1",
    "libunwind-23.1.8-1-any.pkg.tar.zst": "8d4c687167cb1d9662b8c8e86e927c832204fe634a5af588645a790065c7970b",
}
NSIS = "3.13"
NSIS_EMPREINTE = "ba63dffc4410ee89193e1cb5a41989991bd77c61068da17e3156d136b7b0b3d8"


def telecharger(adresse, empreinte, destination):
    with urllib.request.urlopen(adresse, timeout=120) as reponse, open(destination, "wb") as fichier:
        shutil.copyfileobj(reponse, fichier)
    obtenue = hashlib.sha256(destination.read_bytes()).hexdigest()
    if obtenue != empreinte:
        raise Refus(f"empreinte inattendue pour {adresse} : {obtenue}. Fichier rejeté.")


def extraire(archive, dossier, *membres):
    # tar de Windows lit le zst, contrairement à la bibliothèque standard de Python 3.9.
    tar = Path(os.environ["SystemRoot"]) / "System32" / "tar.exe"
    subprocess.run([str(tar), "-xf", str(archive), *membres], cwd=dossier, check=True)


def installer(nom, final, preparer):
    """Prépare à côté puis renomme : une installation interrompue ne passe jamais pour complète."""
    if final.exists():
        print(f"[ok]        {nom}")
        return
    final.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".installation-", dir=final.parent) as temporaire:
        contenu = Path(temporaire) / "contenu"
        contenu.mkdir()
        preparer(Path(temporaire), contenu)
        for reste in range(20, -1, -1):
            try:
                contenu.rename(final)
                break
            except PermissionError:
                # L'antivirus lit encore les fichiers extraits.
                if not reste:
                    raise
                time.sleep(1)
    print(f"[installé]  {nom}")


def fonctionne(programme):
    try:
        return subprocess.run([str(programme), "--version"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
    except OSError:
        return False


def main():
    for flux in (sys.stdout, sys.stderr):
        flux.reconfigure(encoding="utf-8", errors="replace")
    analyse = argparse.ArgumentParser(description="Installe les outils de compilation portables.")
    analyse.add_argument("--dossier", type=Path)
    choix = analyse.parse_args()
    if os.name != "nt":
        raise Refus("Windows seulement. Ailleurs, voir docs/Deps.md.")
    outils = choix.dossier or dossier_principal(Path(__file__).resolve().parents[1]) / "Artefact" / "outils"

    def glslang(temporaire, contenu):
        for numero, (fichier, empreinte) in enumerate(GLSLANG.items()):
            archive = temporaire / f"{numero}.tar.zst"
            telecharger(MSYS2 + fichier, empreinte, archive)
            extraire(archive, contenu, "clang64/bin")

    installer("glslang", outils / "glslang", glslang)

    def nsis(temporaire, contenu):
        archive = temporaire / "nsis.zip"
        telecharger(f"https://downloads.sourceforge.net/project/nsis/NSIS%203/{NSIS}/nsis-{NSIS}.zip", NSIS_EMPREINTE, archive)
        extraire(archive, contenu, "--strip-components=1")

    installer("NSIS", outils / "nsis", nsis)

    # Un environnement virtuel contient son propre chemin : il se crée sur place.
    venv = outils / "venv"
    python = venv / "Scripts" / "python.exe"
    if not all(fonctionne(venv / "Scripts" / f"{nom}.exe") for nom in ("cmake", "ninja")):
        # « --clear » : après un déplacement du projet, l'ancien garde ses anciens chemins.
        subprocess.run([sys.executable, "-m", "venv", "--clear", str(venv)], check=True)
        with tempfile.TemporaryDirectory(prefix="outils-") as temporaire:
            liste = Path(temporaire) / "liste.txt"
            liste.write_text("".join(f"{nom} --hash=sha256:{empreinte}\n" for nom, empreinte in PIP.items()), encoding="utf-8")
            subprocess.run([str(python), "-m", "pip", "install", "--quiet", "--disable-pip-version-check", "--only-binary=:all:",
                            "--require-hashes", "-r", str(liste)], check=True)
        print("[installé]  cmake et ninja")
    else:
        print("[ok]        cmake et ninja")
    for commande in ([outils / "glslang/clang64/bin/glslangValidator.exe"],
                     [venv / "Scripts/cmake.exe"], [venv / "Scripts/ninja.exe"]):
        subprocess.run([str(commande[0]), "--version"], check=True, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    try:
        main()
    except (Refus, OSError, subprocess.SubprocessError) as erreur:
        sys.exit(f"ERREUR : {erreur}")
