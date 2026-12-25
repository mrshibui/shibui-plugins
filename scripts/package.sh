#!/bin/bash
# Signs the built plug-ins ad hoc (free, no Apple account) and makes one zip per plug-in in dist/.
# Usage: scripts/package.sh [build folder]
# SHIBUI_PLUGINS="canon morph" packages only those folders in plugins/.
set -euo pipefail
cd "$(dirname "$0")/.."
build="${1:-build}"
mkdir -p dist

package() {   # package <folder in plugins/> <product name> <CMake target prefix> <version>
    local slug="$1" product="$2" target="$3" version="$4" stage au vst3 archs
    [[ -z "${SHIBUI_PLUGINS:-}" || " $SHIBUI_PLUGINS " == *" $slug "* ]] || return 0
    if [[ -d "$build/plugins/$slug/${target}_artefacts" ]]; then   # an audio effect: one target makes both formats
        au="$build/plugins/$slug/${target}_artefacts/Release/AU/$product.component"
        vst3="$build/plugins/$slug/${target}_artefacts/Release/VST3/$product.vst3"
    else
        au="$build/plugins/$slug/${target}AU_artefacts/Release/AU/$product.component"
        vst3="$build/plugins/$slug/${target}VST3_artefacts/Release/VST3/$product.vst3"
    fi
    stage="$(mktemp -d)"
    mkdir "$stage/$product"
    for bundle in "$au" "$vst3"; do
        ditto "$bundle" "$stage/$product/$(basename "$bundle")"
        codesign --force --sign - --timestamp=none "$stage/$product/$(basename "$bundle")"
        codesign --verify --strict "$stage/$product/$(basename "$bundle")"
        archs="$(lipo -archs "$stage/$product/$(basename "$bundle")/Contents/MacOS/$product")"
        [[ "$archs" == *arm64* && "$archs" == *x86_64* ]] || { echo "Not universal: $archs" >&2; exit 1; }
    done
    cp LICENSE "$stage/$product/LICENSE.txt"
    cp "plugins/$slug/INSTALL.txt" "$stage/$product/"
    mkdir "$stage/$product/Font licences"
    cp shared/fonts/OFL-*.txt "$stage/$product/Font licences/"
    [[ ! -d "plugins/$slug/web/fonts" ]] || cp "plugins/$slug"/web/fonts/OFL-*.txt "$stage/$product/Font licences/"
    rm -f "dist/$slug-$version-macos.zip"
    ditto -c -k --keepParent "$stage/$product" "dist/$slug-$version-macos.zip"
    rm -r "$stage"
    (cd dist && shasum -a 256 "$slug-$version-macos.zip" | tee "$slug-$version-macos.zip.sha256")
}

version() { sed -n "s/^set($2 \(.*\))/\1/p" "plugins/$1/CMakeLists.txt"; }   # version <folder> <CMake variable>

package midi-loop-guard "MIDI Loop Guard" MidiLoopGuard "$(version midi-loop-guard LOOP_GUARD_VERSION)"
package orchestral-humanizer "Orchestral Humanizer" OrchestralHumanizer "$(version orchestral-humanizer HUMANIZER_VERSION)"
package archive-sound "Archive Sound" ArchiveSound "$(version archive-sound ARCHIVE_SOUND_VERSION)"
package total-recall "Total Recall" TotalRecall "$(version total-recall TOTAL_RECALL_VERSION)"
package kringloop "Kringloop" Kringloop "$(version kringloop KRINGLOOP_VERSION)"
package divisi "Divisi" Divisi "$(version divisi DIVISI_VERSION)"
package tape-loop "Tape Loop" TapeLoop "$(version tape-loop TAPE_LOOP_VERSION)"
package canon "Canon" Canon "$(version canon CANON_VERSION)"
package adem "Adem" Adem "$(version adem ADEM_VERSION)"
package dirigent "Dirigent" Dirigent "$(version dirigent DIRIGENT_VERSION)"
package articulation "Articulation" Articulation "$(version articulation ARTICULATION_VERSION)"
package bevries "Bevries" Bevries "$(version bevries BEVRIES_VERSION)"
package kamer "Kamer" Kamer "$(version kamer KAMER_VERSION)"
package schaduw "Schaduw" Schaduw "$(version schaduw SCHADUW_VERSION)"
package harmonie "Harmonie" Harmonie "$(version harmonie HARMONIE_VERSION)"
package stemming "Stemming" Stemming "$(version stemming STEMMING_VERSION)"
package bandrecorder "Bandrecorder" Bandrecorder "$(version bandrecorder BANDRECORDER_VERSION)"
package ruimteplan "Ruimteplan" Ruimteplan "$(version ruimteplan RUIMTEPLAN_VERSION)"
package partituur "Partituur" Partituur "$(version partituur PARTITUUR_VERSION)"
package jv1080-editor "JV-1080 Editor" Jv1080Editor "$(version jv1080-editor JV1080_EDITOR_VERSION)"
package pro800-randomizer "Pro-800 Randomizer" Pro800Randomizer "$(version pro800-randomizer PRO800_RANDOMIZER_VERSION)"
package pro800-editor "Pro-800 Editor" Pro800Editor "$(version pro800-editor PRO800_EDITOR_VERSION)"
package morph "Morph" Morph "$(version morph MORPH_VERSION)"
