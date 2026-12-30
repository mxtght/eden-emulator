"""Hook pre-commit : journal, secrets évidents, données personnelles, Secrets/, Artefact/, puis hook d'Eden."""
import re
import subprocess
import sys

from commun import commit_eden, fusion_en_cours, git, preparer_sorties, refuser
from personnel import ListeAbsente, contenu_personnel, donnee_personnelle, noms_du_poste

# Réglages et règles des sessions de travail : propres au poste, transportés par l'export.
INTERNES = re.compile(r"(?:^|/)(?:\.claude/|CLAUDE(?:\.[^/]*)?\.md[^/]*$)", re.I)
EXCEPTIONS = {"Secrets/README.md", "Secrets/.env.example", "Artefact/README.md"}
DOSSIER_JOURNAL = "Documentation/journal/"
JOURNAL = re.compile(r"^Documentation/journal/\d{4}-\d{2}-\d{2}_\d{4}_[^/\s]+\.md$")

FICHIERS_SECRETS = re.compile(
    r"(?:^|/)(?:\.env(?:\.(?!example$|sample$|template$)[^/]+)?|id_(?:rsa|dsa|ecdsa|ed25519)"
    r"|[^/]+\.(?:pem|key|keys|p12|pfx|jks|keystore|kdbx))$",
    re.I,
)
SECRETS = (
    ("clé privée", re.compile(r"-----BEGIN (?:[A-Z]+ )*PRIVATE KEY(?: BLOCK)?-----")),
    ("clé AWS", re.compile(r"\b(?:AKIA|ASIA)[A-Z0-9]{16}\b")),
    ("jeton GitHub", re.compile(r"\b(?:gh[pousr]_[A-Za-z0-9]{36,}|github_pat_[A-Za-z0-9_]{40,})")),
    ("jeton GitLab", re.compile(r"\bglpat-[A-Za-z0-9_-]{20,}")),
    ("clé d'API « sk- »", re.compile(r"\bsk-[A-Za-z0-9_-]{20,}")),
    ("clé Stripe", re.compile(r"\b[rs]k_live_[A-Za-z0-9]{16,}")),
    ("jeton Slack", re.compile(r"\bxox[abeoprs]-[A-Za-z0-9-]{10,}")),
    ("clé Google", re.compile(r"\bAIza[A-Za-z0-9_-]{35}")),
    ("jeton npm", re.compile(r"\bnpm_[A-Za-z0-9]{36}")),
    ("jeton JWT", re.compile(r"\beyJ[A-Za-z0-9_-]{10,}\.eyJ[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}")),
    ("mot de passe dans une URL", re.compile(r"\b[a-z][a-z0-9+.-]*://[^\s:/@]+:(?![<${%*])[^\s:/@]{6,}@", re.I)),
)
AFFECTATION = re.compile(
    r"(?:password|passwd|passphrase|mot_?de_?passe|secret|token|jeton|api_?key|access_?key|private_?key)"
    r"[\w-]*[\"']?\s*(?:[:=]|:=|=>)\s*([\"'])(?P<valeur>[^\"'\s]{8,})\1",
    re.I,
)
FACTICE = re.compile(r"^[<${%]|x{4,}|\*{3,}|example|exemple|changeme|placeholder|your[_-]|votre[_-]|factice", re.I)


def index_modifie():
    """(statut, chemin) de chaque fichier indexé ; un renommage compte comme suppression + ajout."""
    champs = git("diff", "--cached", "--name-status", "--no-renames", "-z").decode("utf-8", "replace").split("\0")
    return list(zip(champs[0::2], champs[1::2]))


def lignes_ajoutees(chemin):
    diff = git(
        "diff", "--cached", "--no-color", "--no-ext-diff", "--no-textconv", "--no-renames", "--unified=0",
        "--", f":(top,literal){chemin}",
    ).decode("utf-8", "replace")
    numero = 0
    dans_bloc = False
    for ligne in diff.split("\n"):
        entete = re.match(r"^@@ -\S+ \+(\d+)", ligne)
        if entete:
            numero, dans_bloc = int(entete.group(1)), True
        elif dans_bloc and ligne.startswith("+"):
            yield numero, ligne[1:].rstrip("\r")
            numero += 1


