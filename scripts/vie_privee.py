"""Données personnelles et identité : le fork est public et une publication est définitive.

Utilisé par les hooks Git (commit, message, push), par le hook des commandes GitHub et par la compilation.
Les termes à protéger viennent du poste et de Secrets/donnees-personnelles.txt : jamais écrits dans le dépôt.
"""
import getpass
import os
import re
import subprocess
import unicodedata
from pathlib import Path

LISTE = "Secrets/donnees-personnelles.txt"
NOREPLY = re.compile(r"^(?:\d+\+)?[A-Za-z0-9-]+@users\.noreply\.github\.com$")
CHEMIN = re.compile(
    r"(?:[A-Za-z]:[\\/]{1,2}|/(?:[a-z]/)?)(?:Users|home)[\\/]{1,2}(?P<nom>[A-Za-z0-9][\w.-]*)"
)
NOMS_GENERIQUES = {"public", "default", "runner", "user", "utilisateur", "username", "nom", "name", "you", "me"}
EMAIL = re.compile(r"(?<![\w.+-])[A-Za-z0-9][\w.+-]*@(?P<domaine>[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,})(?![\w-])")
DOMAINES_PERMIS = re.compile(r"(?:^|\.)(?:noreply\.github\.com|invalid|example\.(?:com|org|net)|test)$", re.I)
# Tout sauf l'ASCII, les lettres latines accentuées et les accents séparés.
AUTRES = re.compile(r"[^\x00-\x7f\u00c0-\u024f\u0300-\u036f]+")
# Accents séparés : les seuls que donnent les lettres gardées par AUTRES.
ACCENTS = re.compile(r"[\u0300-\u034e\u0350-\u036f]+")
UTILISATEURS_SSH = {"git@github.com"}


class ListeAbsente(Exception):
    pass


def sortie_git(*args, dossier=None):
    r = subprocess.run(["git", *args], cwd=dossier, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    return r.stdout.decode("utf-8", "replace").strip() if r.returncode == 0 else ""


def simplifier(texte):
    """Minuscules sans accents."""
    return "".join(c for c in unicodedata.normalize("NFKD", texte.lower()) if not unicodedata.combining(c))


def noms_du_poste(dossier=None):
    """Termes personnels du poste et du propriétaire. Sans la liste, le contrôle est impossible : tout est bloqué."""
    candidats = {os.environ.get("COMPUTERNAME", ""), os.environ.get("HOSTNAME", ""), Path.home().name}
    try:
        candidats.add(getpass.getuser())
    except (OSError, KeyError, ImportError):
        pass
    candidats.add(sortie_git("config", "--global", "--get", "user.email", dossier=dossier).partition("@")[0])
    noms = {simplifier(c) for c in candidats if len(c) >= 5 and c.lower() not in NOMS_GENERIQUES}
    arbres = sortie_git("worktree", "list", "--porcelain", dossier=dossier)
    principal = Path(arbres.splitlines()[0][len("worktree "):]) if arbres else Path(dossier or ".")
    try:
        lignes = (principal / LISTE).read_text(encoding="utf-8-sig").splitlines()
    except OSError:
        lignes = []
    termes = {simplifier(l.strip()) for l in lignes if l.strip() and not l.startswith("#")}
    if not termes:
        raise ListeAbsente(f"{LISTE} est absent ou vide : contrôle des données personnelles impossible. "
                           "Restaurer l'archive d'export, ou y écrire un terme à protéger par ligne.")
    return noms | termes


def motif(nom, separateur=r"[\W_]+"):
    """Les mots d'un terme peuvent être séparés par un point, un tiret, plusieurs espaces…"""
    return separateur.join(re.escape(mot) for mot in nom.split())


def donnee_personnelle(ligne, noms):
    for trouve in CHEMIN.finditer(ligne):
        if trouve.group("nom").lower() not in NOMS_GENERIQUES:
            return "chemin personnel"
    for trouve in EMAIL.finditer(ligne):
        if trouve.group(0) not in UTILISATEURS_SSH and not DOMAINES_PERMIS.search(trouve.group("domaine")):
            return "adresse e-mail"
    simple = simplifier(ligne)
    if any(re.search(rf"(?<![a-z0-9]){motif(nom)}(?![a-z0-9])", simple) for nom in noms):
        return "nom ou terme personnel"
    return None


def binaire(contenu):
    return b"\0" in contenu[:8000]


def table_simple(codage):
    """Octet → lettre minuscule sans accent, pour les anciens codages de Windows."""
    return bytes(ord(c) if len(c) == 1 and c.isascii() else 0
                 for c in (simplifier(bytes([o]).decode(codage, "replace")) for o in range(256)))


ANCIENS_CODAGES = [table_simple(codage) for codage in ("cp1252", "cp850")]


def contenu_personnel(contenu, noms):
    """Tout ce que la lecture ligne par ligne en UTF-8 ne voit pas : binaires, et textes d'anciens outils Windows."""
    if not binaire(contenu):
        try:
            contenu.decode("utf-8")
            return None
        except UnicodeDecodeError:
            pass
    return binaire_personnel(contenu, noms)


def binaire_personnel(contenu, noms):
    """Termes personnels dans un fichier binaire (image, programme), quel que soit le codage du texte."""
    if contenu[:2] in (b"\xff\xfe", b"\xfe\xff"):
        for ligne in contenu.decode("utf-16", "replace").splitlines():
            if trouve := donnee_personnelle(ligne, noms):
                return trouve
    contenu = contenu.lower()
    # Les termes sont sans accents : ceux du fichier sont retirés aussi, dans chaque codage.
    versions = [contenu]
    if not contenu.isascii():
        versions += [contenu.translate(table) for table in ANCIENS_CODAGES]
    for codage in ("utf-8", "utf-16-le"):
        for debut in range(1 if codage == "utf-8" else 2):
            # Seuls les mots latins comptent : le reste devient un séparateur.
            texte = AUTRES.sub("\0", contenu[debut:].decode(codage, "replace"))
            if not texte.isascii():
                # Même résultat que simplifier(), beaucoup plus vite sur un programme entier.
                texte = ACCENTS.sub("", unicodedata.normalize("NFKD", texte.lower()))
                versions.append(texte.encode("utf-8", "replace"))
    contenu = b"\0\0".join(versions)
    for nom in noms:
        for codage, zero in (("utf-8", b""), ("utf-16-le", b"\0")):
            # Le motif commence par ce mot, tel quel : sans lui, inutile de chercher.
            if nom.split()[0].encode(codage) not in contenu:
                continue
            # Pas d'octet nul entre deux mots en UTF-8 : ce serait la fin d'un texte.
            entre = b"[^a-z0-9\\0]{1,4}" if not zero else b"(?:[^a-z0-9]\0){1,4}"
            mot = entre.join(re.escape(m.encode(codage)) for m in nom.split())
            if re.search(b"(?<![a-z0-9]" + zero + b")" + mot + b"(?![a-z0-9]" + zero + b")", contenu):
                return "nom ou terme personnel dans un fichier binaire"
    return None
