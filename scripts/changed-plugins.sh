#!/bin/bash
# Lists the plug-ins (folder names, on one line) that have to be built again after a change. Used by GitHub Actions.
# Usage: scripts/changed-plugins.sh <old commit> [new commit]
#        scripts/changed-plugins.sh --files < list of changed files
# An old commit that git does not know, such as on a new branch, gives all plug-ins.
set -euo pipefail
cd "$(dirname "$0")/.."

all() { for file in plugins/*/CMakeLists.txt; do basename "$(dirname "$file")"; done; }

affected_by() {   # affected_by <file>
    case "$1" in
        *.md | plugins/*/screenshot*.png)       ;;   # only text and pictures
        plugins/total-recall/*)                 echo total-recall morph pro800-editor pro800-randomizer ;;   # share its MIDI ports
        plugins/pro800-randomizer/*)            echo pro800-randomizer pro800-editor ;;                      # shares its knobs
        plugins/*/*)                            echo "$1" | cut -d/ -f2 ;;
        tests/Archive*)                         echo archive-sound ;;
        tests/Humanizer*)                       echo orchestral-humanizer ;;
        tests/*)                                echo midi-loop-guard ;;
        third_party/mts-esp/*)                  echo stemming ;;
        shared/conductor/*)                     echo adem dirigent orchestral-humanizer ;;
        shared/* | cmake/* | third_party/* | CMakeLists.txt) all ;;
    esac                                             # the rest is not part of a plug-in
}

if [[ "${1:-}" == --files ]]; then
    files="$(cat)"
elif git cat-file -e "$1^{commit}" 2>/dev/null; then
    files="$(git diff --name-only --no-renames "$1" "${2:-HEAD}")"
else
    files="CMakeLists.txt"
fi

wanted="$(while IFS= read -r file; do affected_by "$file"; done <<< "$files" | tr ' ' '\n' | sort -u)"
# Only plug-ins that still exist.
comm -12 <(all | sort) <(echo "$wanted") | paste -sd ' ' -
