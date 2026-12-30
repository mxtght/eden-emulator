"""Textes français de l'interface : impersonnels, consignes à l'infinitif (CLAUDE.md, règle 9)."""
import re
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

RACINE = Path(__file__).resolve().parent.parent
TRADUCTION = RACINE / "src/yuzu/cloud_sync/translations/cloud_sync_fr.ts"
INSTALLATEUR = RACINE / "scripts/installateur.nsi"
PERSONNE = re.compile(
    r"\b(?:tu|te|toi|ton|ta|tes|tien\w*|vous|votre|vos|vôtres?)\b|\bt['’]|-(?:toi|vous)\b", re.I)
# Verbes de consigne à l'impératif, en début de phrase ou après « , » ou « : ».
IMPERATIF = re.compile(
    r"(?:^|[.!?:,>\n]\s*|\b(?:et|ou|puis)\s+)(?:ne\s+)?(?:arrête|ouvre|choisis|clique|double-clique|copie|crée|vérifie|ferme|"
    r"utilise|réessaie|note|sélectionne|va|télécharge|garde|reconnecte|connecte|ajoute|redémarre|continue|attends|saisis|appuie|lance|quitte|patiente|entre(?=\s+(?:le|la|les|un|une)\s+(?:mot|code|nom|adresse|clé))|\w+ez)\b"
    r"(?!\s+(?:de|des|du)\b)", re.I)
# « Eden … et réessaie » : le sujet est Eden, ce n'est pas une consigne.
SUJET_EDEN = "et réessaie."


def fautes(texte):
    return [m.group().strip() for m in (*PERSONNE.finditer(texte), *IMPERATIF.finditer(texte.replace(SUJET_EDEN, "")))]


class Textes(unittest.TestCase):
    def test_detection(self):
        for texte in ("Choisis la sauvegarde.", "Si tu fermes", "Le jeu tourne. Ferme-la d'abord.", "Vérifiez le disque.",
                      "Lecture de tes dossiers", "Ferme Eden, puis réessaie.", "Choisis-en un autre.", "Ouvre-le pour jouer", "Reconnecte-toi au cloud.",
                      "Entre le mot de passe.", "Lance le jeu."):
            self.assertTrue(fautes(texte), texte)
        for texte in ("Choisir la sauvegarde.", "Copie de la sauvegarde...", "Eden réessaiera.", "La fermer d'abord."):
            self.assertEqual(fautes(texte), [], texte)

    def test_interface(self):
        textes = [t.text or "" for t in ET.parse(TRADUCTION).getroot().iter("translation")]
        self.assertGreater(len(textes), 100)
        self.assertEqual({t: fautes(t) for t in textes if fautes(t)}, {})

    def test_installateur(self):
        textes = re.findall(r'LANG_FRENCH\} "(.*)"', INSTALLATEUR.read_text(encoding="utf-8"))
        self.assertGreater(len(textes), 2)
        self.assertEqual({t: fautes(t) for t in textes if fautes(t)}, {})


if __name__ == "__main__":
    unittest.main()
