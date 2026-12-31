# Asima Hub's AppImage builder (packaging/appimage.sh). Ubuntu 22.04's C library (glibc 2.35) is
# the newest the AppImage asks for, so it runs on Linux systems from 2022 on. Qt is the Qt
# Company's own build (built on RHEL 9, fetched and checked by aqtinstall); the Breeze icons are
# Asima OS's, from the Arch Linux snapshot the Hub's build container uses; the AppImage tools and
# runtime are pinned releases. Each of those downloads is checked against its checksum.
FROM docker.io/library/ubuntu:22.04
ARG QT_VERSION=6.12.1
ARG BREEZE=breeze-icons-6.31.0-1-x86_64.pkg.tar.zst
ARG BREEZE_SHA256=e9ab48135e849327523a3fb1f0a1d0994aa8561a747c7dec24ecca2c569b8bb8

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        build-essential ca-certificates curl file python3-pip zstd \
        libssl-dev libgl-dev libegl-dev libfontconfig1-dev libfreetype-dev libxkbcommon-dev \
        libxkbcommon-x11-0 libdbus-1-3 libx11-xcb1 libxcb-cursor0 libxcb-icccm4 libxcb-image0 \
        libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-xinerama0 libxcb-xkb1 \
        libwayland-client0 libwayland-cursor0 libwayland-egl1 \
    && rm -rf /var/lib/apt/lists/*

# CMake from PyPI: the Hub needs 3.24 or newer, Ubuntu 22.04 has 3.22.
RUN pip3 install --no-cache-dir aqtinstall==3.3.0 cmake==4.5.1 ninja==1.13.2 \
    && aqt install-qt linux desktop "${QT_VERSION}" linux_gcc_64 --outputdir /opt/qt \
        --archives qtbase qtdeclarative qtsvg qttools qtwayland icu \
    && rm -f aqtinstall.log

RUN curl -fsSL -o /tmp/breeze.pkg.tar.zst "https://archive.archlinux.org/packages/b/breeze-icons/${BREEZE}" \
    && echo "${BREEZE_SHA256}  /tmp/breeze.pkg.tar.zst" | sha256sum -c - \
    && mkdir -p /opt/breeze && tar --zstd -xf /tmp/breeze.pkg.tar.zst -C /opt/breeze usr/share/icons/breeze \
    && rm /tmp/breeze.pkg.tar.zst

# The tools are AppImages themselves: unpacked here, as a container has no FUSE to mount them.
RUN set -e; cd /opt; gh=https://github.com; \
    for t in "linuxdeploy ${gh}/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d" \
             "linuxdeploy-plugin-qt ${gh}/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage 15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724" \
             "appimagetool ${gh}/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0"; do \
        set -- $t; curl -fsSL -o tool.AppImage "$2"; echo "$3  tool.AppImage" | sha256sum -c -; \
        chmod +x tool.AppImage; ./tool.AppImage --appimage-extract > /dev/null; mv squashfs-root "$1"; rm tool.AppImage; \
        ln -s "/opt/$1/AppRun" "/usr/local/bin/$1"; \
    done; \
    curl -fsSL -o /opt/runtime-x86_64 "${gh}/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64"; \
    echo "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d  /opt/runtime-x86_64" | sha256sum -c -
