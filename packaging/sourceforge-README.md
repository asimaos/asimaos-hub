# Asima Hub

Asima Hub is the optional online companion to Asima OS. It is the same on every computer and is
never part of the Asima OS image.

## What it does

- Downloads the installer ISO for Asima OS or Asima OS Cosmic LTS.
- Writes a checked ISO to a USB stick, then reads the stick back.
- Downloads update files. On a computer running that edition, Asima Updater installs the update; on
  another computer, the update can be carried there on a USB stick.
- Shows the project's news and release notes.

Asima Hub does not change the computer. The only thing it writes is the USB stick a person asks it
to prepare.

## Downloads

The files for each Hub version are in the version folders beneath this one. A release can contain:

- `AsimaHub-x86_64.flatpak` — the Flatpak.
- `AsimaHub-x86_64.AppImage` — the AppImage for Linux.
- `AsimaHub-Setup-x86_64.exe` — the Windows installer.
- `AsimaHub-windows-x86_64.zip` — the portable Windows build.
- `SHA256SUMS` — the SHA-256 checksums of the files in the folder.

Check a downloaded file against `SHA256SUMS` before running it.

## Links

- [Website](https://asimaos.pages.dev/)
- [Source code](https://github.com/asimaos/asimaos-hub)

Asima Hub is free and open source. It does not ask for donations.
