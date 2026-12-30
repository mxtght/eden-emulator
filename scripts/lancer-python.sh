#!/bin/sh
# Lance un script avec le premier Python 3.9+ utilisable du poste.
# Sort en 2 s'il n'y en a pas : les hooks appelants bloquent au lieu de laisser passer.
for candidat in python python3 py; do
    if "$candidat" -c 'import sys; sys.exit(sys.version_info < (3, 9))' </dev/null >/dev/null 2>&1; then
        exec "$candidat" -B "$@"
    fi
done
echo "Python 3.9 ou plus récent est introuvable : l'installer, puis relancer (voir Documentation/README.md)." >&2
exit 2
