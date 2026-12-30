"""Données personnelles et identité : le fork est public et une publication est définitive."""
import getpass
import os
import re

from commun import git_souple

NOREPLY = re.compile(r"^(?:\d+\+)?[A-Za-z0-9-]+@users\.noreply\.github\.com$")
CHEMIN = re.compile(
    r"(?:[A-Za-z]:[\\/]{1,2}|/(?:[a-z]/)?)(?:Users|home)[\\/]{1,2}(?P<nom>[A-Za-z0-9][\w.-]*)"
)
NOMS_GENERIQUES = {"public", "default", "runner", "user", "utilisateur", "username", "nom", "name", "you", "me"}
EMAIL = re.compile(r"(?<![\w.+-])[A-Za-z0-9][\w.+-]*@(?P<domaine>[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,})(?![\w-])")
DOMAINES_PERMIS = re.compile(r"(?:^|\.)(?:noreply\.github\.com|invalid|example\.(?:com|org|net)|test)$", re.I)
UTILISATEURS_SSH = {"git@github.com"}


def noms_du_poste():
    """Noms propres à ce poste, lus à l'exécution pour ne jamais être écrits dans le dépôt."""
    candidats = {os.environ.get("COMPUTERNAME", ""), os.environ.get("HOSTNAME", "")}
    try:
        candidats.add(getpass.getuser())
    except (OSError, KeyError, ImportError):
        pass
    candidats.add(git_souple("config", "--global", "--get", "user.email").partition("@")[0])
    return {c.lower() for c in candidats if len(c) >= 5 and c.lower() not in NOMS_GENERIQUES}


def donnee_personnelle(ligne, noms):
    for trouve in CHEMIN.finditer(ligne):
        if trouve.group("nom").lower() not in NOMS_GENERIQUES:
            return "chemin personnel"
    for trouve in EMAIL.finditer(ligne):
        if trouve.group(0) not in UTILISATEURS_SSH and not DOMAINES_PERMIS.search(trouve.group("domaine")):
            return "adresse e-mail"
    minuscule = ligne.lower()
    if any(re.search(rf"(?<![a-z0-9]){re.escape(nom)}(?![a-z0-9])", minuscule) for nom in noms):
        return "nom de session, de poste ou d'e-mail"
    return None
