# Making the packages

`.github/workflows/packages.yml` does all of this; see [development](../docs/development.md) for how to release.

| Package | For | Made by |
| --- | --- | --- |
| `.AppImage` | any Linux with glibc 2.28 (2018) or later | `linux.sh` |
| `.tar.xz` | the AUR package, or unpacking anywhere | `linux.sh` |
| `.flatpak` | every Linux with Flatpak, also Alpine and NixOS | `flatpak.sh` |
| `-setup.exe`, `-portable.exe` | Windows 10 (1809) and later | `windows.sh` |

By hand, with podman or docker (the first time builds Qt, which is slow):

```bash
packaging/run.sh linux /katib/tools/build-qt.sh linux /build
packaging/run.sh linux /katib/packaging/linux.sh /build /build/packages
packaging/run.sh windows /katib/tools/build-qt.sh windows /build
packaging/run.sh windows /katib/packaging/windows.sh /build /build/packages
```

The results are in `~/.cache/katib-build/ct-linux/packages` and `ct-windows/packages`.
`test-linux.sh` and `test-windows.ps1` try them on a clean system.

After publishing a release, `release.sh` writes the AUR and winget files with its checksums.
The Windows files are not signed, so SmartScreen warns about them the first time.
