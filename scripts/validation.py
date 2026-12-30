"""Verrou de validation : rapports liés à un commit, scellés, et règles qui les déclarent valides.

Utilisé par scripts/valider.py (écriture), par le hook pre-push et par le hook PreToolUse (lecture).
"""
import hashlib
import hmac
import json
import os
import re
import secrets
import subprocess
from pathlib import Path

FORK = "mxtght/eden-emulator"
URL_FORK = f"https://github.com/{FORK}.git"
URL_EDEN = "https://github.com/eden-emulator/mirror.git"
# Copie exacte d'Eden, version fiable, puis intégration et version candidate, qui partent de la version fiable.
COPIE_EDEN, MAIN, DEV, TEST = "eden-main", "main", "cloud-sync-dev", "cloud-sync-test"
# Cible d'une PR : branche dont elle doit provenir.
PROVENANCE = {TEST: DEV, MAIN: TEST}
REFERENCE = "Documentation/reference/tests.json"
CLE = "Secrets/validation.key"
ESSAIS_MAIN = ("perte_donnees", "restauration")

DOCUMENTATION = re.compile(r"^Documentation/")
A_NOUS = re.compile(
    r"^(?:Documentation/|Secrets/|Artefact/|scripts/|tests/|\.githooks/"
    r"|\.gitignore$|\.gitattributes$|\.worktreeinclude$)"
)


class Refus(Exception):
    """Le contrôle est négatif ou impossible."""


def git(dossier, *args, ok=True):
    r = subprocess.run(
        ["git", "-c", "core.quotePath=false", *args], cwd=dossier, stdin=subprocess.DEVNULL, capture_output=True,
        text=True, encoding="utf-8", errors="replace",
    )
    if ok and r.returncode:
        raise Refus(f"git {args[0]} a échoué : {r.stderr.strip()[:300]}")
    return r.stdout.strip() if r.returncode == 0 else None


def dossier_principal(dossier):
    return Path(git(dossier, "worktree", "list", "--porcelain").splitlines()[0][len("worktree "):])


def est_ancetre(dossier, ancien, recent):
    return git(dossier, "merge-base", "--is-ancestor", ancien, recent, ok=False) is not None


def sha_complet(dossier, revision):
    return git(dossier, "rev-parse", "--verify", f"{revision}^{{commit}}")


# --- Rapports -----------------------------------------------------------------------------------------------------

