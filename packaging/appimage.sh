#!/usr/bin/env bash
# Asima Hub's AppImage, for Linux systems without Flatpak: one file that runs on Linux from 2022 on
# (glibc 2.35 or newer). Built in a rootless Podman container (packaging/appimage.Containerfile) from
# this repository and Asima UI (ui/ here, or the OS's apps/ui next to it) into
# build/appimage/AsimaHub-x86_64.AppImage, with Qt, OpenSSL and the Breeze icons inside it.
#   packaging/appimage.sh
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."
HUB_ROOT=${PWD}
source packaging/common.sh
OUT=build/appimage
NAME=AsimaHub-x86_64.AppImage

if [[ ${1:-} != --inside ]]; then
    HASH=$(sha256sum packaging/appimage.Containerfile | cut -c1-8)
    IMAGE="localhost/asimaos-hub-appimage:${HASH}"
    podman image exists "${IMAGE}" || podman build -t "${IMAGE}" -f packaging/appimage.Containerfile packaging
    mounts=(-v "${PWD}:/work/asimaos-hub:Z")
    if [[ ! -f ui/CMakeLists.txt ]]; then
        [[ -f ../asimaos/asimaos-shared/apps/ui/CMakeLists.txt ]] || { echo "appimage.sh: Asima UI not found (ui/ or ../asimaos/asimaos-shared/apps/ui)" >&2; exit 1; }
        mounts+=(-v "$(readlink -f ../asimaos/asimaos-shared/apps/ui):/work/asimaos/asimaos-shared/apps/ui:ro,z")
    fi
    source_id=$(hub_source_identity)
    exec podman run --rm -e ASIMAOS_HUB_SOURCE_ID="${source_id}" "${mounts[@]}" \
        -w /work/asimaos-hub "${IMAGE}" bash packaging/appimage.sh --inside
fi

# In the container.
QT=$(echo /opt/qt/*/gcc_64)
ui=${PWD}/ui
[[ -f ${ui}/CMakeLists.txt ]] || ui=/work/asimaos/asimaos-shared/apps/ui
rm -rf "${OUT}" && mkdir -p "${OUT}/qml"
cmake -S . -B "${OUT}/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="${QT}" \
    -DCMAKE_INSTALL_PREFIX=/usr > "${OUT}/configure.log" 2>&1 || { cat "${OUT}/configure.log"; exit 1; }
cmake --build "${OUT}/build"
DESTDIR="${PWD}/${OUT}/AppDir" cmake --install "${OUT}/build" > /dev/null
# Asima UI looks for icons next to the program too (<prefix>/share/icons), for what the system lacks.
cp -a /opt/breeze/usr/share/icons/breeze "${OUT}/AppDir/usr/share/icons/"

# The Qt plugin reads the QML imports from the sources: the Hub's pages and Asima UI.
cp ./*.qml "${OUT}/qml/"
# Besides X11 (xcb, always): Wayland, and offscreen for the command-line modes (--check-feed,
# --pc-check) on a computer without a display.
platforms=$(cd "${QT}/plugins/platforms" && ls libqwayland*.so libqoffscreen.so 2>/dev/null | paste -sd ';' || true)
export QMAKE="${QT}/bin/qmake" LD_LIBRARY_PATH="${QT}/lib" QML_SOURCES_PATHS="${PWD}/${OUT}/qml:${ui}" \
       EXTRA_PLATFORM_PLUGINS="${platforms}" EXTRA_QT_MODULES="svg;waylandclient" NO_STRIP=1
linuxdeploy --appdir "${OUT}/AppDir" --plugin qt \
    --library /usr/lib/x86_64-linux-gnu/libssl.so.3 \
    --desktop-file "${OUT}/AppDir/usr/share/applications/io.github.asimaos.Hub.desktop" \
    --icon-file "${OUT}/AppDir/usr/share/icons/hicolor/scalable/apps/io.github.asimaos.Hub.svg"
ARCH=x86_64 appimagetool --no-appstream --runtime-file /opt/runtime-x86_64 "${OUT}/AppDir" "${OUT}/${NAME}"
write_build_manifest appimage "${OUT}" "${NAME}"
sha256sum "${OUT}/${NAME}"
