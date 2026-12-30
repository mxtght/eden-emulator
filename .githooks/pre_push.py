"""Hook pre-push : seul le fork, seules les quatre branches, et les nôtres seulement si validées."""
import re
import subprocess
import sys
from pathlib import Path

# En dernier : scripts/ contient aussi un module « commun ».
sys.path.append(str(Path(__file__).resolve().parents[1] / "scripts"))

from commun import git, git_souple, preparer_sorties  # noqa: E402
from commit_msg import mention  # noqa: E402
from personnel import NOREPLY, ListeAbsente, contenu_personnel, donnee_personnelle, noms_du_poste  # noqa: E402
from pre_commit import FICHIERS_SECRETS, INTERNES, type_de_secret  # noqa: E402
from validation import COPIE_EDEN, DEV, FORK, MAIN, TEST, URL_EDEN, Refus, est_ancetre, verifier_dev  # noqa: E402

URLS = {f"https://github.com/{FORK}{fin}" for fin in ("", ".git")} | {f"git@github.com:{FORK}.git"}
ZERO = re.compile(r"^0+$")


def master_eden():
    """Dernier commit réel d'Eden, demandé au dépôt d'origine et non à une référence locale."""
    r = subprocess.run(["git", "fetch", "-q", "--no-tags", URL_EDEN, "refs/heads/master"], capture_output=True)
    if r.returncode:
        raise Refus("Eden est injoignable : impossible de vérifier l'origine du commit.")
    return git("rev-parse", "FETCH_HEAD").decode().strip()


def controler_commits(sha):
    """Rattrape ce que cherry-pick, rebase ou une branche sans hooks ont laissé passer."""
    noms = noms_du_poste()
    liste = git("rev-list", sha, "--not", "refs/remotes/upstream/master", "--remotes=origin")
    for commit in liste.decode().split():
        court = commit[:10]
        auteur, committer, message = git("show", "-s", "--format=%ae%x00%ce%x00%an %cn%n%B", commit).decode(
            "utf-8", "replace").split("\0")
        for adresse in (auteur, committer):
            if not NOREPLY.match(adresse):
                raise Refus(f"commit {court} : auteur ou committer sans adresse noreply.")
        if mention(message):
            raise Refus(f"commit {court} : mention interdite dans le message ou l'auteur.")
        for ligne in message.splitlines():
            nature = donnee_personnelle(ligne, noms)
            if nature:
                raise Refus(f"commit {court} : {nature} dans le message.")
        lister = ("diff-tree", "-r", "--root", "--cc", "--no-commit-id", "--name-only", "-z")
        # Retirer un fichier interdit reste permis. Un sous-dépôt ou un nom illisible compte aussi.
        for fichier in filter(None, git(*lister, "--diff-filter=d", commit).decode("utf-8", "replace").split("\0")):
            if "\ufffd" in fichier:
                raise Refus(f"commit {court} : nom de fichier illisible, contenu impossible à contrôler.")
            interdit = fichier.lower().startswith(("secrets/", "artefact/")) and fichier not in (
                "Secrets/README.md", "Secrets/.env.example", "Artefact/README.md")
            interdit = interdit or INTERNES.search(fichier)
            if interdit or FICHIERS_SECRETS.search(fichier):
                raise Refus(f"commit {court} : fichier interdit {fichier}.")
        for fichier in filter(None, git(*lister, commit).decode("utf-8", "replace").split("\0")):
            nature = donnee_personnelle(fichier, noms)
            if git_souple("cat-file", "-t", f"{commit}:{fichier}") == "blob":
                contenu = git("cat-file", "blob", f"{commit}:{fichier}")
                nature = nature or contenu_personnel(contenu, noms)
            if nature:
                raise Refus(f"commit {court}, {fichier} : {nature}.")
        fichier, entete = "?", True
        for ligne in git("show", "--cc", "--format=", "--no-color", "--no-ext-diff", "--no-renames", "--unified=0", commit).decode(
                "utf-8", "replace").split("\n"):
            # Dans un bloc, « +++ » est une ligne ajoutée qui commence par « ++ ».
            if ligne.startswith("diff --"):
                entete = True
            elif ligne.startswith("@@"):
                entete = False
            elif entete:
                if ligne.startswith("+++ "):
                    fichier = ligne[6:].strip().strip('"')
            elif re.match(r" ?\+", ligne):
                # Une fusion est affichée avec deux colonnes : seules ses lignes propres apparaissent.
                texte = ligne.lstrip(" +")
                nature = type_de_secret(texte) or donnee_personnelle(texte, noms)
                if nature:
                    raise Refus(f"commit {court}, {fichier} : {nature}.")


def controler(ref_locale, sha, ref_distante, sha_distant):
    branche = ref_distante[len("refs/heads/"):] if ref_distante.startswith("refs/heads/") else None
    if branche not in (COPIE_EDEN, MAIN, DEV, TEST):
        raise Refus(f"{ref_distante} n'est pas publiable. Seules {COPIE_EDEN}, {MAIN}, {DEV} et {TEST} le sont.")
    if ZERO.match(sha):
        raise Refus(f"suppression de {branche} interdite.")
    creation = bool(ZERO.match(sha_distant))
    if not creation:
        if git_souple("cat-file", "-t", sha_distant) != "commit":
            raise Refus(f"{branche} a avancé sur le fork : lancer git fetch origin, puis fusionner.")
        if not est_ancetre(".", sha_distant, sha):
            raise Refus(f"push forcé interdit sur {branche} : il effacerait des commits publiés.")
    if branche == COPIE_EDEN:
        if not est_ancetre(".", sha, master_eden()):
            raise Refus(f"{COPIE_EDEN} doit rester une copie exacte d'Eden : ce commit n'en vient pas.")
        return "commit d'Eden"
    if branche in (TEST, MAIN):
        if not creation:
            raise Refus(f"{branche} n'avance que par une PR validée, jamais par un push direct.")
        if sha != git_souple("rev-parse", "--verify", f"refs/heads/{DEV}"):
            raise Refus(f"création de {branche} : elle doit partir du même point que {DEV}.")
    controler_commits(sha)
    return verifier_dev(".", sha)


def main():
    preparer_sorties()
    nom, url = sys.argv[1], sys.argv[2]
    try:
        if nom != "origin" or url not in URLS:
            raise Refus(f"destination interdite. Seul origin ({FORK}) est autorisé.")
        for ligne in sys.stdin.read().splitlines():
            print(f"pre-push : {ligne.split()[2]} accepté ({controler(*ligne.split())})", file=sys.stderr)
    except Exception as erreur:
        detail = str(erreur) if isinstance(erreur, (Refus, ListeAbsente)) else f"contrôle impossible ({type(erreur).__name__}: {erreur})"
        print(f"\nPUSH REFUSÉ : {detail}\nCorriger la cause. Ne pas contourner le hook.\n", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
