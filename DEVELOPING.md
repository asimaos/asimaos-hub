# Developing Asima Hub

Asima Hub is Asima OS's online companion; [README.md](README.md) describes what it does and where it
is downloaded. This file is for people building and releasing it.

## Building

Everything runs in a rootless Podman container; nothing is installed on the PC.

```bash
./build.sh                 # build into build/ (Qt 6, OpenSSL)
./build.sh test            # build, then the end-to-end tests in tests/ (feed checks, PC check, USB writing)
./build.sh screenshots     # render every screen, light and dark, into screenshots/
./build.sh translations    # collect new strings into i18n/*.ts
./build.sh qmllint         # build, then check every QML file (warnings fail)
packaging/windows.sh       # Windows: build/windows/AsimaHub-Setup-x86_64.exe and AsimaHub-windows-x86_64.zip
```

Asima UI comes from `ui/` (a copy of Asima OS (KDE)'s `apps/ui`, updated with every release of
the Hub). The feed key's public half is in `src/feedcheck.h`; a fork with its own feed puts its own
there.

## Releasing

Asima Hub ships as a Linux AppImage and a Windows installer/portable zip (D89); Flatpak and Snap
are no longer distribution formats. Its builds are attached to a GitHub Release here. "Get Asima
Hub" in Asima Setup uses its built-in App Center engine, whose sources can change.

1. Raise `VERSION` in `CMakeLists.txt` and add a `<release>` to `io.github.asimaos.Hub.metainfo.xml`.
2. `packaging/appimage.sh` builds `build/appimage/AsimaHub-x86_64.AppImage` in a Podman container
   (`packaging/appimage.Containerfile`: Ubuntu 22.04, the Qt Company's Qt, pinned AppImage tools).
   `packaging/windows.sh` builds `build/windows/AsimaHub-Setup-x86_64.exe` and
   `build/windows/AsimaHub-windows-x86_64.zip` in a Podman container.
3. Make a release with the tag `v<version>` and all three files attached, as a normal release (not
   a pre-release), so that `releases/latest/download/AsimaHub-x86_64.AppImage`,
   `…/AsimaHub-Setup-x86_64.exe` and `…/AsimaHub-windows-x86_64.zip` point at them.
4. `packaging/upload-sourceforge --upload` puts the same files, with a `SHA256SUMS` file, on
   SourceForge too, in the flat Files → `applications/asimaoshub/` folder, replacing the fixed
   names from the previous release (the Internet Archive and SourceForge keep the old release's
   history and the older version folders stay as they are). Add `--wait` to keep checking
   (every `SF_RETRY_SECONDS`, default 300) while SourceForge's File Release System is unavailable,
   then upload when it returns; nothing is sent while the SSH endpoint closes before its banner.
   It also sends the product's root `README.md` as `applications/asimaoshub/README.md`. Without
   `--upload` it only lists what would go up. It uses `~/.ssh/id_ed25519_sourceforge` when that key
   is present. Each packaging script records the Hub version and source identity it built; the
   uploader refuses files left over from an older version or source identity. A cleaned workspace
   can point `ASIMAOS_HUB_RELEASE_DIR` at a finished payload. Its `release.info` must say plainly
   when the payload's hashes are verified but its exact source identity was not recorded.
5. Add the new artifacts to the website's `feed/hub.json` (`version`, `linux` and `windows` with
   `url`, `size`, `sha256`, `mirrors`), so the running Hub offers the self-update and checks the
   file against the signed feed.
6. Say in the news that a new version is out.
