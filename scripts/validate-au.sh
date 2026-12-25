#!/bin/bash
# Installs the built plug-ins and checks every Audio Unit with Apple's auval and with the plug-in's own host test.
# Used by GitHub Actions. Usage: scripts/validate-au.sh [build folder]
set -euo pipefail
cd "$(dirname "$0")/.."
build="${1:-build}"
scripts/install.sh "$build"

checked=0
while IFS= read -r -d '' bundle; do
    slug="${bundle#"$build"/plugins/}"
    slug="${slug%%/*}"
    plist="$bundle/Contents/Info.plist"
    type="$(plutil -extract AudioComponents.0.type raw "$plist")"
    code="$(plutil -extract AudioComponents.0.subtype raw "$plist")"
    maker="$(plutil -extract AudioComponents.0.manufacturer raw "$plist")"
    echo "== $slug ($type $code $maker)"
    for attempt in 1 2 3 4 5; do   # registering a new Audio Unit takes a moment
        auval -s "$type" 2>/dev/null | grep -q "$code" && break
        sleep 3
    done
    auval -v "$type" "$code" "$maker"

    host_test=("$build/plugins/$slug"/*_host_test_artefacts/Release/*_host_test)
    if grep -rqs -- '"--audio-unit"' "plugins/$slug/tests"; then
        "${host_test[0]}" --audio-unit
    elif [[ "$type" == aumi ]]; then
        "${host_test[0]}" "AudioUnit:MidiEffects/$type,$code,$maker"
    else
        "${host_test[0]}" "AudioUnit:Effects/$type,$code,$maker"
    fi
    checked=$((checked + 1))
done < <(find "$build/plugins" -name "*.component" -prune -print0)
[[ $checked -gt 0 ]] || { echo "No Audio Units found in $build" >&2; exit 1; }
echo "$checked Audio Units checked"
