"""Crée dans Artefact/exports/ une archive chiffrée de Secrets/, d'Artefact/ et des réglages internes (dossier principal).

Usage : python scripts/exporter.py
"""
import argparse
import errno
import hashlib
import os
import subprocess
import sys
import tarfile
from datetime import datetime
from pathlib import Path

from commun import (
    DOSSIERS, INTERNES, VERSIONNES, Erreur, exiger_gpg, git, lire_archive, lire_mot_de_passe, message_gpg, preparer_sorties,
    processus_gpg, worktrees,
)

CHIFFREMENT = ["--symmetric", "--cipher-algo", "AES256", "--s2k-digest-algo", "SHA512", "--s2k-count", "65011712",
               "--compress-algo", "none"]


class LectureControlee:
    """Calcule l'empreinte de ce qui est réellement écrit dans l'archive."""

    def __init__(self, flux):
        self.flux, self.somme = flux, hashlib.sha256()

    def read(self, taille=-1):
        bloc = self.flux.read(taille)
        self.somme.update(bloc)
        return bloc


def lever(erreur):
    raise erreur


def elements(racine):
    """Dossiers et fichiers à exporter, sauf les outils que scripts/outils.py recrée ; les liens vers des dossiers sont signalés et ignorés."""
    for dossier in (*DOSSIERS, *INTERNES):
        if (racine / dossier).is_file():
            yield racine / dossier, dossier
        for courant, sous_dossiers, fichiers in os.walk(racine / dossier, onerror=lever if (racine / dossier).is_dir() else None):
            sous_dossiers[:] = [s for s in sous_dossiers if s != "__pycache__" or dossier in DOSSIERS]
            relatif = Path(courant).relative_to(racine)
            if relatif.as_posix() == "Artefact":
                sous_dossiers[:] = [s for s in sous_dossiers if s.lower() != "exports"]
            elif relatif.as_posix() == "Artefact/outils":
                sous_dossiers[:] = [s for s in sous_dossiers if s.lower() not in ("glslang", "venv")]
            for nom in list(sous_dossiers):
                if (Path(courant) / nom).is_symlink():
                    print(f"ATTENTION : lien vers un dossier ignoré : {relatif / nom}")
                    sous_dossiers.remove(nom)
            yield Path(courant), relatif.as_posix()
            for nom in sorted(fichiers):
                yield Path(courant) / nom, (relatif / nom).as_posix()


def oublies_dans_les_worktrees(racine):
    """Fichiers présents seulement dans un worktree : ils ne seraient pas exportés."""
    for worktree in worktrees(racine)[1:]:
        for dossier in DOSSIERS:
            for fichier in (worktree / dossier).rglob("*"):
                relatif = fichier.relative_to(worktree)
                if fichier.is_file() and relatif.as_posix() not in VERSIONNES and not (racine / relatif).exists():
                    yield fichier


def internes_differents(racine):
    """Réglages internes modifiés dans un worktree sans être reportés dans le dossier principal."""
    for worktree in worktrees(racine)[1:]:
        for interne in INTERNES:
            base = worktree / interne
            for fichier in [base] if base.is_file() else base.rglob("*"):
                original = racine / fichier.relative_to(worktree)
                if fichier.is_file() and "__pycache__" not in fichier.parts and (
                        not original.is_file() or original.read_bytes() != fichier.read_bytes()):
                    yield fichier


