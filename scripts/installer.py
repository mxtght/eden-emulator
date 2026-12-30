"""Remet le projet en état sur un poste. Peut être relancé sans risque.

Usage : python scripts/installer.py [--archive chemin/export_....tar.gz.gpg]
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

from commun import (
    INTERNES, VERSIONNES, Erreur, archive_dechiffree, empreinte, git, inventaire, lire_archive, lire_mot_de_passe,
    preparer_sorties, trouver_gpg, verifier_membre, worktrees,
)

FORK = "https://github.com/mxtght/eden-emulator.git"
EDEN = "https://github.com/eden-emulator/mirror.git"
GIT_MINIMAL = (2, 30)  # Première version de « git worktree repair <chemin> ».


class Bilan:
    def __init__(self):
        self.problemes = []

    def ok(self, texte):
        print(f"[ok]      {texte}")

    def probleme(self, texte):
        self.problemes.append(texte)
        print(f"[À FAIRE] {texte}")


def verifier_prerequis(bilan):
    bilan.ok(f"Python {sys.version.split()[0]}")
    try:
        version = git(None, "--version")[1]
    except FileNotFoundError:
        raise Erreur("Git est introuvable : l'installer, puis relancer.") from None
    numeros = tuple(int(n) for n in re.findall(r"\d+", version)[:2])
    (bilan.ok if numeros >= GIT_MINIMAL else bilan.probleme)(f"{version} (minimum : 2.30)")
    if trouver_gpg():
        bilan.ok("GnuPG trouvé")
    else:
        bilan.probleme("GnuPG introuvable : nécessaire pour exporter ou restaurer (macOS : brew install gnupg).")


def verifier_identite(racine, bilan):
    for cle in ("user.name", "user.email"):
        valeur = git(racine, "config", "--get", cle)[1]
        if cle == "user.email" and valeur and not valeur.endswith("@users.noreply.github.com"):
            bilan.probleme("user.email n'est pas l'adresse noreply GitHub : git config user.email \"<id>+<compte>@users.noreply.github.com\"")
        elif valeur:
            bilan.ok(f"{cle} configuré")
        else:
            bilan.probleme(f"Identité Git absente : git config --global {cle} \"...\"")


def trouver_gh():
    candidat = Path(os.environ.get("ProgramFiles", "C:/Program Files")) / "GitHub CLI" / "gh.exe"
    return shutil.which("gh") or (str(candidat) if candidat.is_file() else None)


def configurer_github(racine, bilan):
    """Remotes, et connexion de gh utilisée par Git dans ce dépôt et ses worktrees. Le jeton n'est jamais lu."""
    for nom, url in (("origin", FORK), ("upstream", EDEN)):
        actuelle = git(racine, "config", "--get", f"remote.{nom}.url")[1]
        if not actuelle:
            git(racine, "remote", "add", nom, url)
        elif actuelle != url and nom == "origin" and not actuelle.startswith("https://github.com/"):
            git(racine, "remote", "set-url", nom, url)  # Clone d'un bundle ou d'une copie locale.
        elif actuelle != url:
            bilan.probleme(f"Remote {nom} inattendu : {actuelle} (attendu : {url})")
            continue
        bilan.ok(f"Remote {nom} : {url}")
    git(racine, "remote", "set-url", "--push", "upstream", "DESACTIVE")
    git(racine, "config", "remote.upstream.tagOpt", "--no-tags")

    gh = trouver_gh()
    if not gh:
        bilan.probleme("gh (GitHub CLI) introuvable : l'installer, puis lancer gh auth login.")
        return
    cle = "credential.https://github.com.helper"
    git(racine, "config", "--local", "--replace-all", cle, "")
    git(racine, "config", "--local", "--add", cle, f"!'{Path(gh).as_posix()}' auth git-credential")
    if subprocess.run([gh, "auth", "status", "--hostname", "github.com"], capture_output=True).returncode:
        bilan.probleme("Connexion GitHub absente : lancer gh auth login (compte propriétaire du fork).")
    else:
        bilan.ok("Connexion GitHub active, utilisée par Git dans ce dépôt")


