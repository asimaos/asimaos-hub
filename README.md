# Asima Hub

Asima OS's online companion, the same on every computer (D75): it downloads Asima OS (either
edition), writes the USB stick to install it with, and downloads update files, which Asima Updater
installs, on the computer itself or, carried on a USB stick, on another one. It also shows the
project's news. It is never part of the Asima OS image, and it changes nothing on the computer but
the USB stick it is asked to write: install it only if you want it.

App ID `io.github.asimaos.Hub`. Qt 6 and QML, with Asima UI, the design system it shares with the
Asima OS apps. Website: [asimaos.pages.dev](https://asimaos.pages.dev/) · the OS:
[asimaos/asimaos](https://github.com/asimaos/asimaos).

## What it does

| Page | Shows | Actions |
| --- | --- | --- |
| Download | The two editions, Asima OS (KDE Plasma, the newest kernel) and Asima OS Cosmic LTS (COSMIC, Linux's long-term kernel), each with its newest version; "What you'll get on this PC"; the chosen edition's ISO | Download the ISO (resumes where it stopped, tries the file's mirrors), checked against the feed's SHA-256; then "Write it to a USB stick" |
| USB stick | The ISOs ready to write: the ones downloaded here, and one the person chose from the computer once its SHA-256 matches an ISO in the signed feed; the USB sticks plugged in | Write the ISO to a stick (below), and how to start a computer from it |
| Updates | The chosen edition's newest release (test versions too when switched on); on Asima OS its own edition first, with the version installed now | Download the update file, checked against the feed's SHA-256. On a computer running that edition: "Open in Asima Updater" (the file opens through the desktop portal in Asima Updater, which checks its signature and edition and installs it). Elsewhere: "Show the file", with the steps to carry it to the other computer on a USB stick |
| What's new | The news, and the notes of every version of the chosen edition, the installed one marked | Read more (a news item's link) |
| Sources | Where the Hub goes online | Add, switch off or remove feed sources and download sources of your own |

Only the first page differs: on Asima OS the Hub opens on Updates (with its own edition), elsewhere
on Download (with Asima OS). Every feature is there on both.

| Runs on | As | Updates itself | Status |
| --- | --- | --- | --- |
| Asima OS and other Linux | Flatpak: Flathub first, an Asima Flatpak repository as the fallback | Through Flatpak; the trial bundle doesn't, so it is downloaded again | Built: trial bundle on GitHub Releases; Flathub later |
| Other Linux | AppImage (Linux from 2022 on: glibc 2.35 or newer), with Qt, OpenSSL and the Breeze icons inside | No: downloaded again when the news says a new one is out | Built: on GitHub Releases (SourceForge mirror pending) |
| Windows 10 and 11 | Installer (`AsimaHub-Setup-x86_64.exe`) and portable zip (`AsimaHub-windows-x86_64.zip`), cross-compiled with Fedora's MinGW Qt 6 (`packaging/windows.sh`) | No: downloaded again when the news says a new one is out | Built; not yet tried on Windows; not code-signed yet (SmartScreen warns) |
| Linux with the Snap Store | Snap | Through the Snap Store | Later |

The Hub's own files are attached to this repository's GitHub Releases; `releases/latest/download/<file>`
always gives the newest. On Asima OS, "Get Asima Hub" in Asima OS Manager asks Asima App Center,
which downloads it from there (App Center is the one system app whose online addresses can change).

**Current version:** `1.12.2`, released on GitHub Releases with the Flatpak, AppImage, Windows
installer and Windows portable archive. The SourceForge mirror is pending while SourceForge's File
Release System is unavailable.

**"What you'll get on this PC" never refuses anyone.** It reads `/sys` and `/proc` as the
installer does and, like the installer, switches features off and says why: no TPM 2.0 means the
disk asks for its passphrase at each start; Secure Boot off means no lockdown of unsigned drivers;
an NVIDIA card older than GTX 16xx / RTX 20xx runs the desktop well and games less well. Only three
things stop an install, because the PC can't start or hold Asima OS: a processor that isn't 64-bit
x86, a start in legacy BIOS mode (the check says how to switch to UEFI) and no disk of at least
48 GB. What can't be read (the firmware, from inside a sandbox or a container) is said, never
guessed; the installer on the stick checks it again, chooses the disk and erases only that one.
`asimaos-hub --pc-check` prints the check (`ASIMAOS_HUB_TEST_SYSROOT` puts a folder in front of
`/sys` and `/proc`, for the tests).

**Writing the USB stick** goes through UDisks, like the desktop's own disk tools. Only whole USB or
removable drives are offered (never one UDisks counts as part of the system, never a read-only
one); one smaller than the ISO is marked "Too small". After a typed `ERASE`, the Hub checks that
the stick is still the one listed (the same drive and size, so another disk plugged in under its
name is never written), unmounts its partitions and has UDisks open it exclusively, which asks for
the administrator's password. It writes the ISO, flushes it, compares what it wrote with the feed's
SHA-256, then reads the stick back and compares again; only then does it call the stick ready.
`asimaos-hub --write-test ISO --sha256 HEX` writes to the file named by `ASIMAOS_HUB_TEST_TARGET`
instead (the tests; without it nothing is written).

**An ISO from elsewhere** (the website, SourceForge, a mirror) is written only when it is one the
signed feed lists: the Hub works out its SHA-256 in the background (with a Stop button) and looks
for it among every ISO in the feed, of both editions and every channel. A match is offered under its
edition and release name ("Asima OS Cosmic LTS Stable 1.12.1"); anything else is refused with the
reason. Inside the
Flatpak the file comes through the file chooser (the document portal), so the sandbox opens no
folder for it.

**Sources.** Services move over the years, so the Sources page lists where the Hub goes online: the
feed address this version ships (only an update of the Hub changes it), then sources the person
adds, tried in turn; and for the downloads, after the file's own address and its mirrors in the
feed, download sources of the person's (the same file name in another folder). Signed data stays
safe from any source: the feed is checked against the feed key, the downloads against the feed's
SHA-256.

**The feed** (format 2, built) is one JSON file on the Asima OS website,
`https://asimaos.pages.dev/feed/feed.json`, with a detached Ed25519 signature,
`feed.json.sig`, made with the **feed key**. The Hub carries the feed key's public half
(`src/feedcheck.h`, with its fingerprint) and refuses a feed whose signature doesn't verify, as a
whole; the release key stays for the OS. The website's `scripts/make-feed` builds the feed from the
website's news posts and its `feed/` folder (the published versions of both editions with their
channel and mirrors) and signs it. The update file and the ISO are checked against
the feed's SHA-256, and Asima Updater checks an update's release signature again.

```json
{ "format": 2,
  "releases": [ { "version": "2026.12.20.1", "productId": "asimaos", "channel": "stable", "date": "2026-12-20", "name": "Stable 1.12", "notes": ["…"],
                  "update": { "url": "https://downloads.sourceforge.net/project/asima-os/main/stable/latest/asimaos-x86_64.aosupd", "size": 3463950408, "sha256": "…",
                              "mirrors": ["https://archive.org/download/asimaos-main-stable/asimaos-x86_64.aosupd"] },
                  "iso":    { "url": "https://downloads.sourceforge.net/project/asima-os/main/stable/latest/asimaos-x86_64.iso", "size": 4621869056, "sha256": "…",
                              "mirrors": ["https://archive.org/download/asimaos-main-stable/asimaos-x86_64.iso"] } } ],
  "news":   [ { "date": "2026-12-20", "title": "…", "text": "…", "link": "https://…" } ] }
```

`productId` is the edition: `asimaos` or `asimaos-lts` (a release without one is Asima OS's, as in
feeds made before the editions were split). Older Hub versions read `groups`, `look`, `links` and
`reports` too; this one ignores them.

The feed's address is set at build time (`ASIMAOS_HUB_FEED`, https only): the Flatpak's is the one
above; other builds have none and say so. `asimaos-hub --check-feed FILE [--feed-key HEX] [--test-versions] [--edition asimaos-lts] [--iso-sha256 HEX]`
checks a feed file against `FILE.sig` and prints what the Hub reads from it for that edition, and
which release an ISO with that SHA-256 is (the tests use it). Inside the
Flatpak it reads the installed version from the host (`/run/host/os-release`) and saves downloads
in the Downloads folder (`--filesystem=xdg-download`), from where Asima Updater opens them; on the
system bus it talks only to UDisks, to write the ISO to a USB stick, and on the session bus only to
the notification service. The Flatpak bundle:
`packaging/flatpak.sh` (below).

## Building

Everything runs in a rootless Podman container; nothing is installed on the PC.

```bash
./build.sh                 # build into build/ (Qt 6, OpenSSL)
./build.sh test            # build, then the end-to-end tests in tests/ (feed checks, PC check, USB writing)
./build.sh screenshots     # render every screen, light and dark, into screenshots/
./build.sh translations    # collect new strings into i18n/*.ts
./build.sh qmllint         # build, then check every QML file (warnings fail)
packaging/windows.sh       # Windows: build/windows/AsimaHub-Setup-x86_64.exe and AsimaHub-windows-x86_64.zip
packaging/flatpak.sh       # the Flatpak bundle: build/flatpak/AsimaHub-x86_64.flatpak (--install to try it)
```

Asima UI comes from `ui/` (a copy of the OS's `asimaos-shared/apps/ui`, updated with every release of the Hub).
The feed key's public half is in `src/feedcheck.h`; a fork with its own feed puts its own there.

## Releasing

Until Asima Hub is on Flathub, its Flatpak, AppImage and Windows installer are attached to a GitHub
Release here. "Get Asima Hub" in the read-only Asima OS apps asks Asima App Center, whose sources
can change.

1. Raise `VERSION` in `CMakeLists.txt` and add a `<release>` to `io.github.asimaos.Hub.metainfo.xml`.
2. `packaging/flatpak.sh` builds `build/flatpak/AsimaHub-x86_64.flatpak` (flatpak-builder, or
   Flathub's `org.flatpak.Builder` when the host has none; the KDE runtime comes from Flathub).
   `packaging/appimage.sh` builds `build/appimage/AsimaHub-x86_64.AppImage` in a Podman container
   (`packaging/appimage.Containerfile`: Ubuntu 22.04, the Qt Company's Qt, pinned AppImage tools).
   `packaging/windows.sh` builds `build/windows/AsimaHub-Setup-x86_64.exe` and
   `build/windows/AsimaHub-windows-x86_64.zip` in a Podman container.
3. Make a release with the tag `v<version>` and all four files attached, as a normal release (not
   a pre-release), so that `releases/latest/download/AsimaHub-x86_64.flatpak`,
   `…/AsimaHub-x86_64.AppImage`, `…/AsimaHub-Setup-x86_64.exe` and
   `…/AsimaHub-windows-x86_64.zip` point at them.
4. `packaging/upload-sourceforge --upload` puts the same files, with a `SHA256SUMS` file, on
   SourceForge too, in Files → `applications/Asima OS Hub/<version>/`. Add `--wait` to keep checking
   (every `SF_RETRY_SECONDS`, default 300) while SourceForge's File Release System is unavailable,
   then upload when it returns; nothing is sent while the SSH endpoint closes before its banner.
   It also sends
   `packaging/sourceforge-README.md` as that product folder's README. Without `--upload` it only
   lists what would go up. It uses `~/.ssh/id_ed25519_sourceforge` when that key is present. Each
   packaging script records the Hub version and source identity it built; the uploader refuses files
   left over from an older version or source identity. A cleaned workspace can point
   `ASIMAOS_HUB_RELEASE_DIR` at a finished payload. Its `release.info` must say plainly when the
   payload's hashes are verified but its exact source identity was not recorded.
5. Say in the news that a new version is out.

## Credits

What Asima Hub is built on, and the help it had: [CREDITS.md](CREDITS.md).

## License

GPL-3.0-or-later, like Asima OS.