def exporter(racine, mot):
    exports = racine / "Artefact" / "exports"
    exports.mkdir(parents=True, exist_ok=True)
    cible = exports / f"export_{datetime.now():%Y-%m-%d_%H%M%S}.tar.gz.gpg"
    partiel = cible.with_suffix(".partiel")
    attendu = {}
    try:
        with open(partiel, "xb") as sortie, processus_gpg(CHIFFREMENT, sortie) as gpg:
            try:
                gpg.stdin.write(mot.encode("utf-8") + b"\n")
                with tarfile.open(fileobj=gpg.stdin, mode="w|gz", dereference=True) as archive:
                    for chemin, nom in elements(racine):
                        info = archive.gettarinfo(str(chemin), nom)
                        if info is None:
                            raise Erreur(f"Type de fichier non pris en charge : {nom}")
                        if info.islnk():  # Second lien physique vers un fichier déjà archivé : copie complète.
                            info.type, info.linkname, info.size = tarfile.REGTYPE, "", chemin.stat().st_size
                        info.uname = info.gname = ""
                        if info.isdir():
                            archive.addfile(info)
                            attendu[nom] = None
                            continue
                        with open(chemin, "rb") as source:
                            lecture = LectureControlee(source)
                            archive.addfile(info, lecture)
                        attendu[nom] = lecture.somme.hexdigest()
                gpg.stdin.close()
            except OSError as erreur:
                # Écrire vers un programme arrêté : BrokenPipeError, ou EINVAL sous Windows. Le reste vient des fichiers lus.
                if not isinstance(erreur, BrokenPipeError) and erreur.errno != errno.EINVAL:
                    raise
                try:
                    gpg.wait(5)
                except subprocess.TimeoutExpired:
                    raise erreur from None
                raise Erreur(f"gpg s'est arrêté : {message_gpg(gpg)}") from None
            details = message_gpg(gpg)
            if gpg.wait() != 0:
                raise Erreur(f"Échec du chiffrement : {details}")
        if lire_archive(partiel, mot) != attendu:
            raise Erreur("La relecture de l'archive ne correspond pas aux fichiers d'origine.")
        partiel.rename(cible)
    finally:
        partiel.unlink(missing_ok=True)
    return cible, sum(1 for valeur in attendu.values() if valeur)


def main():
    preparer_sorties()
    options = argparse.ArgumentParser(description="Exporte Secrets/, Artefact/ et les réglages internes dans une archive chiffrée.")
    options.add_argument("--mot-de-passe-stdin", action="store_true", help="lire le mot de passe sur l'entrée standard")
    choix = options.parse_args()

    racine = worktrees(Path(__file__).resolve().parent)[0]
    exiger_gpg()
    for dossier in DOSSIERS:
        if not (racine / dossier).is_dir():
            raise Erreur(f"{racine / dossier} est absent : rien à exporter.")
    for interne in INTERNES:
        if not (racine / interne).exists():
            raise Erreur(f"{racine / interne} est absent : le remettre en place avant d'exporter.")
    for fichier in oublies_dans_les_worktrees(racine):
        print(f"ATTENTION : présent seulement dans un worktree, non exporté : {fichier}")
    for element in [*(racine / ".claude").iterdir(), racine / "CLAUDE.local.md"]:
        nom = element.relative_to(racine).as_posix()
        if element.exists() and nom not in (*INTERNES, ".claude/worktrees", ".claude/settings.local.json"):
            print(f"ATTENTION : ignoré par Git et non exporté : {nom}. L'ajouter à INTERNES dans scripts/commun.py.")
    for fichier in internes_differents(racine):
        print(f"ATTENTION : différent du dossier principal, version du worktree non exportée : {fichier}")
    cible, nombre = exporter(racine, lire_mot_de_passe(choix.mot_de_passe_stdin, confirmer=True))
    print(f"Archive créée et vérifiée ({nombre} fichiers) : {cible}")
    print("Conserver le mot de passe séparément : sans lui, l'archive est irrécupérable.")
    if git(racine, "remote")[1]:
        print("Penser à pousser les commits : l'archive ne contient pas l'historique Git.")
    else:
        print("ATTENTION : aucun dépôt distant configuré. Transporter aussi le dépôt Git (voir Documentation/README.md).")


if __name__ == "__main__":
    try:
        main()
    except (Erreur, OSError, subprocess.SubprocessError) as erreur:
        sys.exit(f"ERREUR : {erreur}")
