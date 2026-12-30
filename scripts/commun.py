"""Fonctions partagées par les scripts d'export et d'installation."""
import contextlib
import getpass
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import warnings
from pathlib import Path

DOSSIERS = ("Secrets", "Artefact")
# Réglages et règles des sessions de travail, ignorés par Git : transportés eux aussi par l'archive.
INTERNES = (".claude/settings.json", ".claude/hooks", ".claude/skills", "CLAUDE.md")
# Fournis par git clone : jamais restaurés depuis l'archive.
VERSIONNES = {"Secrets/README.md", "Secrets/.env.example", "Artefact/README.md"}
LONGUEUR_MINIMALE = 12


class Erreur(Exception):
    """Erreur attendue, affichée sans trace technique."""


def preparer_sorties():
    for flux in (sys.stdout, sys.stderr):
        flux.reconfigure(encoding="utf-8", errors="replace")


def git(dossier, *args):
    """(succès, sortie, erreur) d'une commande git."""
    r = subprocess.run(
        ["git", "-c", "core.quotePath=false", *args], cwd=dossier, stdin=subprocess.DEVNULL,
        capture_output=True, text=True, encoding="utf-8", errors="replace",
    )
    return r.returncode == 0, r.stdout.strip(), r.stderr.strip()


def worktrees(dossier):
    """Chemins des worktrees ; le premier est toujours le dossier principal."""
    ok, sortie, erreur = git(dossier, "worktree", "list", "--porcelain")
    if not ok:
        raise Erreur(
            f"Git ne reconnaît pas ce dossier : {erreur}\n"
            "Si le projet a été déplacé ou copié, lancer ce script depuis le dossier principal, pas depuis un worktree."
        )
    return [Path(l[len("worktree "):]) for l in sortie.splitlines() if l.startswith("worktree ")]


def trouver_gpg():
    """gpg du PATH, sinon celui fourni avec Git pour Windows."""
    trouve = shutil.which("gpg")
    if trouve:
        return trouve
    ok, prefixe, _ = git(None, "--exec-path")
    if ok and os.name == "nt":
        for parent in Path(prefixe).parents:
            candidat = parent / "usr" / "bin" / "gpg.exe"
            if candidat.is_file():
                return str(candidat)
    return None


def exiger_gpg():
    gpg = trouver_gpg()
    if not gpg:
        raise Erreur(
            "GnuPG est introuvable. Windows : fourni avec Git pour Windows. macOS : brew install gnupg. "
            "Linux : paquet gnupg."
        )
    return gpg


def lire_mot_de_passe(depuis_stdin, confirmer):
    """Saisie masquée, ou première ligne de stdin. Jamais en argument, ni affiché, ni enregistré."""
    if depuis_stdin:
        mot = sys.stdin.buffer.readline().decode("utf-8").rstrip("\r\n")
    elif not sys.stdin.isatty():
        raise Erreur("Aucun terminal pour saisir le mot de passe : lancer ce script dans un terminal.")
    else:
        # Si l'écho ne peut pas être coupé, mieux vaut échouer qu'afficher le mot de passe.
        warnings.simplefilter("error", getpass.GetPassWarning)
        try:
            mot = getpass.getpass("Mot de passe de l'archive : ")
            if confirmer and mot != getpass.getpass("Confirmer le mot de passe : "):
                raise Erreur("Les deux saisies diffèrent.")
        except getpass.GetPassWarning:
            raise Erreur("Ce terminal ne permet pas une saisie masquée : en utiliser un autre.") from None
    if confirmer and len(mot) < LONGUEUR_MINIMALE:
        raise Erreur(f"Mot de passe trop court : {LONGUEUR_MINIMALE} caractères au minimum.")
    if not mot:
        raise Erreur("Mot de passe vide.")
    return mot


@contextlib.contextmanager
def dossier_ephemere(prefixe):
    """Comme TemporaryDirectory, mais son nettoyage ne remplace jamais une erreur et n'annule jamais un succès.

    Windows retient parfois un fichier un court instant après la fin du programme qui l'écrivait.
    """
    dossier = tempfile.mkdtemp(prefix=prefixe)
    try:
        yield dossier
    finally:
        for essai in range(20):
            shutil.rmtree(dossier, ignore_errors=True)
            if not os.path.exists(dossier):
                break
            time.sleep(0.1)


@contextlib.contextmanager
def processus_gpg(options, sortie):
    """gpg isolé du trousseau du poste. Le mot de passe est la première ligne de son entrée standard."""
    gpg = exiger_gpg()
    # Le dossier de travail sert de trousseau vide : un chemin relatif évite les conversions de Git Bash.
    with dossier_ephemere("gpg-") as trousseau:
        os.chmod(trousseau, 0o700)
        # Messages dans un fichier : un tube plein, faute de lecteur, figerait gpg et le script.
        messages = Path(trousseau) / "messages"
        with open(messages, "wb") as erreurs:
            processus = subprocess.Popen(
                [gpg, "--homedir", ".", "--no-options", "--batch", "--quiet", "--no-symkey-cache",
                 "--pinentry-mode", "loopback", "--passphrase-fd", "0", *options],
                cwd=trousseau, stdin=subprocess.PIPE, stdout=sortie, stderr=erreurs,
            )
        processus.messages, processus.etats = messages, Path(trousseau) / ETATS_GPG
        try:
            yield processus
        finally:
            if processus.poll() is None:
                processus.kill()
            processus.wait()
            for flux in (processus.stdin, processus.stdout):
                if flux:
                    with contextlib.suppress(OSError):
                        flux.close()


