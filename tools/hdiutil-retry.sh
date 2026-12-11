#!/bin/bash
# Remplace hdiutil pour CPack (CPACK_COMMAND_HDIUTIL, macOS) : « hdiutil detach » échoue parfois
# (« Resource busy ») tant que macOS analyse encore l'image disque qui vient d'être écrite
# (XProtect, Spotlight). Le détachement est réessayé, puis forcé ; les autres commandes passent telles quelles.
if [[ "$1" != detach ]]; then
    exec /usr/bin/hdiutil "$@"
fi
for attempt in 1 2 3 4 5 6 7 8 9 10; do
    /usr/bin/hdiutil "$@" && exit 0
    echo "hdiutil detach : essai $attempt refusé, nouvel essai dans 3 s" >&2
    sleep 3
done
exec /usr/bin/hdiutil "$@" -force