def cle(principal, creer=False):
    chemin = principal / CLE
    if not chemin.exists():
        if not creer:
            raise Refus("clé des rapports absente (Secrets/validation.key) : relancer la validation.")
        chemin.parent.mkdir(parents=True, exist_ok=True)
        with open(os.open(chemin, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w", encoding="ascii") as f:
            f.write(secrets.token_hex(32))
    return chemin.read_text(encoding="ascii").strip().encode("ascii")


def sceau(principal, rapport, creer=False):
    contenu = {c: v for c, v in rapport.items() if c != "sceau"}
    texte = json.dumps(contenu, sort_keys=True, ensure_ascii=False).encode("utf-8")
    return hmac.new(cle(principal, creer), texte, hashlib.sha256).hexdigest()


def chemin_rapport(principal, sha, cible):
    return principal / "Artefact" / "validations" / f"{sha}_{cible}.json"


def ecrire_rapport(principal, rapport):
    chemin = chemin_rapport(principal, rapport["sha"], rapport["cible"])
    chemin.parent.mkdir(parents=True, exist_ok=True)
    rapport["sceau"] = sceau(principal, rapport, creer=True)
    provisoire = chemin.with_suffix(".provisoire")
    provisoire.write_text(json.dumps(rapport, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    os.replace(provisoire, chemin)
    return chemin


def lire_rapport(principal, sha, cible):
    chemin = chemin_rapport(principal, sha, cible)
    if not chemin.is_file():
        raise Refus(f"aucun rapport de validation pour {sha[:12]} vers {cible}.")
    try:
        rapport = json.loads(chemin.read_text(encoding="utf-8"))
        sceau_lu = rapport["sceau"]
    except (ValueError, KeyError, TypeError):
        raise Refus(f"rapport illisible pour {sha[:12]} vers {cible}.") from None
    if not hmac.compare_digest(str(sceau_lu), sceau(principal, rapport)):
        raise Refus(f"rapport modifié à la main pour {sha[:12]} vers {cible} : relancer la validation.")
    if rapport.get("sha") != sha or rapport.get("cible") != cible:
        raise Refus("le rapport concerne un autre commit ou une autre branche.")
    return rapport


# --- Règles -------------------------------------------------------------------------------------------------------

def empreinte_controles(principal):
    """Contrôles de session du dossier principal, absents de Git : une modification se voit d'un rapport à l'autre."""
    somme = hashlib.sha256()
    for fichier in sorted([principal / ".claude" / "settings.json", *(principal / ".claude" / "hooks").glob("*.py")]):
        if fichier.is_file():
            contenu = fichier.read_bytes().replace(b"\r\n", b"\n")
            somme.update(f"{fichier.name} {len(contenu)}\n".encode() + contenu)
    return somme.hexdigest()[:16]


def problemes_tests(rapport):
    """Compilation et tests. Les écarts justifiés doivent l'être par le relecteur."""
    problemes = []
    if rapport.get("compilation") != "réussie":
        problemes.append("compilation absente ou en échec")
    tests = rapport.get("tests")
    if not tests or not tests.get("reussis"):
        return problemes + ["aucun test réussi enregistré"]
    if tests["echecs"]:
        problemes.append(f"{tests['echecs']} test(s) en échec : {', '.join(tests['liste_echecs'][:5])}")
    if tests["code"]:
        problemes.append("une suite de tests s'est terminée en erreur")
    return problemes


def problemes_ecarts(rapport):
    relecture = rapport.get("relecture") or {}
    problemes = []
    tests = rapport.get("tests") or {}
    if tests.get("ignores") and not relecture.get("ignores_justifies"):
        problemes.append(f"{tests['ignores']} test(s) ignoré(s) sans justification du relecteur")
    if rapport.get("baisse") and not relecture.get("baisse_justifiee"):
        problemes.append(f"le nombre de tests baisse ({rapport['baisse']}) sans justification du relecteur")
    return problemes


def problemes_dev(rapport):
    return problemes_tests(rapport)


def problemes_pr(rapport):
    problemes = problemes_tests(rapport) + problemes_ecarts(rapport)
    for nom, libelle in (("relecture", "relecture"), ("securite", "revue de sécurité")):
        avis = rapport.get(nom)
        if not avis:
            problemes.append(f"{libelle} absente")
        elif avis.get("verdict") != "positif":
            problemes.append(f"{libelle} négative")
        elif not avis.get("agent"):
            problemes.append(f"{libelle} sans identité du relecteur")
    if (rapport.get("relecture") or {}).get("documentation") != "à jour":
        problemes.append("documentation non confirmée à jour par le relecteur")
    if rapport.get("cible") == MAIN:
        for essai in ESSAIS_MAIN:
            resultat = (rapport.get("essais") or {}).get(essai) or {}
            if not resultat.get("reussis") or resultat.get("echecs") or resultat.get("ignores") or resultat.get("code"):
                problemes.append(f"essai obligatoire non réussi : {essai}")
    return problemes


def verifier_pr(principal, sha, cible):
    problemes = problemes_pr(lire_rapport(principal, sha, cible))
    if problemes:
        raise Refus(f"rapport négatif pour {sha[:12]} vers {cible} : " + " ; ".join(problemes) + ".")


def fichiers_modifies(dossier, ancien, recent):
    sortie = git(dossier, "diff", "--name-only", "--no-renames", ancien, recent)
    return sortie.splitlines() if sortie else []


def verifier_dev(dossier, sha):
    """cloud-sync-dev : tests au vert pour ce contenu, ou seule la documentation a changé depuis."""
    principal = dossier_principal(dossier)
    base = git(dossier, "merge-base", sha, "refs/remotes/upstream/master")
    if git(dossier, "cat-file", "-e", f"{sha}:{REFERENCE}", ok=False) is None:
        eden = [f for f in fichiers_modifies(dossier, base, sha) if not A_NOUS.match(f)]
        if not eden:
            return "référence de compilation pas encore établie, aucun fichier d'Eden modifié"
        raise Refus(f"fichiers d'Eden modifiés avant la compilation de référence : {', '.join(eden[:5])}")
    raisons = []
    for fichier in sorted((principal / "Artefact" / "validations").glob("*.json")):
        valide, _, cible = fichier.stem.partition("_")
        if cible not in (DEV, TEST, MAIN) or git(dossier, "cat-file", "-e", f"{valide}^{{commit}}", ok=False) is None:
            continue
        # Un commit de merge peut avoir le même contenu que la branche testée : on compare les fichiers.
        if [f for f in fichiers_modifies(dossier, valide, sha) if not DOCUMENTATION.match(f)]:
            continue
        try:
            problemes = problemes_dev(lire_rapport(principal, valide, cible))
        except Refus as refus:
            problemes = [str(refus)]
        if not problemes:
            return f"contenu validé par {valide[:12]}"
        raisons += problemes
    raise Refus(
        "aucune validation au vert pour ce contenu" + (f" ({' ; '.join(raisons[:3])})" if raisons else "")
        + f". Lancer : python scripts/valider.py tests --cible {DEV}"
    )