def retablir_hooks(racine, bilan):
    if git(racine, "config", "--get", "core.hooksPath")[1] != ".githooks":
        git(racine, "config", "--replace-all", "core.hooksPath", ".githooks")
    if git(racine, "config", "--get", "core.hooksPath")[1] == ".githooks":
        bilan.ok("core.hooksPath = .githooks")
    else:
        bilan.probleme("core.hooksPath n'a pas pu être réglé sur .githooks.")
    if not (racine / ".githooks" / "pre-commit").is_file():
        bilan.probleme(".githooks/ est absent du dossier principal : la branche extraite n'a pas les hooks.")


def verifier_internes(racine, bilan):
    absents = [i for i in INTERNES if not (racine / i).exists()]
    if absents:
        bilan.probleme(f"Réglages internes absents ({', '.join(absents)}) : les contrôles de session ne tournent pas. "
                       "Les restaurer avec --archive.")
    else:
        bilan.ok("Réglages internes présents")


def confirmer(question):
    if not sys.stdin.isatty():
        return False
    return input(f"{question} [o/N] ").strip().lower() in ("o", "oui")


def ecrire(cible, source, mode=0o600, date=None, somme=None):
    """Écriture complète avant remplacement : une interruption ne laisse pas de fichier tronqué. somme : empreinte exigée."""
    cible.parent.mkdir(parents=True, exist_ok=True)
    provisoire = cible.with_name(cible.name + ".provisoire")
    try:
        with open(os.open(provisoire, os.O_WRONLY | os.O_CREAT | os.O_TRUNC | getattr(os, "O_BINARY", 0), 0o600), "wb") as sortie:
            for bloc in iter(lambda: source.read(1 << 20), b""):
                sortie.write(bloc)
        if somme is not None:
            with open(provisoire, "rb") as ecrit:
                if empreinte(ecrit) != somme:
                    raise Erreur(f"L'archive a changé pendant la restauration : {cible.name} n'a pas été écrit.")
        os.chmod(provisoire, mode)
        if date is not None:
            os.utime(provisoire, (date, date))
        os.replace(provisoire, cible)
    finally:
        provisoire.unlink(missing_ok=True)


def restaurer(racine, archive, mot, bilan):
    # Premier passage : contrôle complet avant d'écrire quoi que ce soit.
    contenu = lire_archive(archive, mot)
    a_ecrire, identiques = set(), 0
    for nom, somme in contenu.items():
        cible = racine / nom
        if nom in VERSIONNES:
            continue
        if somme is None:
            cible.mkdir(parents=True, exist_ok=True)
        elif not cible.exists():
            a_ecrire.add(nom)
        else:
            with open(cible, "rb") as existant:
                identique = empreinte(existant) == somme
            if identique:
                identiques += 1
            elif confirmer(f"{nom} existe avec un contenu différent. Le remplacer par la version de l'archive ?"):
                a_ecrire.add(nom)
            else:
                bilan.probleme(f"{nom} : version locale conservée, différente de celle de l'archive.")
    if a_ecrire:
        with archive_dechiffree(archive, mot) as flux:
            for membre in flux:
                verifier_membre(membre)
                if membre.name in a_ecrire:
                    mode = 0o600 if membre.name.startswith("Secrets/") else membre.mode & 0o777
                    ecrire(racine / membre.name, flux.extractfile(membre), mode, membre.mtime, contenu[membre.name])
    bilan.ok(f"Archive restaurée : {len(a_ecrire)} fichier(s) écrit(s), {identiques} déjà identique(s)")


def reparer_worktrees(racine, bilan):
    dossier = racine / ".claude" / "worktrees"
    chemins = [str(d) for d in sorted(dossier.glob("*")) if (d / ".git").is_file()]
    ok, sortie, erreur = git(racine, "worktree", "repair", *chemins)
    if not ok:
        bilan.probleme(f"Réparation des worktrees : {erreur}")
    casses = [c for c in worktrees(racine)[1:] if not git(c, "rev-parse", "--git-dir")[0]] if ok else []
    for chemin in casses:
        bilan.probleme(f"Worktree introuvable : {chemin} (à retirer avec « git worktree prune » s'il n'existe plus)")
    if ok and not casses:
        bilan.ok("Worktrees : " + (sortie or erreur or "rien à réparer"))


