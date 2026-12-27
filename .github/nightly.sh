#!/bin/sh
# Used by workflows/nightly.yml.
#   nightly.sh check          is there anything new since the last nightly release?
#   nightly.sh notes <last>   the text of the release
set -e
case "$1" in
check)
    last=$(git describe --tags --match 'nightly-*' --abbrev=0 2>/dev/null || true)
    if [ -n "$last" ]; then new=$(git rev-list --count "$last..HEAD"); else new=$(git rev-list --count HEAD); fi
    [ "$new" -gt 0 ] && go=true || go=false
    echo "go=$go"
    echo "last=$last"
    echo "tag=nightly-$(date -u +%Y-%m-%d)-$(git rev-parse --short=7 HEAD)"
    echo "$new new commit(s) since ${last:-the beginning}" >&2 ;;
notes)
    echo "Built automatically from $(git rev-parse HEAD). Tested by the automatic tests only, not on a pedal."
    echo
    echo "**Pedal:** \`zsh openmosaic/tools/usb_flash.sh OpenMOSAIC-firmware.itb\` with the pedal on and connected by USB (macOS, see the README). Presets stay."
    echo
    echo "**Mac:** unzip and open OpenMOSAIC. It is not signed by Apple: the first time, macOS refuses to open it. Allow it under System Settings > Privacy & Security > Open Anyway."
    echo
    echo "Licence: GNU GPL version 3. The source is the commit above; parts by others are listed in THIRD_PARTY.md."
    echo
    echo "### Changes${2:+ since $2}"
    echo
    git log --no-merges --max-count=100 --format='- %s (%h)' ${2:+"$2..HEAD"} ;;
*) echo "usage: nightly.sh check | notes [last tag]" >&2; exit 2 ;;
esac
