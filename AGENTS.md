<!--
SPDX-FileCopyrightText: 2026 Persival GmbH
SPDX-License-Identifier: MPL-2.0
-->

# Vecosim: development guide

This guide is for everyone who works on Vecosim's code, human or AI coding agent. The contribution workflow (feature
branches, pull requests, sign-off) is in [CONTRIBUTING.md](CONTRIBUTING.md); the user documentation is in `docs/` and
at <https://persival-gmbh.github.io/Vecosim/>. Where these project rules conflict with generic or global agent rules
(e.g. fixed coverage thresholds or "always immutable" style rules), follow this file.

## Project overview

Vecosim is an open-source (MPL-2.0) C++17 desktop tool for co-simulation and visualization of perception sensor models
based on [ASAM OSI](https://opensimulationinterface.github.io/). It combines:

- a lightweight **FMI 2.0 co-simulation master** for OSMP FMUs (OSI Sensor Model Packaging),
- **esmini** packaged as an FMU, emitting OSI SensorView,
- **sensor model FMUs** consuming SensorView and producing SensorData,
- a **visualization engine** (OpenGL 4.5 Core, physically based shading, glTF / OpenMATERIAL 3D assets),
- a **node-graph orchestration editor** that stores systems as SSP system structure descriptions (`.ssd`),
- a **TCP input** (ZeroMQ) for OSI streams from external simulators,
- a **headless runner**, `vecosim-cli`, which is also the GUI's engine process.

Vecosim is released for Ubuntu 24.04 (Debian package, GCC) and Windows 10/11 (installer, MSVC). Keep the code portable
and isolate platform-specific code.

## Architecture

| Path | Purpose |
|---|---|
| `src/about/` | Third-party components with version, license, purpose and license text (shown in Help > About; texts in `licenses/`), the Qt source archive address, and the bundled sensor models with their own licenses; the addresses of the online documentation of the running version and of the issue tracker for the Help menu (`online_help`; the release state comes from `cmake/VecosimReleaseBuild.cmake`) |
| `src/report/` | The common error mechanism: `Reporter` with deduplication of repeated reports, sinks, the log file location and rotation, the session log shared by GUI and CLI, engine logs named after the GUI's session log |
| `src/osi/` | OSI data layer: message types and their trace file abbreviations, trace reader, trace writer (`*_incomplete_*` name until closed cleanly), trace file names with the format `.osi` or `.mcap`, the MCAP reader for multi channel traces (`mcap_file`, which also reads files without summary or cut off by a crash; decompression is passed in, see `src/compression/`), random access to one channel of a multi channel trace (`mcap_trace_reader`), the uncompressed multi channel trace writer (`mcap_trace_writer`, one chunk per message, so a crashed recording stays readable), normalization into SensorData on the heap or into a thread-safe pool of arena blocks (`message_arena_pool`), the OSI version check |
| `src/fmi/` | FMUs without Qt, in two libraries. `vecosim_fmu_description` (no binary loading, so the GUI may link it): the FMU archive with its guards (`fmu_zip`), unpacking, `modelDescription.xml` parsing (FMI 2.0; FMI 3.0 recognized and rejected), OSMP port detection (`osmp_ports`), checks before loading (`fmu_checks`), the interface read straight from the ZIP for the editor (`fmu_interface`), and what Vecosim knows about particular FMUs such as esmini and the bundled lidar (`known_fmus`). `vecosim_fmi` (engine only): loading binaries (`shared_library`), the FMI-version-independent `Fmu` with its FMI 2.0 implementation `Fmi2Fmu`, the FMI logger, the OSMP data exchange (`osmp_exchange`) and the sensor view configuration handshake (`osmp_configuration`) |
| `src/cosim/` | Co-simulation scheduler without Qt or FMI, library `vecosim_cosim`: exact rational times (`rational`), the system model and run settings, the execution plan (base clock, topological order and its levels, cycle breaking), the `Node` interface, shared immutable messages (`osi_buffer`), the master loop (`simulation`) with the sequential and the parallel execution mode, the worker thread that makes every call of one node in the parallel mode (`worker_thread`), run control (pause, resume, step, stop, pacing; `run_control`) and pacing against an injectable clock (`pacer`, `clock`) |
| `src/ssp/` | SSD files without Qt, library `vecosim_ssp`: the lossless document of the supported SSD subset, which keeps other tools' content (`ssd_document`), reading with OSMP connector grouping (`ssd_reader`), validation, stable writing (`ssd_writer`), path logic relative to the SSD (`ssd_paths`), the model base folder of a live stream (`model_directory`) and the conversion to and from `cosim::SystemModel` (`ssd_system`) |
| `src/editor/` | Orchestration editor model without Qt, library `vecosim_editor`: the FMU interface cache with its own worker thread, the interfaces of the built-in nodes, canvas layout and positions (`system_layout`), the view model of nodes and ports (`system_view`), parameter rows (`parameter_table`), text input rules (`property_values`), problems (`system_problems`), the edits as pure functions `SsdDocument -> SsdDocument` (`system_edits`), interface-aware checks (`system_checks`), the undo history (`edit_history`), the facade `SystemEditor`, and the writable copies of the example systems (`example_copy`). Links `vecosim_fmu_description`, never `vecosim_fmi` or `vecosim_engine` |
| `src/compression/` | Decompression of MCAP chunks (zstd, lz4), kept out of `vecosim_core`. Two libraries from the same source: `vecosim_mcap_decompression` for the engine with `lib/zstd`, and `vecosim_gui_mcap_decompression` for the GUI with the zstd that KTX-Software already compiles into it, since two copies of zstd in one executable would clash |
| `src/engine/` | Co-simulation engine without Qt, library `vecosim_engine`: the FMU node (`fmu_node`), the trace player node that plays `.osi` and `.mcap` traces (`trace_player_node`, `trace_source`), the trace writer node, the visualizer node that forwards its inputs to the GUI (`visualizer_node`), `SystemRunner` (unpacks, checks, runs and shuts down a system), the crash handler and the run temporary folders |
| `src/net/` | TCP input without Qt: `OsiStreamReceiver` on its own thread, ZeroMQ sockets behind `MessageSocket` (mocked in tests), the engine link's sockets (`EngineSocket`), connection settings, and decoding of received messages (`osi_decoding`) |
| `src/link/` | The link between GUI and engine process without Qt, library `vecosim_link`: the protocol `engine_link.proto` (generated at build time) with its codec, the session token, the run state machine, the live controls state, the GUI's end of the control channel (`engine_link_client`) and of the data channel (`engine_stream_receiver`: decoding on worker threads, in-order apply, lossless backpressure), and the engine crash report. Protocol: `docs/developer/engine-link.md` |
| `src/data/` | Multi-stream data model: streams, the ground-truth source, live frames and the frame set to draw with the ages of the other streams |
| `src/playback/` | Timeline and playback state, pure logic without timers |
| `src/scene/` | Scene math without OpenGL: camera and camera modes (`camera_manager`), scene bounds, scene colors |
| `src/texture/` | Texture data without OpenGL: decoded images expanded to RGBA (`rgba_image`), box-filtered mipmap chains and BC1/BC3 block compression with stb_dxt (`block_compression`), done on the asset workers so the driver does not compress on the rendering thread |
| `src/weather/` | Weather model without OpenGL: OSI environmental conditions to rain and haze parameters, the lanes' water film to wet roads with puddles (`road_wetness`), and the road spray of vehicles (`road_spray`) |
| `src/assets/` | 3D assets without Qt or OpenGL: OpenMATERIAL 3D files with schema validation, material registry, model reference resolution, glTF loading, base polygon extrusion, `AssetLoader` worker pool with cache |
| `src/render/` | OpenGL 4.5 renderer without Qt (via glad): GL wrappers, GPU models, forward PBR pass, false color modes, sky lighting, cascaded shadows, transparency (WBOIT), instancing and frustum culling, weather effects (haze, rain, road spray, and the top-down road wetness map the forward shader samples, `road_wetness_map`), point clouds, `SceneRenderer` |
| `src/platform/` | Platform helpers: the runtime asset folder, the example trace and example systems, the engine executable (never from the `PATH`), the engine's GPU environment, the bundled FMUs, the GUI's Qt platform (XWayland on GNOME 46.0 to 46.2 Wayland sessions, `display_platform`) |
| `src/visualization/` | The 3D scene from ground truth (`scene_composer`), the wet lane surfaces and the vehicles that throw up spray (`road_surfaces`), sensor point clouds placed on the host vehicle (`sensor_point_clouds`), point cloud styles, camera image decoding, render options, and the bridge to the 3D view (`scene_view_renderer`, which hides glad from Qt) |
| `src/gui/` | Qt layer: main window with the tabs Orchestration and Visualization and the system files; the Orchestration tab (`orchestration_tab`, `orchestration_actions`, the canvas `system_scene` / `system_canvas_view` / `canvas_items`, `properties_panel`, `parameter_table_view`, `library_panel`, `problems_dialog`); the Visualization tab (3D view, left menu built with `sidebar_form`, sensor, camera and stream sections, playback bar); live runs (`live_session`, `engine_process`); trace and TCP sessions; settings, About, keyboard shortcuts, example systems; the design tokens (`design_tokens`, the only hard-coded colors) |
| `src/shaders/` | GLSL shaders, embedded into the binary at build time (`cmake/EmbeddedResource.cmake`) |
| `src/app/` | The `vecosim` executable: command line and logging setup |
| `src/cli/` | `vecosim-cli` without Qt: the command line parser, console sink, Ctrl+C handling, the headless `run` command (exit codes 0/1/2/130) and the `serve` command that is the GUI's engine process (`engine_server`) |
| `bundled/esmini/` | The bundled esmini OSMP FMU, built from the `lib/esmini` submodule when `VECOSIM_BUILD_ESMINI` is on (default): esmini's prebuilt OSI package pinned by SHA-256, esmini's static libraries and the FMU as ExternalProjects, staged as `<build>/fmus/esmini.fmu`. The versions in its `CMakeLists.txt` must match the submodule (checked at configure time) and the About dialog |
| `bundled/lidar_32layer/` | Persival's free, closed-source lidar model `lidar_32layer.fmu` (OSI 3.8, Linux and Windows, needs an NVIDIA RTX GPU) with its own license, stored unchanged in Git LFS; never rebuild or edit it. Copied into `<build>/fmus` and installed with the packages |
| `examples/` | What the package ships as examples: the example trace, 3D models, the scenario `xosc/two_vehicles.xosc` with its catalog and road network, and the example systems `systems/two_vehicles` and `systems/two_vehicles_with_lidar`. Test fixtures never go here |
| `docs/` | The user documentation (Antora, AsciiDoc, in `docs/modules`), published by `.github/workflows/docs.yml` with one version per release (`docs/extensions/release-versions.js`); the developer documents in `docs/developer` (the engine link protocol, the manual test checklist, the documentation versions and their URLs), which are not published; the logos of the README in `docs/images` |

`src/about`, `src/report`, `src/osi`, `src/data`, `src/playback`, `src/scene`, `src/platform`, `src/texture` and `src/weather`
form the `vecosim_core` library. No library except `vecosim_gui` may depend on Qt. `vecosim_gui` links `vecosim_link`,
`vecosim_ssp`, `vecosim_editor` and `vecosim_fmu_description`, but never `vecosim_fmi` or `vecosim_engine`: every FMU
runs in the engine process (checked at configure time in `tests/editor/CMakeLists.txt`). The target `vecosim` depends
on `vecosim-cli`, so building the GUI builds its engine.

Design rules:

- **OpenGL:** all OpenGL calls go through glad (`lib/glad`, 4.5 Core), never through Qt's function wrappers. glad's
  header must not meet Qt's OpenGL headers in one translation unit; Qt widgets talk to OpenGL code only through
  headers that hide it (pimpl), like `visualization/scene_view_renderer.h`.
- **Framebuffer:** the 3D view is a `QOpenGLWidget`, whose target is not framebuffer 0. Rendering code never binds
  framebuffer 0; it draws into the framebuffer passed in by the caller (`defaultFramebufferObject()`).
- **Coordinates:** the scene uses the OSI world frame (x forward, y left, z up). glTF models (y up) are converted with
  `GltfToOsiMatrix()`; assets have their origin on the ground, so they are lowered by half the object height.
- **Two processes:** the GUI (`vecosim`) starts and controls the engine (`vecosim-cli serve`), which is also the
  headless runner. All FMUs run inside the engine process and exchange OSI data by pointer (OSMP). The engine forwards
  data for visualization as serialized OSI buffers over ZeroMQ on `127.0.0.1`; control and status messages go both
  ways.
- **The GUI must survive engine crashes:** never assume the engine is alive; keep received frames.
- **Threading:** receiving data and rendering run on separate threads in the GUI. Each FMU instance is always called
  from the same thread during its whole lifecycle, since GPU-based FMUs bind graphics contexts to a thread: the
  engine thread in the sequential execution mode, a worker thread of its own in the parallel mode (`cosim::WorkerThread`).
  Engine code that FMU calls reach must be thread-safe or per thread, like the crash context (`CrashScope`).
- **OSI normalization:** GroundTruth ⊂ SensorView ⊂ SensorData; everything is handled as SensorData. Only OSI 3.x;
  other 3.x minor versions must not crash.
- **One error mechanism** for engine, data layer, visualization and UI: every report has a severity (Info, Warning,
  Error), a source (node, file or stream) and a message with a hint how to fix it. Repeated identical messages are
  reported once with a counter. Do not add ad-hoc error paths (bare `std::cerr`, `qWarning()` only, silent returns).
- **No telemetry:** never add code that collects or transmits usage data.

## Build

Setup and full instructions: [README.md](README.md). Qt is installed with `tools/install_qt.sh` (aqtinstall, no Qt
account); CMake finds it in `~/Qt` or `/opt/Qt`, otherwise set `QT_DIR`.

```bash
cmake --preset debug                 # also: release, sanitize (ASan + UBSan)
cmake --build --preset debug
ctest --preset debug
tools/check_style.sh build           # clang-format + clang-tidy on our own sources
tools/check_style.sh --base origin/main build   # clang-tidy only where a branch changes something, as CI does for pull requests
```

- Third-party libraries are git submodules under `lib/` (`osi-cpp`, `glm`, `tinygltf`, `json`,
  `json-schema-validator`, `earcut`, `stb`, `KTX-Software`, `libzmq`, `cppzmq`, `miniz`, `pugixml`, `zstd`, `lz4`, `esmini`), except the
  generated OpenGL loader `lib/glad` and the official FMI headers `lib/fmi` (vendored; see their READMEs); clone with
  `--recurse-submodules`. esmini is a commit of its `dev` branch after 3.12.1. Versions, licenses and purposes are
  listed in the `CMakeLists.txt` files of `src`, `src/assets`, `src/render`, `src/net`, `src/fmi`, `src/engine` and `bundled/esmini`.
  esmini is never linked into Vecosim's executables; it only goes into the bundled FMU, but is listed in the About
  dialog and `licenses/` with everything compiled into the FMU, because the FMU is shipped.
- Test FMUs are built only with `BUILD_TESTING` in `tests/fmus`: the Modelica Reference FMUs (submodule
  `tests/third_party/Reference-FMUs`), the OSMP example FMUs OSMPDummySource and OSMPDummySensor (submodule
  `tests/third_party/osi-sensor-model-packaging`), and Vecosim's own test FMU `tests/fmus/vecosim_test_fmu.cpp` with
  its OSMP variants `TestSource`, `TestSensor`, `TestTraffic` and `TestLoopSource` (parameters `error_at`, `fatal_at`,
  `crash_at`, `hang_at`, `finish_at`, ...), which encode their OSI messages by hand and need no protobuf.
- Protobuf is linked statically on Linux by default (`Protobuf_USE_STATIC_LIBS`). Never give executables
  `ENABLE_EXPORTS` / `-rdynamic`: OSMP FMUs carry their own static copies of OSI and protobuf, and an executable that
  exports protobuf symbols makes the second copy of OSI abort the process ("File already exists in database"). The
  OSMP example FMUs need a static protobuf built with `-fPIC` (checked at configure time).
- Binary data (`*.osi`, `*.mcap`, `*.bin`, `*.png`, `*.jpg`, `*.glb`, `*.ktx2`, `*.fmu`) is stored with Git LFS.
- CMake targets: `vecosim_core`, `vecosim_net`, `vecosim_fmu_description`, `vecosim_fmi`, `vecosim_cosim`,
  `vecosim_ssp`, `vecosim_editor`, `vecosim_link`, `vecosim_mcap_decompression`, `vecosim_gui_mcap_decompression`, `vecosim_engine`, `vecosim_cli`, `vecosim_assets`,
  `vecosim_render`, `vecosim_visualization` (no Qt), `vecosim_gui` (Qt layer), `vecosim` (application), `vecosim-cli`
  (headless runner and engine), `vecosim_bundled_esmini`, `vecosim_bundled_lidar`; tests are registered with CTest via
  `vecosim_add_gtest` / `vecosim_add_qtest` in `tests/CMakeLists.txt`. GUI tests run with `QT_QPA_PLATFORM=offscreen`.
- Packages: install rules in `cmake/VecosimInstall.cmake` (the layout must match the asset and example lookup in
  `src/platform`), CPack settings in `cmake/VecosimPackaging.cmake`, Linux desktop files in `packaging/linux`. Build
  with the preset `package` and `cpack --preset package`; `tools/check_deb_contents.sh` checks the `.deb`, and
  `tools/test_deb_package.sh` tests it in a clean Ubuntu 24.04 container. CI builds it in
  `.github/workflows/package.yml` (version tags, manual runs, and pull requests that change the packaging).
- CI (`.github/workflows/ci.yml`) builds with GCC 11 on Ubuntu 24.04 (debug and sanitize presets) and with MSVC on
  Windows, and checks formatting and static analysis; `.github/workflows/dco.yml` checks the sign-offs.
- Language standard **C++17**; it must build with **GCC 11**. Do not use C++20 features or newer compiler extensions.
- Narrow strings are UTF-8 on every platform: on Windows, Vecosim's executables and the test executables run with UTF-8
  as their ANSI code page (`packaging/windows/utf8.manifest`), which the FMUs inside the engine rely on. Call
  `vecosim_use_utf8_code_page(<target>)` for every new executable; `vecosim_add_gtest` and `vecosim_add_qtest` do.
- Edit GLSL sources, never generated shader headers.

## Qt and third-party dependencies

- **Qt 6 Widgets, 6.12 LTS** (pinned as `VECOSIM_QT_VERSION` in `CMakeLists.txt`, `tools/install_qt.sh` and
  `tools/install_qt.ps1`), linked dynamically, **LGPLv3 modules only** (Core, Gui, Widgets, OpenGL, Network, Test, …).
  Never use GPL-only Qt modules (Qt Charts, Qt Data Visualization) or GPL libraries.
- **Native look:** no style sheets or custom styles on standard Qt widgets. Custom-drawn areas (node-graph canvas, 3D
  overlays) take colors only from the system palette and the design tokens (`src/gui/design_tokens.h`); no hard-coded
  colors elsewhere. Support light and dark mode.
- Use native file and message dialogs and platform conventions for menus, button order and shortcuts.
- **Lightweight:** every new third-party dependency needs its version, license and purpose listed, and a justification
  in the pull request. Prefer an existing standard over custom formats. When adding a third-party library, add its
  include prefix to the third-party category in `.clang-format`, and list it with its license text in
  `src/about/third_party_components.cpp` and `licenses/` (shown in the About dialog).

## C++ guidelines

- Modern C++ per the C++ Core Guidelines: RAII, value semantics, explicit ownership and lifetimes; no manual
  `new`/`delete` outside Qt's parent-child ownership. A `QObject` either has a parent or is held by a smart pointer,
  never both.
- Consistent error handling through the common error mechanism, with clear contracts.
- Correctness first; optimize only with measurements.
- Prefer composition and clear interfaces over deep inheritance. Keep public headers lean.
- **Doxygen comments on all public APIs** (a convention; not checked in CI).
- Comments explain why, in plain words; they must be understandable without any external document.

## Naming conventions

**Files** are `snake_case`:

| Kind | Pattern | Example |
|---|---|---|
| C++ source / header | `<name>.cpp`, `<name>.h` | `osi_client.cpp`, `osi_client.h` |
| Unit test | `<name>_test.cpp`, mirroring `src/` under `tests/` | `tests/osi/osi_client_test.cpp` |
| GLSL shader stage | `<name>.vs.glsl`, `.fs.glsl`, `.gs.glsl` | `composite.fs.glsl` |
| GLSL shared include | `<name>.glsl` | `gamma_correction.glsl` |

**Identifiers** are enforced by `readability-identifier-naming` in [.clang-tidy](.clang-tidy):

| Kind | Style | Example |
|---|---|---|
| Classes, structs, enums, type aliases, template type parameters | `CamelCase` | `SensorDataCache` |
| Functions and methods (incl. Qt slots and signals declared in Vecosim) | `CamelCase` | `ReleaseMessage()` |
| Variables, parameters, public members, namespaces | `lower_case` | `frame_count`, `namespace vecosim` |
| Private and protected members | `lower_case_` | `message_queue_` |
| `constexpr` variables, global and static constants, enum constants | `kCamelCase` | `kMaxQueueSize`, `kWarning` |

Overrides of Qt virtual methods keep Qt's names (`paintEvent`, `sizeHint`).

## Formatting and static analysis

Both configs are in the repository root and apply to **every added or modified file**:

- **clang-format** ([.clang-format](.clang-format)): Google-based, 4-space indent, 180-column limit, left pointer
  alignment. Includes are grouped: related header, standard library, Qt, third-party, project headers. Run
  `clang-format -i <file>`.
- **clang-tidy** ([.clang-tidy](.clang-tidy)): `readability`, `cppcoreguidelines`, `misc`, `bugprone`, `modernize`,
  `clang-analyzer` and `performance` checks plus the naming rules above. Run `clang-tidy <file> -p build/`. No new
  warnings; suppress only with a `// NOLINT(<check>)` comment that explains why.
- `.clang-tidy` is YAML: never run clang-format on it, which silently breaks the config.

## File headers

Every source file, including GLSL shaders, CMake files, scripts and tool configs, starts with SPDX headers:

```c++
// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0
```

Use `#` instead of `//` for CMake, YAML and shell/Python scripts, `<!-- -->` for Markdown and `//` for AsciiDoc.

## Testing policy

Unit tests are **mandatory** for all added or changed code, using GoogleTest and GoogleMock.

| Layer | Test requirement |
|---|---|
| Pure logic (OSI parsing, math, data structures, state machines, scheduler) | **Always** unit-tested, no exceptions. |
| I/O layers (trace files, ZeroMQ, FMU loading) | Unit-test the logic; mock the file, network and FMU layers. |
| GUI (Qt Widgets) | Extract logic into testable seams; widgets and interactions with **Qt Test**. |
| OpenGL rendering | Extract and unit-test the non-GL logic (matrices, object state). Render paths are covered by the render smoke tests, which run on Mesa llvmpipe in CI. |
| GLSL shaders | Validated visually and by the render smoke tests; no shader unit tests required. |

When in doubt, ask: *"Can I extract the logic from the GL/GUI call and test it in isolation?"* If yes, do it. If code
is genuinely inseparable from a display context, say so in the pull request.

- **Coverage:** no fixed threshold and no gate in CI; new and changed code comes with tests. Coverage can be measured
  locally with `VECOSIM_COVERAGE`. This replaces any generic "80% coverage" rule.
- What automated tests cannot cover (real keyboards, the file manager, drives, the engine process) is in the manual
  test checklist `docs/developer/manual-test-checklist.md`; extend it with features that need it.
- Tests must be deterministic and fast; large test data (traces, assets, reference images) goes into Git LFS.
- The test suite also runs under AddressSanitizer and UndefinedBehaviorSanitizer. Take sanitizer findings seriously,
  especially around OSMP pointer passing.
- For changes to the render path, run the render smoke tests (`ctest --preset debug -R smoke_test`: the trace one and
  the two-stream one with synthetic messages, `tests/smoke/two_stream_smoke.cpp`, and the road effects one,
  `tests/smoke/road_effects_smoke.cpp`, which wets the example trace's lanes and speeds up its vehicles; needs
  `xvfb-run` and the example trace from Git LFS). They catch silent failures such as a NaN in the view matrix, where
  nothing is rasterized, no OpenGL call fails and nothing is logged. Run by hand with an output folder as third
  argument, the road effects test saves a screenshot of every water film and speed it draws.
- Test helpers live in `tests/support/` (e.g. `engine_link_test_client.h`, a Qt-free client that plays the GUI on the
  engine link). The end-to-end tests (`tests/e2e`) run esmini with the example scenario against reference traces in
  `tests/data/e2e` (regenerated with `tools/update_reference_traces.sh`) and run the example systems (the lidar
  example only with an NVIDIA GPU). The GUI's live runs are tested with the real `vecosim-cli` and the test FMUs in
  `tests/gui/live_session_test.cpp`; the Orchestration tab in `tests/gui/orchestration_tab_test.cpp` with the
  synthetic fixture `tests/data/ssp/canvas/three_nodes.ssd`. Never copy users' SSDs or FMUs into the repository.
- Tests use `tests/.clang-tidy`, which only disables `bugprone-unchecked-optional-access` (it does not understand
  GoogleTest's `ASSERT_TRUE(optional)`).

## Git and pull requests

- `main` is the only long-lived branch. All work happens on feature branches and goes into `main` by pull request;
  CI must pass before a merge.
- Commit messages: `<type>: <description>` (feat, fix, refactor, docs, test, chore, perf, ci).
- Every commit needs a Developer Certificate of Origin sign-off (`git commit -s`); see [CONTRIBUTING.md](CONTRIBUTING.md).
- Before opening a pull request with non-trivial C++ changes, run clang-format, clang-tidy and the tests, then review
  the change against this file (C++17 / GCC 11, Qt licensing, error mechanism, naming).

## Language

American English for code, comments and documentation.
