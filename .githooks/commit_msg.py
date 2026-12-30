"""Hook commit-msg : format Conventional Commits, corps obligatoire, aucune mention d'IA."""
import os
import re
import sys

from commun import commit_eden, fusion_en_cours, git, preparer_sorties, refuser
from personnel import NOREPLY, ListeAbsente, donnee_personnelle, noms_du_poste

TYPES = "feat|fix|docs|refactor|test|chore|perf|build|ci|style|revert"
SUJET = re.compile(rf"^(?:{TYPES})(?:\([^()\s][^()]*\))?!?: \S.*$")
PIED = re.compile(r"^(?:[A-Za-z][A-Za-z-]*-[Bb]y|[A-Z][A-Za-z]*(?:-[A-Za-z]+)+): \S")
CISEAUX = re.compile(r"^. -+ >8 -+$")

# Références techniques permises, retirées avant la recherche de mentions.
TECHNIQUE = re.compile(r"\bCLAUDE(?:\.local)?\.md\b|(?<![\w@.])\.claude(?:/[\w./*-]*)?(?!\w)|\bCLAUDE_[A-Z_]+\b")
MENTIONS = (
    re.compile(r"claude|anthropic|chatgpt|openai|copilot|\bgpt-?\d|\bgemini\b|\bllm\b|🤖", re.I),
    re.compile(r"intelligence artificielle|artificial intelligence|\b(?:generated|written) (?:with|by) ai\b", re.I),
    # Sigles en majuscules seulement : « j'ai » n'est pas une mention.
    re.compile(r"(?<![\w'’])(?:IA|AI|I\.A\.|A\.I\.)(?!\w)|(?<=[dl]['’])IA\b"),
)


def mention(texte):
    texte = TECHNIQUE.sub("", texte)
    for motif in MENTIONS:
        trouve = motif.search(texte)
        if trouve:
            return trouve.group(0)
    return None


def controler(message, fusion=False, editeur=True):
    lignes = []
    for ligne in message.splitlines():
        if CISEAUX.match(ligne):
            break
        # Sans éditeur, Git conserve les lignes « # » : elles sont donc contrôlées aussi.
        if editeur and ligne.startswith("#"):
            continue
        lignes.append(ligne.rstrip())
    while lignes and not lignes[0]:
        lignes.pop(0)

    problemes = []
    sujet = lignes[0] if lignes else ""
    fusion_standard = fusion and sujet.startswith("Merge ")
    if not fusion_standard:
        if not SUJET.match(sujet):
            problemes.append(
                "Format invalide. Attendu : « type(portée): description en français », "
                f"avec un type parmi {TYPES.replace('|', ', ')}."
            )
        if len(lignes) > 1 and lignes[1]:
            problemes.append("Laisser une ligne vide entre le sujet et le corps.")
        corps = [l for l in lignes[1:] if l and not l.startswith("#") and not PIED.match(l)]
        if not corps:
            problemes.append("Corps absent. Décrire en détail : quoi, pourquoi, impact.")
    trouve = mention("\n".join(lignes))
    if trouve:
        problemes.append(
            f"Mention interdite : « {trouve} ». Retirer toute mention d'une IA, y compris Co-Authored-By et "
            "les liens de session. Seules les références comme CLAUDE.md ou .claude/ sont permises. "
            "Pour une fusion, choisir un autre message avec « git commit -m »."
        )
    return problemes


def main():
    preparer_sorties()
    if commit_eden():
        return
    with open(sys.argv[1], encoding="utf-8", errors="replace") as fichier:
        message = fichier.read()
    # Git définit GIT_EDITOR=":" pour les hooks quand aucun éditeur n'est ouvert.
    problemes = controler(message, fusion_en_cours(), os.environ.get("GIT_EDITOR") != ":")
    for role in ("GIT_AUTHOR_IDENT", "GIT_COMMITTER_IDENT"):
        identite = git("var", role).decode("utf-8", "replace")
        if mention(identite):
            problemes.append(f"{role} désigne une IA. L'auteur doit être l'identité Git du propriétaire du projet.")
        if not NOREPLY.match(identite.partition("<")[2].partition(">")[0]):
            problemes.append(f"{role} : utiliser l'adresse noreply GitHub (git config user.email), le fork est public.")
    try:
        noms = noms_du_poste()
    except ListeAbsente as erreur:
        refuser("commit-msg", [str(erreur)])
    for numero, ligne in enumerate(message.splitlines(), 1):
        nature = donnee_personnelle(ligne, noms)
        if nature:
            problemes.append(f"Message, ligne {numero} : {nature}. Le fork est public.")
    if problemes:
        refuser("commit-msg", problemes)


if __name__ == "__main__":
    main()
