"""Validation d'un commit : compile, teste et enregistre le résultat réel dans Artefact/validations/.

  python scripts/valider.py tests --cible cloud-sync-test
  python scripts/valider.py relecture --cible ... --agent ID --verdict positif --documentation a-jour --probleme "..."
  python scripts/valider.py securite  --cible ... --agent ID --verdict positif
  python scripts/valider.py verifier  --cible ...
  python scripts/valider.py resume    --cible ...     (texte à publier dans la PR)
"""
import argparse
import json
import subprocess
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

from validation import (
    DEV, ESSAIS_MAIN, MAIN, REFERENCE, TEST, Refus, dossier_principal, ecrire_rapport, empreinte_controles, git, lire_rapport,
    problemes_dev, problemes_pr,
)

RACINE = Path(__file__).resolve().parents[1]


def commit_propre():
    if git(RACINE, "status", "--porcelain", "--untracked-files=all"):
        raise Refus("modifications non commitées : le rapport doit porter sur un commit exact.")
    return git(RACINE, "rev-parse", "HEAD")


def executer(essai):
    """Lance scripts/compiler.py et lit ses résultats ; les codes de retour font foi."""
    with tempfile.TemporaryDirectory(prefix="validation-") as dossier:
        sortie = Path(dossier) / "resultats.json"
        options = ["--tests", "--resultats", str(sortie)] + (["--essai", essai] if essai else [])
        code = subprocess.run([sys.executable, "-B", str(RACINE / "scripts" / "compiler.py"), *options], cwd=RACINE).returncode
        if not sortie.is_file():
            return {"compilation": "échouée", "code": code or 1, "suites": []}
        resultats = json.loads(sortie.read_text(encoding="utf-8"))
        resultats["code"] = code
        return resultats


def totaux(resultats):
    suites = resultats["suites"]
    return {
        "reussis": sum(s["reussis"] for s in suites),
        "echecs": sum(s["echecs"] for s in suites),
        "ignores": sum(s["ignores"] for s in suites),
        "liste_echecs": [nom for s in suites for nom in s.get("liste_echecs", [])],
        "liste_ignores": [nom for s in suites for nom in s.get("liste_ignores", [])],
        "code": resultats["code"] or next((s["code"] for s in suites if s["code"]), 0),
        "suites": {s["nom"]: s["reussis"] for s in suites},
    }


def baisse(suites):
    """Suites dont le nombre de tests réussis est inférieur à la référence versionnée."""
    fichier = RACINE / REFERENCE
    if not fichier.is_file():
        return ""
    reference = json.loads(fichier.read_text(encoding="utf-8"))["suites"]
    ecarts = [f"{n} : {suites.get(n, 0)} au lieu de {v}" for n, v in reference.items() if suites.get(n, 0) < v]
    return " ; ".join(ecarts)


def tests(cible):
    sha = commit_propre()
    resultats = executer(None)
    rapport = {
        "sha": sha, "cible": cible, "date": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "compilation": resultats["compilation"], "tests": totaux(resultats),
        "controles": empreinte_controles(dossier_principal(RACINE)),
    }
    rapport["baisse"] = baisse(rapport["tests"]["suites"])
    if cible == MAIN:
        rapport["essais"] = {essai: totaux(executer(essai)) for essai in ESSAIS_MAIN}
    if commit_propre() != sha:
        raise Refus("le commit a changé pendant la validation.")
    chemin = ecrire_rapport(dossier_principal(RACINE), rapport)
    print(f"Rapport écrit : {chemin.name}")
    return rapport


def avis(nature, choix):
    sha = commit_propre()
    principal = dossier_principal(RACINE)
    rapport = lire_rapport(principal, sha, choix.cible)
    if choix.verdict == "positif" and choix.probleme:
        raise Refus("un verdict positif ne peut pas lister de problème confirmé. Utiliser --ecarte pour une fausse alerte démontrée.")
    if choix.verdict == "negatif" and not choix.probleme:
        raise Refus("un verdict négatif doit lister au moins un --probleme.")
    rapport[nature] = {
        "verdict": "positif" if choix.verdict == "positif" else "négatif", "agent": choix.agent,
        "date": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "problemes": choix.probleme, "alertes_ecartees": choix.ecarte,
    }
    if nature == "relecture":
        rapport[nature].update(
            documentation="à jour" if choix.documentation == "a-jour" else "incomplète",
            ignores_justifies=choix.ignores_justifies, baisse_justifiee=choix.baisse_justifiee,
        )
    ecrire_rapport(principal, rapport)
    print(f"Avis enregistré : {nature}, {rapport[nature]['verdict']}")
    return rapport


