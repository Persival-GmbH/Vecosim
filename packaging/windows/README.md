# Windows packaging resources

- `app.ico`: application icon of the executable and the installer, rendered from
  `packaging/linux/de.persival.Vecosim.svg` (the same icon as on Linux) in the sizes 16, 24, 32, 48, 64, 128 and
  256 px. To regenerate it after changing the SVG, render the sizes with Inkscape (`inkscape <svg> --export-type=png
  --export-filename=icon_<size>.png -w <size> -h <size>`) and combine them into one `.ico`, e.g. with Pillow
  (`Image.save("app.ico", sizes=[...], append_images=[...])`).
- `app.rc`: resource script that embeds the icon into the executable.
- `utf8.manifest`: application manifest that makes UTF-8 the ANSI code page of Vecosim's executables and test
  executables (Windows 10 1903 and later), so that narrow strings and file names are UTF-8 as on Linux, also inside
  the FMUs they load. Added with `vecosim_use_utf8_code_page()` (top-level `CMakeLists.txt`).
- `NSIS.InstallOptions.ini.in`: the installer's options page, which offers to add `vecosim-cli` to the `PATH`.
  It replaces CPack's page of the same name, which CPack looks up in `CMAKE_MODULE_PATH` first; it differs only in the
  texts, the default choice (current user) and the missing desktop icon checkbox. The NSIS template reads its fields
  2 to 4 by number.

SPDX-FileCopyrightText: 2026 Persival GmbH
SPDX-License-Identifier: MPL-2.0
