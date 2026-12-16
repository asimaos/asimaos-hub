#!/usr/bin/env bash
# Asima Hub for Windows 10 and 11, cross-compiled in a rootless Podman container
# (packaging/windows.Containerfile) from this repository and Asima UI (ui/ here, or the OS's
# apps/ui next to it):
#   build/windows/AsimaHub-Setup-x86_64.exe     an installer (NSIS): Program Files, the Start menu
#   build/windows/AsimaHub-windows-x86_64.zip   the same files, to run without installing
# The .exe isn't code-signed yet: Windows SmartScreen warns about it until it is.
#   packaging/windows.sh
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."
HUB_ROOT=${PWD}
source packaging/common.sh
OUT=build/windows
if [[ ${1:-} != --inside ]]; then
    HASH=$(sha256sum packaging/windows.Containerfile | cut -c1-8)
    IMAGE="localhost/asimaos-hub-windows:${HASH}"
    podman image exists "${IMAGE}" || podman build -t "${IMAGE}" -f packaging/windows.Containerfile packaging
    mounts=(-v "${PWD}:/work/asimaos-hub:Z")
    if [[ ! -f ui/CMakeLists.txt ]]; then
        [[ -f ../asimaos/asimaos-shared/apps/ui/CMakeLists.txt ]] || { echo "windows.sh: Asima UI not found (ui/ or ../asimaos/asimaos-shared/apps/ui)" >&2; exit 1; }
        mounts+=(-v "$(readlink -f ../asimaos/asimaos-shared/apps/ui):/work/asimaos/asimaos-shared/apps/ui:ro,z")
    fi
    # One compile job per 1.5 GB of free memory, at most one per core (as build.sh); ASIMAOS_JOBS=N overrides it.
    free_kb=$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo)
    jobs=$(( free_kb / 1572864 )); (( jobs < 1 )) && jobs=1; (( jobs > $(nproc) )) && jobs=$(nproc)
    source_id=$(hub_source_identity)
    exec podman run --rm -e CMAKE_BUILD_PARALLEL_LEVEL="${ASIMAOS_JOBS:-${jobs}}" \
        -e ASIMAOS_HUB_SOURCE_ID="${source_id}" "${mounts[@]}" -w /work/asimaos-hub \
        "${IMAGE}" bash packaging/windows.sh --inside
fi

# In the container.
MINGW=/usr/x86_64-w64-mingw32/sys-root/mingw
OBJDUMP=x86_64-w64-mingw32-objdump
VERSION=$(sed -n 's/^project(asimaos-hub VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
APP="${OUT}/AsimaHub"
rm -rf "${OUT}" && mkdir -p "${APP}/bin"
# The program's icon (the .exe, the installer, the Start menu): Asima UI's Hub icon as a Windows .ico.
ui=ui; [[ -f ${ui}/CMakeLists.txt ]] || ui=/work/asimaos/asimaos-shared/apps/ui
rsvg-convert -w 256 -h 256 "${ui}/assets/apps/hub.svg" -o "${OUT}/hub-256.png"
magick "${OUT}/hub-256.png" -define icon:auto-resize=256,64,48,32,16 "${OUT}/hub.ico"
mingw64-cmake -S . -B "${OUT}/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DQT_HOST_PATH=/usr \
    -DASIMAOS_HUB_ICON="$(readlink -f "${OUT}/hub.ico")" \
    -DASIMAOS_HUB_FEED=https://asimaos.pages.dev/feed/feed.json > "${OUT}/configure.log" 2>&1 \
    || { cat "${OUT}/configure.log"; exit 1; }
cmake --build "${OUT}/build"
cp "${OUT}/build/asimaos-hub.exe" "${APP}/bin/"

# Qt's plugins and QML modules next to the program (qt.conf says where).
printf '[Paths]\nPlugins = plugins\nQmlImports = qml\n' > "${APP}/bin/qt.conf"
for p in platforms/qwindows.dll imageformats/qsvg.dll imageformats/qico.dll iconengines/qsvgicon.dll \
         tls/qschannelbackend.dll tls/qopensslbackend.dll networkinformation/qnetworklistmanager.dll; do
    [[ -f ${MINGW}/lib/qt6/plugins/${p} ]] || { echo "windows.sh: Qt plugin ${p} missing" >&2; exit 1; }
    install -D "${MINGW}/lib/qt6/plugins/${p}" "${APP}/bin/plugins/${p}"
done
mkdir -p "${APP}/bin/qml"
cp -a "${MINGW}/lib/qt6/qml/QtQuick" "${MINGW}/lib/qt6/qml/QtQml" "${APP}/bin/qml/"
find "${APP}/bin/qml" \( -name '*.qmltypes' -o -name '*d.dll' -o -name '*.debug' \) -delete 2>/dev/null || true

# Every DLL those files need that Windows doesn't have, from the MinGW tree: followed until none is missing.
need() { "${OBJDUMP}" -p "$1" 2>/dev/null | sed -n 's/^\s*DLL Name: //p'; }
mapfile -t todo < <(find "${APP}/bin" -name '*.exe' -o -name '*.dll')
while ((${#todo[@]})); do
    f=${todo[0]}; todo=("${todo[@]:1}")
    for dll in $(need "${f}"); do
        src=$(find "${MINGW}/bin" -maxdepth 1 -iname "${dll}" | head -n1)
        [[ -n ${src} && ! -f ${APP}/bin/$(basename "${src}") ]] || continue
        cp "${src}" "${APP}/bin/"
        todo+=("${APP}/bin/$(basename "${src}")")
    done
done

# Breeze's icons, where Asima UI looks (../share/icons next to bin): only the names the Hub's code
# and Asima UI's use (every quoted word that is an icon name, in every size). Asima UI tints them
# for the light and dark look itself, so Breeze's dark set isn't needed.
mkdir -p "${APP}/share/icons/breeze"
cp /usr/share/icons/breeze/index.theme "${APP}/share/icons/breeze/"
grep -rhoE '"[a-z][a-z0-9.-]{2,60}"' ./*.qml src/*.cpp "${ui}"/*.qml "${ui}"/*.cpp | tr -d '"' | sort -u \
    | while read -r w; do
        (cd /usr/share/icons/breeze && find . -name "${w}.svg") | while read -r f; do
            install -D -m 0644 "/usr/share/icons/breeze/${f}" "${APP}/share/icons/breeze/${f}"
        done
    done
echo "icons: $(find "${APP}/share/icons/breeze" -name '*.svg' | wc -l) files"
cp LICENSE "${APP}/LICENSE.txt"

(cd "${OUT}" && zip -qr AsimaHub-windows-x86_64.zip AsimaHub)
makensis -V2 -DVERSION="${VERSION}" -DSRC="$(readlink -f "${APP}")" -DOUTFILE="$(readlink -f "${OUT}")/AsimaHub-Setup-x86_64.exe" \
    packaging/windows.nsi
(cd "${OUT}" && sha256sum AsimaHub-Setup-x86_64.exe AsimaHub-windows-x86_64.zip > SHA256SUMS)
write_build_manifest windows "${OUT}" AsimaHub-Setup-x86_64.exe AsimaHub-windows-x86_64.zip
ls -la "${OUT}"/*.exe "${OUT}"/*.zip