def resume(rapport, problemes):
    t = rapport["tests"]
    lignes = [
        f"## Rapport de validation : {'POSITIF' if not problemes else 'NÉGATIF'}", "",
        f"Commit : `{rapport['sha']}`", f"Cible : `{rapport['cible']}`", "",
        f"- Compilation : {rapport['compilation']}",
        f"- Tests : {t['reussis']} réussis, {t['echecs']} échoués, {t['ignores']} ignorés",
        f"- Contrôles de session : empreinte `{rapport.get('controles', 'absente')}`",
    ]
    for essai in ESSAIS_MAIN if rapport["cible"] == MAIN else ():
        e = (rapport.get("essais") or {}).get(essai, {})
        lignes.append(f"- Essai {essai} : {e.get('reussis', 0)} réussis, {e.get('echecs', 0)} échoués")
    for nom, libelle in (("relecture", "Relecture"), ("securite", "Sécurité")):
        a = rapport.get(nom) or {}
        lignes.append(f"- {libelle} : {a.get('verdict', 'absente')} (relecteur `{a.get('agent', '-')}`)")
        lignes += [f"  - Problème : {p}" for p in a.get("problemes", [])]
        lignes += [f"  - Alerte écartée : {p}" for p in a.get("alertes_ecartees", [])]
        lignes += [f"  - {texte} : {a[c]}" for c, texte in (("ignores_justifies", "Tests ignorés justifiés"),
                                                             ("baisse_justifiee", "Baisse justifiée")) if a.get(c)]
    lignes += ["", *(f"- Bloquant : {p}" for p in problemes), f"Sceau : `{rapport['sceau']}`"]
    return "\n".join(lignes)


def main():
    for flux in (sys.stdout, sys.stderr):
        flux.reconfigure(encoding="utf-8", errors="replace")
    analyse = argparse.ArgumentParser(description="Validation d'un commit.")
    actions = analyse.add_subparsers(dest="action", required=True)
    for nom in ("tests", "relecture", "securite", "verifier", "resume"):
        action = actions.add_parser(nom)
        action.add_argument("--cible", required=True, choices=(DEV, TEST, MAIN))
        if nom in ("relecture", "securite"):
            action.add_argument("--agent", required=True)
            action.add_argument("--verdict", required=True, choices=("positif", "negatif"))
            action.add_argument("--probleme", action="append", default=[])
            action.add_argument("--ecarte", action="append", default=[], help="fausse alerte, avec sa démonstration")
        if nom == "relecture":
            action.add_argument("--documentation", choices=("a-jour", "incomplete"), default="incomplete")
            action.add_argument("--ignores-justifies", default="")
            action.add_argument("--baisse-justifiee", default="")
    choix = analyse.parse_args()

    if choix.action == "tests":
        rapport = tests(choix.cible)
    elif choix.action in ("relecture", "securite"):
        rapport = avis(choix.action, choix)
    else:
        rapport = lire_rapport(dossier_principal(RACINE), git(RACINE, "rev-parse", "HEAD"), choix.cible)
    problemes = problemes_dev(rapport) if choix.cible == DEV else problemes_pr(rapport)
    if choix.action == "resume":
        print(resume(rapport, problemes))
        return
    for probleme in problemes:
        print(f"- {probleme}")
    print("Validation complète." if not problemes else "Validation incomplète ou négative.")
    # Après « tests », les avis manquent encore : seul le résultat des tests donne le code de retour.
    sys.exit(1 if (problemes_dev(rapport) if choix.action == "tests" else problemes) else 0)


if __name__ == "__main__":
    try:
        main()
    except Refus as refus:
        sys.exit(f"REFUSÉ : {refus}")