def message_gpg(processus):
    """Attend la fin de gpg : sa sortie doit être lue ou fermée avant."""
    processus.wait()
    with open(processus.messages, "rb") as messages:
        return messages.read(4000).decode("utf-8", "replace").strip()


# « gpg --decrypt » réussit aussi sur un fichier jamais chiffré, quel que soit le mot de passe. Deux contrôles :
# le fichier commence par une clé dérivée d'un mot de passe, et gpg atteste le déchiffrement dans un fichier à part.
# Ses messages ordinaires recopient du texte choisi par l'auteur de l'archive : ils ne prouvent rien.
ETATS_GPG = "etats"
CLE_PAR_MOT_DE_PASSE = (0x8C, 0x8D, 0x8E, 0x8F, 0xC3)
NON_CHIFFREE = ("Archive refusée : elle n'est pas chiffrée par mot de passe. Ne pas l'utiliser, "
                "elle a pu être remplacée.")


def verifier_dechiffrement(processus):
    lignes = processus.etats.read_bytes().split(b"\n") if processus.etats.exists() else []
    etats = [l.split()[1] for l in lignes if l.startswith(b"[GNUPG:] ") and len(l.split()) > 1]
    if etats.count(b"BEGIN_DECRYPTION") != 1 or etats.count(b"PLAINTEXT") != 1 \
            or etats.index(b"BEGIN_DECRYPTION") > etats.index(b"PLAINTEXT") \
            or not {b"DECRYPTION_OKAY", b"GOODMDC"} <= set(etats) or b"DECRYPTION_FAILED" in etats:
        raise Erreur(NON_CHIFFREE)


@contextlib.contextmanager
def archive_dechiffree(chemin, mot):
    """Ouvre l'archive en lecture séquentielle, sans rien écrire en clair sur le disque."""
    with open(chemin, "rb") as source, \
            processus_gpg(["--no-armor", "--status-file", ETATS_GPG, "--decrypt"], subprocess.PIPE) as gpg:
        premier = source.read(1)
        if not premier or premier[0] not in CLE_PAR_MOT_DE_PASSE:
            raise Erreur(NON_CHIFFREE)

        def alimenter():
            with contextlib.suppress(OSError), gpg.stdin:
                gpg.stdin.write(mot.encode("utf-8") + b"\n" + premier)
                shutil.copyfileobj(source, gpg.stdin, 1 << 20)

        fil = threading.Thread(target=alimenter, daemon=True)
        fil.start()
        try:
            with tarfile.open(fileobj=gpg.stdout, mode="r|gz") as archive:
                yield archive
            while gpg.stdout.read(1 << 20):
                pass
        except (tarfile.TarError, EOFError, OSError) as erreur:
            gpg.stdout.close()
            raise Erreur(
                f"Archive illisible : mot de passe incorrect ou fichier abîmé.\n{message_gpg(gpg) or erreur}"
            ) from None
        fil.join()
        details = message_gpg(gpg)
        if gpg.wait() != 0:
            raise Erreur(f"Déchiffrement refusé par gpg (mot de passe ou intégrité) :\n{details}")
        verifier_dechiffrement(gpg)


def empreinte(flux):
    somme = hashlib.sha256()
    for bloc in iter(lambda: flux.read(1 << 20), b""):
        somme.update(bloc)
    return somme.hexdigest()


def verifier_membre(membre):
    """Refuse tout ce qui sortirait de Secrets/, d'Artefact/ et des réglages internes."""
    parties = membre.name.split("/")
    suspect = any(p in ("", ".", "..") or "\\" in p or ":" in p for p in parties)
    prevu = parties[0] in DOSSIERS or any(membre.name == i or membre.name.startswith(i + "/") for i in INTERNES)
    if suspect or not prevu or not (membre.isfile() or membre.isdir()):
        raise Erreur(f"Entrée d'archive refusée : {membre.name!r}")


def lire_archive(chemin, mot):
    """{nom: empreinte} de chaque fichier. Lit tout : gpg ne garantit l'intégrité qu'à la fin."""
    contenu = {}
    with archive_dechiffree(chemin, mot) as archive:
        for membre in archive:
            verifier_membre(membre)
            contenu[membre.name] = empreinte(archive.extractfile(membre)) if membre.isfile() else None
    return contenu


def inventaire(racine):
    """Lignes du tableau de Secrets/README.md : dictionnaires nom, fichier, copie, automatique (recréé sans intervention)."""
    lignes = []
    texte = (racine / "Secrets" / "README.md").read_text(encoding="utf-8")
    dans_tableau = False
    for ligne in texte.splitlines():
        if not ligne.startswith("|"):
            dans_tableau = False
            continue
        cellules = [c.strip().strip("`").strip() for c in ligne.strip().strip("|").split("|")]
        if re.fullmatch(r"[\s|:-]+", ligne):
            dans_tableau = True
        elif dans_tableau:
            if len(cellules) != 6:
                raise Erreur(f"Secrets/README.md : six colonnes attendues dans « {ligne} ».")
            lignes.append({"nom": cellules[0], "fichier": cellules[1], "copie": cellules[5] if cellules[5].strip("-— ") else "",
                           "automatique": cellules[4].startswith("Automatique")})
    return lignes
