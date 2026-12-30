"""Accès des hooks Git au contrôle commun des données personnelles (scripts/vie_privee.py)."""
import sys
from pathlib import Path

# En dernier : scripts/ contient aussi un module « commun ».
sys.path.append(str(Path(__file__).resolve().parents[1] / "scripts"))

from vie_privee import (  # noqa: E402, F401
    NOREPLY, ListeAbsente, binaire, binaire_personnel, donnee_personnelle, noms_du_poste,
)