def placer_copie(racine, secret, original, bilan):
    copie = secret["copie"]
    cible = Path(copie).expanduser() if copie.startswith("~/") else racine / copie
    if not copie.startswith("~/"):
        if not cible.resolve().is_relative_to(racine.resolve()):
            bilan.probleme(f"{secret['nom']} : emplacement de copie hors du projet refusé ({copie}).")
            return
        if not git(racine, "check-ignore", "-q", copie)[0]:
            bilan.probleme(f"{secret['nom']} : {copie} n'est pas ignoré par Git, copie non placée.")
            return
    contenu = original.read_bytes()
    if cible.exists() and cible.read_bytes() == contenu:
        bilan.ok(f"{secret['nom']} : copie déjà en place ({copie})")
    elif cible.exists() and not confirmer(f"{copie} existe avec un contenu différent. Le remplacer par Secrets/{secret['fichier']} ?"):
        bilan.probleme(f"{secret['nom']} : copie existante conservée, différente de l'original ({copie}).")
    else:
        with open(original, "rb") as source:
            ecrire(cible, source)
        bilan.ok(f"{secret['nom']} : copie placée ({copie})")


def verifier_secrets(racine, bilan):
    if not (racine / "Secrets" / "README.md").is_file():
        bilan.probleme("Secrets/README.md est absent : inventaire non vérifié.")
        return
    secrets = inventaire(racine)
    presents = {f.relative_to(racine / "Secrets").as_posix() for f in (racine / "Secrets").rglob("*") if f.is_file()}
    for secret in secrets:
        if secret["fichier"] not in presents and secret["automatique"]:
            bilan.ok(f"Secret absent, recréé au premier besoin : {secret['nom']}")
            continue
        if secret["fichier"] not in presents:
            bilan.probleme(f"Secret manquant : {secret['nom']} (Secrets/{secret['fichier']}), voir Secrets/README.md.")
            continue
        bilan.ok(f"Secret présent : {secret['nom']}")
        if secret["copie"]:
            placer_copie(racine, secret, racine / "Secrets" / secret["fichier"], bilan)
    for fichier in sorted(presents - {s["fichier"] for s in secrets} - {"README.md", ".env.example"}):
        bilan.probleme(f"Secrets/{fichier} n'est pas dans l'inventaire : compléter Secrets/README.md.")
    if not secrets:
        bilan.ok("Inventaire des secrets vide")


def main():
    preparer_sorties()
    options = argparse.ArgumentParser(description="Remet le projet en état sur ce poste.")
    options.add_argument("--archive", type=Path, help="archive créée par scripts/exporter.py")
    options.add_argument("--mot-de-passe-stdin", action="store_true", help="lire le mot de passe sur l'entrée standard")
    options.add_argument("--sans-github", action="store_true", help="ne pas configurer les remotes ni la connexion")
    choix = options.parse_args()

    bilan = Bilan()
    verifier_prerequis(bilan)
    racine = worktrees(Path(__file__).resolve().parent)[0]
    print(f"Dossier principal : {racine}")
    verifier_identite(racine, bilan)
    retablir_hooks(racine, bilan)
    if not choix.sans_github:
        configurer_github(racine, bilan)
    if choix.archive:
        if not choix.archive.is_file():
            raise Erreur(f"Archive introuvable : {choix.archive}")
        restaurer(racine, choix.archive.resolve(), lire_mot_de_passe(choix.mot_de_passe_stdin, confirmer=False), bilan)
    verifier_internes(racine, bilan)
    reparer_worktrees(racine, bilan)
    verifier_secrets(racine, bilan)

    if bilan.problemes:
        print(f"\nInstallation incomplète : {len(bilan.problemes)} point(s) à traiter ci-dessus, puis relancer.")
        sys.exit(1)
    print("\nInstallation terminée.")


if __name__ == "__main__":
    try:
        main()
    except (Erreur, OSError, subprocess.SubprocessError) as erreur:
        sys.exit(f"ERREUR : {erreur}")
