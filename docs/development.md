# Working on Katib

## Build and test

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
build/katib some-folder
```

This needs CMake, a C++20 compiler and Qt 6.8 or later: `qt6-base qt6-svg` on Arch, `qt6-qtbase-devel qt6-qtsvg` on Fedora.
With such a Qt, everything works except copying Arabic text out of PDF files, which needs the Qt that the releases are built with (see [packaging](../packaging/README.md)).

## What GitHub does

| Workflow | When | How long |
| --- | --- | --- |
| Check | every pull request, and every change on `main` | a few minutes |
| Packages | when packaging changes, for a release, or by hand | about 15 minutes, or an hour when Qt has to be built again |

A newer change stops the run of an older one. Neither workflow has to finish before you can merge.

## Release

1. Raise the version in `CMakeLists.txt` and describe it in `CHANGELOG.md`. Merge that into `main`.
2. On GitHub: **Actions → Packages → Run workflow**, tick **publish**. Or push a tag:

   ```bash
   git tag v0.3.0 && git push origin v0.3.0
   ```

Every platform is built and tested, and only then is the release published, with the notes from `CHANGELOG.md`.
Afterwards, `packaging/release.sh` writes the files for the AUR and winget.

## Where things are

| Folder | |
| --- | --- |
| `src` | the program: `editor*` writing, `markdown` and `pagelayout` the preview, `export*` the exports, `math*` formulas, `vim*` Vim keys, `spelling` and `arabish` help with writing |
| `tests` | the tests, and tools that measure, compare and scramble |
| `packaging` | everything for Linux and Windows packages |
| `patches`, `tools` | the changes to Qt and md4c, and the script that builds Qt |
| `third_party` | code, fonts, dictionaries and licences of others |
