# Asima Hub for Windows: cross-compiled on Linux with Fedora's MinGW packages of Qt 6, which carry
# the Windows libraries and match the Linux host tools Qt's build needs (moc, qmlcachegen…) to the
# version. Also NSIS for the installer, and Breeze's icons to ship inside.
FROM registry.fedoraproject.org/fedora:45
RUN dnf -y install --setopt=install_weak_deps=False \
        cmake ninja-build mingw64-gcc-c++ mingw64-binutils mingw64-openssl \
        mingw64-qt6-qtbase mingw64-qt6-qtdeclarative mingw64-qt6-qtsvg mingw64-qt6-qttools \
        qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg-devel qt6-qttools-devel qt6-linguist \
        mingw32-nsis breeze-icon-theme zip librsvg2-tools ImageMagick \
    && dnf clean all
