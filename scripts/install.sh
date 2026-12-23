#!/bin/bash
# Signs the built plug-ins ad hoc and copies them to your own plug-in folders (no administrator rights needed).
# Usage: scripts/install.sh [build folder] [plug-in folder, such as jv1080-editor]
set -euo pipefail
cd "$(dirname "$0")/.."
build="${1:-build}"
source="$build/plugins${2:+/$2}"
plugins="$HOME/Library/Audio/Plug-Ins"

install_all() {   # install_all <extension> <folder>
    mkdir -p "$plugins/$2"
    find "$source" -name "*.$1" -prune -print0 | while IFS= read -r -d '' bundle; do
        local target
        target="$plugins/$2/$(basename "$bundle")"
        rsync -a --delete "$bundle/" "$target/"
        codesign --force --sign - --timestamp=none "$target"
        touch "$target" "$plugins/$2"   # makes macOS notice the new Audio Unit
        echo "Installed $target"
    done
}
install_all component Components
install_all vst3 VST3