def version_eden(chemin):
    """Lignes du fichier dans Eden : elles sont déjà publiques et ne sont pas contrôlées."""
    resultat = subprocess.run(
        ["git", "show", f"refs/remotes/upstream/master:{chemin}"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL
    )
    if resultat.returncode:
        return None
    return {ligne.rstrip("\r") for ligne in resultat.stdout.decode("utf-8", "replace").split("\n")}


def type_de_secret(ligne):
    for nom, motif in SECRETS:
        if motif.search(ligne):
            return nom
    for trouve in AFFECTATION.finditer(ligne):
        if not FACTICE.search(trouve.group("valeur")):
            return "valeur de secret en clair"
    return None


def controler(changements, fusion):
    problemes = []
    presents = [chemin for statut, chemin in changements if statut != "D"]
    noms = noms_du_poste()

    for chemin in presents:
        reserve = chemin.lower().startswith(("secrets/", "artefact/")) and chemin not in EXCEPTIONS
        if reserve or INTERNES.search(chemin):
            problemes.append(f"{chemin} : contenu réservé au poste. Le retirer avec « git rm --cached ».")
            continue
        eden = version_eden(chemin)
        if FICHIERS_SECRETS.search(chemin) and eden is None:
            problemes.append(f"{chemin} : type de fichier secret. Le déplacer dans Secrets/ et compléter l'inventaire.")
            continue
        objet = git("ls-files", "-s", "-z", "--", f":(top,literal){chemin}").decode("utf-8", "replace")
        contenu = b"" if objet.startswith("160000") else git("show", f":{chemin}")
        personnel = (donnee_personnelle(chemin, noms) if eden is None else None) or contenu_personnel(contenu, noms)
        if personnel:
            problemes.append(f"{chemin} (nom du fichier, contenu binaire ou ancien codage) : {personnel}. Le fork est public.")
        for numero, ligne in lignes_ajoutees(chemin):
            if eden and ligne in eden:
                continue
            nom = type_de_secret(ligne)
            personnel = donnee_personnelle(ligne, noms)
            if personnel:
                problemes.append(f"{chemin}:{numero} : {personnel}. Le fork est public : retirer cette donnée.")
            if nom is None and chemin == "Secrets/.env.example" and re.match(r"^\s*[^#\s=][^=]*=\s*\S", ligne):
                nom = "valeur renseignée dans le modèle"
            if nom:
                # La valeur n'est jamais affichée.
                problemes.append(f"{chemin}:{numero} : {nom}. Placer la valeur dans Secrets/ et la retirer d'ici.")

    # Un index identique à HEAD correspond à un --amend du seul message.
    if changements and not fusion and not any(JOURNAL.match(chemin) for chemin in presents):
        problemes.append(
            f"Aucune entrée de journal ajoutée ou modifiée. Créer {DOSSIER_JOURNAL}AAAA-MM-JJ_HHMM_sujet.md "
            "et l'indexer dans ce commit."
        )
    return problemes


def main():
    preparer_sorties()
    if commit_eden():
        return
    fusion = "--fusion" in sys.argv[1:] or fusion_en_cours()
    try:
        problemes = controler(index_modifie(), fusion)
    except ListeAbsente as erreur:
        refuser("pre-commit", [str(erreur)])
    if problemes:
        refuser("pre-commit", problemes)
    # core.hooksPath court-circuite le hook d'Eden : il est appelé ici.
    if not fusion and subprocess.run(["sh", "hooks/pre-commit"]).returncode:
        refuser("hook d'Eden", ["Espaces en fin de ligne ou tabulation dans src/ ou CMakeLists.txt."])


if __name__ == "__main__":
    main()
