#!/bin/sh
# Lance un script avec le premier Python 3.9+ utilisable du poste.
# Sort en 2 s'il n'y en a pas : les hooks appelants bloquent au lieu de laisser passer.
# Un seul démarrage de Python : la version est vérifiée dans le même processus que le script.
amorce='import sys
if sys.version_info < (3, 9): sys.exit(97)
import os, runpy
sys.argv = sys.argv[1:]
sys.path[0] = os.path.dirname(os.path.abspath(sys.argv[0]))
runpy.run_path(sys.argv[0], run_name="__main__")'
for candidat in python python3 py; do
    command -v "$candidat" >/dev/null 2>&1 || continue
    "$candidat" -B -c "$amorce" "$@"
    code=$?
    # 97 : version trop ancienne. 49 : alias Microsoft Store. 126 et 127 : non exécutable.
    case $code in 97|49|126|127) ;; *) exit $code ;; esac
done
echo "Python 3.9 ou plus récent est introuvable : l'installer, puis relancer (voir Documentation/README.md)." >&2
exit 2
