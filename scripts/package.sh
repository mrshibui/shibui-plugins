#!/bin/bash
# Signs the built plug-ins ad hoc (free, no Apple account) and makes one zip per plug-in in dist/.
# Usage: scripts/package.sh [build folder]
set -euo pipefail
cd "$(dirname "$0")/.."
build="${1:-build}"
mkdir -p dist

package() {   # package <folder in plugins/> <product name> <version>
    local slug="$1" product="$2" version="$3" stage au vst3 archs
    au="$build/plugins/$slug/MidiLoopGuardAU_artefacts/Release/AU/$product.component"
    vst3="$build/plugins/$slug/MidiLoopGuardVST3_artefacts/Release/VST3/$product.vst3"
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
    rm -f "dist/$slug-$version-macos.zip"
    ditto -c -k --keepParent "$stage/$product" "dist/$slug-$version-macos.zip"
    rm -r "$stage"
    (cd dist && shasum -a 256 "$slug-$version-macos.zip" | tee "$slug-$version-macos.zip.sha256")
}

version="$(sed -n 's/^set(LOOP_GUARD_VERSION \(.*\))/\1/p' plugins/midi-loop-guard/CMakeLists.txt)"
package midi-loop-guard "MIDI Loop Guard" "$version"
