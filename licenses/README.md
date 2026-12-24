# Third-party license texts

Full license texts of the third-party components shipped with Vecosim. The About dialog shows
them, embedded as Qt resources; the packages install them. Which component uses which file is listed in
`src/about/third_party_components.cpp`, and a unit test checks that every file here is used and that every library
under `lib/` is listed. Vecosim's own license is `LICENSE` in the root folder.

Each text is copied unchanged from the component's source:

| File | Copied from |
|---|---|
| `qt-LGPL-3.0-only.txt`, `qt-GPL-3.0-only.txt` | `LICENSES/` of qtbase, tag v6.12.0 (https://github.com/qt/qtbase) |
| `protobuf.txt` | `LICENSE` of the Protocol Buffers 21.12 (C++ 3.21.12) source release |
| `open-simulation-interface.txt` | `lib/osi-cpp/open-simulation-interface/LICENSE` (identical to `lib/osi-cpp/LICENSE`) |
| `glm.txt` | `lib/glm/copying.txt` |
| `glad.txt` | `LICENSE` of glad, tag v0.1.36 (https://github.com/Dav1dde/glad); covers the generated `lib/glad` |
| `tinygltf.txt` | `lib/tinygltf/LICENSE` |
| `stb_image.txt` | License section at the end of `lib/tinygltf/stb_image.h` |
| `stb_dxt.txt` | License section at the end of `lib/stb/stb_dxt.h` |
| `nlohmann-json.txt` | `lib/json/LICENSE.MIT` |
| `json-schema-validator.txt` | `lib/json-schema-validator/LICENSE` |
| `earcut.txt` | `lib/earcut/LICENSE` |
| `ktx-software-Apache-2.0.txt` | `lib/KTX-Software/LICENSES/Apache-2.0.txt` (KTX-Software's `LICENSE.md` refers to it) |
| `basis-universal.txt` | `lib/KTX-Software/external/basisu/LICENSE` |
| `astc-encoder.txt` | `lib/KTX-Software/external/astc-encoder/LICENSE.txt` |
| `uthash.txt` | Copyright line of `lib/KTX-Software/lib/uthash.h` followed by `lib/KTX-Software/LICENSES/BSD-1-Clause.txt` (the license the header names) |
| `zstd.txt` | `lib/KTX-Software/external/basisu/zstd/LICENSE` |
| `libzmq.txt` | `lib/libzmq/LICENSE` |
| `libzmq-sha1.txt` | `lib/libzmq/external/sha1/license.txt` |
| `wepoll.txt` | `lib/libzmq/external/wepoll/license.txt` |
| `cppzmq.txt` | `lib/cppzmq/LICENSE` |
| `miniz.txt` | `lib/miniz/LICENSE` |
| `pugixml.txt` | `lib/pugixml/LICENSE.md` |
| `zstd-1.5.7.txt` | `lib/zstd/LICENSE` (Zstandard 1.5.7, used under its BSD license; the library is dual-licensed with GPL-2.0) |
| `lz4.txt` | `lib/lz4/lib/LICENSE` (the BSD-2-Clause license of the LZ4 library, which Vecosim compiles; the command line tools are GPL and not used) |
| `openmaterial-3d.txt` | `LICENSE` of OpenMATERIAL-3D, tag v1.1.0 (https://github.com/asam-ev/OpenMATERIAL-3D); covers the schemas in `src/assets/schemas` (1.0.0 and 1.1.0; the 1.0.0 material schema with one spelling change in a description) |
| `fmi-standard.txt` | `LICENSE.txt` of fmi-standard, tag v2.0.5 (https://github.com/modelica/fmi-standard); its first part, BSD-2-Clause, covers the headers in `lib/fmi/2.0`, the rest is the CC-BY-SA-4.0 license of the specification documents |
| `icu.txt` | `icu4c/LICENSE` of ICU, tag release-73-2 (https://github.com/unicode-org/icu); ICU 73.2 ships with Qt's Linux libraries |
| `abseil.txt` | `LICENSE` of Abseil, tag 20260107.1 (https://github.com/abseil/abseil-cpp) |
| `utf8_range.txt` | `third_party/utf8_range/LICENSE` of Protocol Buffers, tag v33.4 (https://github.com/protocolbuffers/protobuf) |
| `poly-haven-CC0-1.0.txt` | `lib/KTX-Software/LICENSES/CC0-1.0.txt` (the official CC0 1.0 text; Poly Haven assets are CC0) |
| `esmini.txt` | `lib/esmini/LICENSE` (esmini 3.12.1-dev+cb19608d) |
| `esmini-fmt.txt` | `lib/esmini/externals/fmt/LICENSE` (identical to esmini's `3rd_party_terms_and_licenses/fmt_LICENSE.txt`) |
| `esmini-pugixml.txt`, `esmini-expr.txt`, `esmini-tiny-yaml.txt`, `esmini-odrspiral.txt`, `esmini-clothoids.txt`, `esmini-jrc-fsm-EUPL-1.2.txt`, `esmini-dirent.txt` | `pugixml_LICENSE.txt`, `expr_LICENSE.txt`, `Tiny_Yaml.txt`, `odrSpiral_LICENCE.txt`, `clothoids_LICENSE.txt`, `JRC-FSM_LICENSE.txt` and `dirent_LICENSE.txt` of `lib/esmini/3rd_party_terms_and_licenses/` |
| `zlib.txt` | License comment at the top of `include/zlib.h` (zlib 1.3.1) in esmini's OSI package `osi-v3.8.0_1` |

The bundled esmini FMU (`bundled/esmini`) contains esmini, the parts of esmini listed above and esmini's prebuilt OSI
package `osi-v3.8.0_1` (OSI 3.8.0, Protocol Buffers 29.3 with upb, Abseil 20240722.1, utf8_range and zlib 1.3.1). OSI,
Protocol Buffers, Abseil and utf8_range use the texts above: the `LICENSE` files of Protocol Buffers v29.3 (also for
utf8_range) and of Abseil 20240722.1 are identical to `protobuf.txt`, `utf8_range.txt` and `abseil.txt`. odrSpiral's
notice refers to the Apache License 2.0, whose full text is `ktx-software-Apache-2.0.txt`. The FMU carries the same texts
in `documentation/licenses/` (list in `bundled/esmini/fmu/CMakeLists.txt`). When esmini is updated, check the sources its
libraries compile (`EnvironmentSimulator/Modules/*/CMakeLists.txt`) for new third-party code.

Components bundled inside a library (e.g. Zstandard and uthash in KTX-Software, wepoll in ZeroMQ) are not found by the
test; check the sources a library actually compiles when updating it.

The Linux build uses Protocol Buffers 3.21.12 without further dependencies. The Windows build takes Protocol Buffers
6.33.4 from vcpkg (`vcpkg-configuration.json`), which links Abseil and utf8_range statically; its `LICENSE` is identical
to `protobuf.txt`. Update the versions of Abseil and utf8_range when the vcpkg baseline changes (the versions are in
the Windows configure log).

Third-party code compiled into the Qt libraries (e.g. HarfBuzz, PCRE2, libpng, libjpeg-turbo) is not listed in
`third_party_components.cpp`: the build generates `QT-THIRD-PARTY-NOTICES.txt` from Qt's SBOM files of the shipped
modules (`cmake/QtThirdPartyNotices.cmake`) with each component's license and copyright, and the packages install it
with the SBOM files. The standard license texts it refers to are in `spdx/`, copied unchanged from
https://github.com/spdx/license-list-data (tag v3.27.0, folder `text`; `Apache-2.0.txt` and `CC0-1.0.txt` are copies of
the files above). The build fails if Qt's SBOM names a license without a text there.

The Windows installer ships the Microsoft Visual C++ runtime DLLs next to `vecosim.exe` (`InstallRequiredSystemLibraries`).
They are Microsoft's redistributable files under the Visual Studio license terms, which ask for no notice, so they are
not listed.

When a dependency is updated or added, update its file here and its entry in `third_party_components.cpp`.
