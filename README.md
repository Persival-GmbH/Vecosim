<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/vecosim-logo-dark.svg">
    <img src="docs/images/vecosim-logo.svg" alt="Vecosim" width="420">
  </picture>
</p>

# Vecosim

Open-source co-simulation and visualization tool for perception sensor models based on
[ASAM OSI](https://opensimulationinterface.github.io/). Licensed under the [Mozilla Public License 2.0](LICENSE).
The user documentation is at <https://persival-gmbh.github.io/Vecosim/> (the latest release; the version menu switches
to older releases and to the unreleased `dev` version of `main`).

https://github.com/user-attachments/assets/4a4a73d6-72ce-4b36-afee-f85da6a779cb

## Installation

Vecosim supports **Ubuntu 24.04** and **Windows 10 (version 1903 or later) and 11**, each 64-bit. The user
documentation describes the installation in detail.

- **Ubuntu 24.04:** download `vecosim_<version>_amd64.deb` from the releases of this repository and install it:

  ```bash
  sudo apt install ./vecosim_<version>_amd64.deb
  ```

- **Windows:** download and run `vecosim-<version>-win64.exe`. The installer is not signed, so Windows SmartScreen may
  show "Windows protected your PC": choose "More info" and then "Run anyway". Vecosim is installed into
  `C:\Program Files\Vecosim` with a Start menu entry; the installer offers to put `vecosim-cli` on the `PATH`.

You do not need to install Qt or any other dependency. Vecosim is then in the application menu or the Start menu and
offered under "Open with" for `.osi` files; an existing default application for `.osi` is kept. Vecosim needs a
graphics driver with OpenGL 4.5. The bundled lidar model needs an NVIDIA RTX GPU with the NVIDIA driver 535 or later (Linux)
or 595 or later (Windows); no CUDA Toolkit is needed.

The Linux package includes the example trace (Help > Open Example Trace), the example systems (see
[Quick start](#quick-start-the-example-systems)), the FMUs shipped with Vecosim (esmini and the free 32-layer lidar
model, in `/usr/share/vecosim/fmus`) and the license texts of all third-party components (Help > About Vecosim, and
`/usr/share/doc/vecosim/THIRD-PARTY-NOTICES.txt`; the lidar's license is also next to its FMU). To build the packages yourself, see
[Building the installers](#building-the-installers).

### Quick start: the example systems

Help > Open Example System lists the example systems. Both play the same scenario with esmini: a car changes lanes and
passes a truck on a short road (`examples/xosc/two_vehicles.xosc`, with its road network in `examples/xodr` and the 3D
models in `examples/models`); the run ends with the scenario after about 8 s.

| Example | What it shows | Needs |
|---|---|---|
| Two vehicles | esmini's ground truth in the 3D view; a trace writer records the SensorView | any machine |
| Two vehicles with lidar | the free 32-layer lidar mounted on the car: its detections in the 3D view; a trace writer records the SensorData | an NVIDIA GPU with its driver |

Choosing one copies the example system into a temporary folder (`/tmp/vecosim-examples/<name>`), since the installation folder is read-only and a run writes its traces
next to the system file (into `output`). The copy still uses the installed FMUs, scenario and models, by absolute path. Choosing the
example again asks whether to replace the copy with a fresh one; No opens the existing copy with your changes. Then
press Run (F5) in the Orchestration toolbar. Without an NVIDIA GPU, the lidar example stops at its first step with an error that names
the GPU requirement.

Headless, copy the example folder first or let the traces go elsewhere:

```bash
vecosim-cli run /usr/share/vecosim/examples/systems/two_vehicles/two_vehicles.ssd --output-dir /tmp/two_vehicles
```

## Building on Linux

Requirements: CMake 3.22+, Ninja, GCC 11 or newer, Git LFS, protobuf (headers, library and `protoc`), GoogleTest,
and the OpenGL development headers. On Ubuntu:

```bash
sudo apt install cmake ninja-build g++ git-lfs libprotobuf-dev protobuf-compiler libgtest-dev libgmock-dev libgl-dev libegl-dev libxkbcommon-dev
```

Qt is installed with the bundled script. It uses [aqtinstall](https://github.com/miurahr/aqtinstall) to download the
official open-source binaries, so no Qt account is needed:

```bash
tools/install_qt.sh
```

The default location is `~/Qt`; CMake also finds Qt in `/opt/Qt`. For other locations, set `QT_DIR` to the Qt
directory (e.g. `~/Qt/6.12.0/gcc_64`).

Clone with submodules, then configure, build and test:

```bash
git clone --recurse-submodules <repository-url>
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

The build also builds the bundled esmini OSMP FMU from source (the submodule `lib/esmini`) into `build/fmus/esmini.fmu`,
where the library of the Orchestration tab finds it. For that, the first configure run downloads esmini's prebuilt OSI
package (OSI 3.8.0 with protobuf, about 57 MB, checked against its SHA-256) once per build folder; nothing else is
downloaded. Offline, download `osi-linux.tar.xz` (or `osi-windows.tar.xz`) of the release
[osi-v3.8.0_1](https://github.com/esmini/esmini-dependencies/releases/tag/osi-v3.8.0_1) elsewhere and pass it with
`-DVECOSIM_ESMINI_OSI_PACKAGE=<file>`. `-DVECOSIM_BUILD_ESMINI=OFF` builds without the esmini FMU and skips its tests.
The bundled lidar model (`bundled/lidar_32layer`, stored with Git LFS) is copied unchanged into
`build/fmus/lidar_32layer.fmu`, with its license next to it.

Run Vecosim with `build/src/vecosim`, optionally with a trace file, e.g. the example trace (stored with Git LFS; run
`git lfs pull` if it is only a small pointer file):

```bash
build/src/vecosim examples/trace_files/20250501T084511Z_sd_370_2112_84_example.osi
```

## Receiving OSI over TCP

Vecosim can show an OSI stream from another simulation live (File > Set TCP Connection..., or on the command line):

```bash
build/src/vecosim --tcp-connection 127.0.0.1 3456 sd pp   # <ip or host name> <port> <sd|sv|gt> <pp|cs>
```

Wire format: Vecosim connects to `tcp://<ip>:<port>`, where the sender binds a ZeroMQ socket. Every ZeroMQ message is a
single-part message with one serialized OSI message (SensorData `sd`, SensorView `sv` or GroundTruth `gt`, as chosen
in Vecosim) and no header. Only standard ZeroMQ socket types are used:

- Push/Pull (`pp`): the sender binds `ZMQ_PUSH`, Vecosim connects `ZMQ_PULL`. The sender does not wait for Vecosim; if
  messages arrive faster than Vecosim shows them, Vecosim shows the newest one and skips the others.
- Client/Server (`cs`): the sender binds `ZMQ_REP`, Vecosim connects `ZMQ_REQ` and sends the string `ready` for every
  message; the sender replies with the next OSI message, so it waits for Vecosim. Vecosim sends the next `ready` only
  after the current frame is drawn completely, with all models, textures and the sky loaded, however long that takes.
  If that does not happen within 60 s (or the window is minimized), the next frame is requested anyway.

Senders: the [OSMP network proxy FMU](https://github.com/openMSL/sl-5-3-osmp-network-proxy) forwards the OSI data of
a co-simulation, and the [standalone OSI trace file player](https://github.com/openMSL/sl-5-4-standalone-osi-trace-file-player)
sends a binary `.osi` trace with Push/Pull, e.g. for testing:

```bash
standalone_osi_trace_file_player examples/trace_files/20250501T084511Z_sd_370_2112_84_example.osi 100 127.0.0.1 3456
```

Relative model references in the stream cannot be resolved (there is no trace folder); use absolute references.

## Editing a system: the Orchestration tab

The main window has two tabs: **Orchestration** shows the open system, **Visualization** the 3D view. The File menu
handles systems (`.ssd`): New System (Ctrl+N), Open... (Ctrl+O), Open Recent, Save (Ctrl+S) and Save As...
(Ctrl+Shift+S); Open OSI Trace... moved to Ctrl+Shift+O. A system can also be dropped onto the window or given on the
command line (`vecosim system.ssd`). Opening a system does not start anything; opening a trace or a TCP connection
selects the Visualization tab. The window title shows the system's file and `*` while it has unsaved changes; New,
Open, closing the window and quitting ask to save them (Save / Discard / Cancel).

The Orchestration tab shows the system as a graph and edits it:

- **Canvas** (middle): one node per component (FMU, visualizer, trace writer, trace player) with its name, kind and step size or
  rate, and one row per OSMP port with its message type, inputs on the left and outputs on the right; connections from
  outputs to inputs; the visualizer's ground-truth input is marked "GT". Nodes are placed where the file's
  `ssd:ElementGeometry` puts them (SSP coordinates, y up, as in easySSP), scaled down uniformly when the file's nodes
  are much larger and further apart than Vecosim draws them, so that the text stays readable at Fit; components
  without geometry are laid out in columns from the sources to the visualizer and trace writers. Zoom with the mouse
  wheel, pan with the middle mouse button, select with a click or a rubber band, and show the whole system with Fit
  (key F) or 100%.
- **Editing**: drag nodes to move them; drag from a port's handle to a port of the other direction to connect them
  (while dragging, the ports the connection can end at are highlighted, the others dimmed, and the status bar says why
  a hovered port does not fit); drop a connection on the visualizer to add it as a new input, or on an input that is
  connected already to replace its connection. Delete removes the selected nodes and connections, F2 renames the
  selected node, and the context menus of nodes, ports, connections and the canvas offer the same plus "Show in
  Visualizer", "Disconnect" and, on a visualizer input, "Use as Ground-Truth Source". Edit > Undo and Redo (Ctrl+Z, and
  Ctrl+Y or Ctrl+Shift+Z as the platform has it) revert and repeat every edit; a drag is one step.
- **Adding nodes**: drag an entry of the library onto the canvas or double-click it, use the library's Add FMU...,
  or drop `.fmu` files from the file manager onto the canvas. An FMU is read at once and
  its node gets its ports; an FMU that cannot be used is added as well and shows why. A trace writer of a saved system
  records into the folder `output` next to it.
- **Properties** (right): the selected node with its FMU file, model description data, step size, problems and
  parameters (values set in the system in bold, the FMU's defaults greyed, values the FMU does not know marked); the
  visualizer's inputs with the ground-truth source; the selected connection; with nothing selected, the system's
  settings and the problems of the system itself (the summary of all problems is in the status bar). Everything is edited in place and committed with Enter or when the field loses the focus, as one undo
  step; text that does not fit (e.g. a step size of 0 or a word in a number) is shown in the error color with the
  reason as tooltip and is not committed:
  - an FMU node's name, its step size in seconds as a decimal or a fraction (e.g. `0.05` or `1/30`, empty for the FMU's
    default; the rate is shown next to it), and its parameters: filter them, edit a value with a double-click or by
    typing, switch Booleans with their check box, Reset a value to the FMU's default or choose a file or folder with
    Browse.... Whether a String parameter is a path is decided automatically: a `vc:Path` in the file, the FMU's
    path guess (names such as `xosc_path`, `config_file` or `trace_folder`, or a default that looks like a file) or a
    file chosen with Browse...; a path is entered absolute or relative to the system folder and saved relative to the
    system file with its `vc:Path`;
  - a trace writer's output folder (typed or with Browse...); a trace writer without one is an error, so a system
    with one does not run;
  - a trace player's trace file (`.osi` or `.mcap`, typed or with Browse...), the channel of an `.mcap` file with
    several OSI channels, and its step size (empty: the interval of the trace); a trace player without a trace file it
    can play is an error;
  - the visualizer's ground-truth source;
  - the system's name, start time, end time (empty: run until stopped), end type (End time or First component
    finishes) and pacing (Not set, Real time or Unlimited), all stored in the system file.
- **Recording**: "Record" in the context menu of an output port adds a trace writer connected to it, and "Record All
  Visualized Streams" on the visualizer (context menu or properties) adds one for every stream it shows that is not
  recorded yet. Record Selected Output (Ctrl+R, also in the context menus of nodes and connections) records the
  output of the selected connection, or of a selected node with exactly one output, and Record All Visualized Streams
  (Ctrl+Shift+R) records all streams of the visualizer; both shortcuts work while the Orchestration tab is shown. They are ordinary nodes of the system, so a headless run records the same.
- **Changed and missing FMUs**: when an FMU was rebuilt with other ports, its node keeps its ports and says what
  changed; Update Node (properties or context menu) takes the FMU's ports and removes the connections of removed
  ports. A node whose FMU is not found is pointed to the file with Locate FMU....
- **Keyboard**: click the canvas or move the keyboard focus to it, then Tab and Shift+Tab select the next and previous
  node (from left to right, then top to bottom, wrapping around; the node with the focus has a dashed ring), the arrow
  keys move the selected nodes by one unit and Shift+arrow keys by one grid spacing (all presses until another key
  (Tab included), a click or a focus change are one undo step), F fits the system and Escape clears the selection;
  Ctrl+Tab switches between the Orchestration and Visualization tabs. Ctrl++ (or Ctrl+=), Ctrl+- and Ctrl+0 zoom in,
  out and to 100% while the keyboard focus is anywhere in the Orchestration tab. Undo, Redo, Delete and Select All act
  on the text of a field that has the keyboard focus, as in any text field; Delete and Select All act on the canvas
  only while the properties and the library do not have the focus. The editing and recording shortcuts do nothing
  while the Visualization tab is shown. Help > Keyboard Shortcuts lists every shortcut of Vecosim; Help > Keyboard
  Shortcuts (Online), Quick Start and User Manual (F1) open the online documentation of the running version.
- **Library** (left): the built-in nodes, the FMUs shipped with Vecosim (Bundled: the esmini scenario player and the
  lidar model "Lidar 32 layer"; the tooltip names the file and what the FMU needs), the FMUs added last (Recent FMUs; while there are none, a hint)
  and Add FMU....

The bundled lidar model `lidar_32layer.fmu` (Persival's free sensor model of a generic 32-layer spinning lidar,
closed source, under its own license, see Help > About) **needs an NVIDIA GPU** with the NVIDIA driver 535 or later (CUDA 12.2) on Linux and 595 or later (CUDA 13.2) on
Windows; it uses CUDA and OptiX, and it runs on Linux (glibc 2.29 or newer, e.g. Ubuntu 20.04 and later) and on Windows. Without an NVIDIA GPU or with a driver that is too old, its first step fails with the model's error, which names the
cause (no driver, a driver too old for the model's CUDA version, or no CUDA capable GPU); Vecosim adds the hint that the
model needs an NVIDIA RTX GPU with a current driver. The lidar needs OpenMATERIAL 3D models
(`.xoma`) for the environment and for every object of the scenario, such as the example models in `examples/models`;
a scenario with other 3D models (e.g. `.osgb`) makes its first step fail with a message of the model.

Save As writes paths relative to the new file; an FMU on another drive than the system cannot be referenced and is
refused with a hint. A system file that refers to files outside its folder by absolute path (such as a copy of an
example system) keeps those paths absolute when it is saved; Save As writes all paths relative again. Content of other tools (easySSP layout, OpenMCx settings) is kept when saving.

The FMUs are read in the background without unpacking them; until then, their parameters show "Reading FMU...".
Problems of the system and of its FMUs (e.g. a missing FMU, no binary for this platform, an older OSI version, a trace
writer without connection) are marked with a badge on the node and a tooltip, summarized in the status bar ("1 error,
2 warnings") and listed by Check Configuration in the toolbar above the canvas. The canvas follows the system's light or dark mode.

## Running a system in the GUI

Run (F5, in the toolbar above the canvas; F5 works in both tabs) runs the open system's file; a system with unsaved changes asks to be
saved first ("Save changes before running?"), as only the saved file runs, so that a headless run of the file gives the
same result. Vecosim then selects the Visualization tab and
starts its engine `vecosim-cli` in a separate process, which loads, checks and initializes the system, and runs it as
soon as the first frame is drawn. A system with errors is not run; the errors are shown, and Check Configuration
lists them. `vecosim --run system.ssd` opens and runs a system at once. While the system runs, the Orchestration tab
cannot be edited, says so and offers Stop (Shift+F5). Vecosim lets the engine compute the first frame and draws it completely, with all
models, textures and the sky ("Preparing the first frame..."), and then starts the run (Pause before that withdraws
the start, and the run then waits for Play, "Ready" in the status bar). If the first frame is not drawn completely
within 60 s, e.g. because a model takes long to load, the run starts anyway with a warning. The playback bar controls
the run:

| Control | Shortcut | Live run |
|---|---|---|
| Play / Pause | Space | Runs or pauses the simulation; after the end, Play starts a new run from the start time. |
| Next frame | Right | Runs until the next frame of the ground-truth source, then pauses. |
| Stop | Shift+Space | Ends the run cleanly; the traces written so far are closed. An engine that does not stop within 5 s, e.g. because an FMU hangs, is ended and reported. |
| Previous frame, timeline | Left | Not available in a live run; the timeline shows the progress up to the end time. |
| Pacing | | Real time runs the simulation at most as fast as real time; Unlimited runs it as fast as possible. It can be changed during the run; the choice applies to the following runs of systems without a stored pacing, also of other systems, and is remembered after a restart. |

The shortcuts work while the 3D view or the playback bar has the keyboard focus, and in trace playback as well. The
time display shows the simulation time, the end time and the real-time factor. The run starts with the pacing stored
in the system (its Pacing setting); for a system without one, with the pacing chosen last in the pacing box,
else Real time. Headless runs (`vecosim-cli run`) ignore the stored pacing and run Unlimited unless `--pacing` says
otherwise. The
3D view shows the ground truth of the visualizer's ground-truth source (its `groundTruthInput`, else its first
SensorView input) and the sensor output (point clouds, detected objects) of all streams connected to the visualizer,
each sensor mounted on the host vehicle of the ground-truth source. With more than one stream, the Streams section at
the top of the left menu lists them: choose the ground-truth source, show or hide a stream (hiding the ground-truth
source hides its 3D scene, while the other streams' sensors stay on its host vehicle), and
see the age of each stream's shown message relative to the ground truth (e.g. "+40 ms" for a sensor that updates less
often). The sensor sections are grouped by stream, cameras are named "<stream>: Camera <id>", and the settings of a
stream's sensors are saved per producing component and port. Relative model references are resolved against the
folder of the ground-truth source's path parameter (its only `vc:Path`), else against the system's folder. A system
without a visualizer runs with an empty view. Each run writes new traces; those of earlier runs are kept, since every
trace's name starts with the time of its run. After the run, File > Traces of the Last Run and "Open Trace" in the status bar list the
traces it wrote and open one of them. If the engine crashes, the last frame stays visible, and an error message names
the crashing component and the engine's log file, which is written next to the GUI's log. Closing the window or
opening something else during a run asks whether to stop the simulation; Yes ends the running engine without waiting
for it, and an engine that does not stop within 5 s is ended.

The example systems run in a development build, which copies them next to the bundled FMUs into `build/examples`
(Help > Open Example System opens a copy of them, see [Quick start](#quick-start-the-example-systems)):

```bash
build/src/vecosim --run build/examples/systems/two_vehicles/two_vehicles.ssd
```

The GUI finds its engine next to itself (packages) or in the build folder. Developers can point it to another engine with the
environment variable `VECOSIM_ENGINE`, which then alone decides (an engine that does not exist there is reported, not
replaced by another one); the `PATH` is never searched:

```bash
VECOSIM_ENGINE=/path/to/other/build/src/cli/vecosim-cli build/src/vecosim --run system.ssd
```

## Running systems from the command line

`vecosim-cli` runs a co-simulation system without a GUI and without a display, e.g. in a CI pipeline. A system is an
SSP system structure description (`.ssd`) that connects OSMP FMUs (FMI 2.0 Co-Simulation), trace players, which play
recorded `.osi` or `.mcap` traces into the system, and trace writers, which record OSI streams as `.osi` traces. The package puts `vecosim-cli` on the `PATH`; in a build it is `build/src/cli/vecosim-cli` (Windows: `build\vecosim-cli.exe`).

```bash
vecosim-cli run system.ssd --end-time 10 --output-dir results
```

| Option | Meaning |
|---|---|
| `--end-time <seconds>` | End time, e.g. `10`, `2.5` or `1/3`; overrides the system's `stopTime`. A run needs an end time from the system or this option. |
| `--pacing realtime\|unlimited` | `unlimited` (default) runs as fast as possible, `realtime` never faster than real time. |
| `--output-dir <folder>` | Folder for the traces of all trace writers, instead of their own output folders. |
| `--log-file <file>` | Log file instead of the standard log folder. |
| `--quiet` / `--verbose` | Print only errors / also switch on the debug logging of the FMUs. |

Infos and warnings go to stdout, errors with a hint how to fix them to stderr, and everything to the log file
(`~/.local/state/vecosim/logs`). Ctrl+C (or SIGTERM, e.g. when a CI job is
cancelled) stops the run cleanly and closes the traces; pressing it again ends the process at once. Exit codes: `0` completed, `1` the run failed (e.g. an
FMU returned an error), `2` usage, configuration or loading error (nothing was run), `130` interrupted.

The example system `two_vehicles` runs headless in a development build; its visualizer is skipped, and the run ends
with the scenario's StopTrigger:

```bash
build/src/cli/vecosim-cli run build/examples/systems/two_vehicles/two_vehicles.ssd --output-dir /tmp/two_vehicles
build/src/vecosim /tmp/two_vehicles/*_sv_*.osi
```

The test system `tests/data/systems/dummy_sensor` connects the OSMP example FMUs OSMPDummySource and OSMPDummySensor
to a trace writer and to a visualizer (used by the GUI only); it is never installed. The FMUs are built with the tests, and only with a static protobuf built with `-fPIC` (the build
says so otherwise); the build copies the system with its FMUs to `build/tests/cli/dummy_sensor`:

```bash
build/src/cli/vecosim-cli run build/tests/cli/dummy_sensor/dummy_sensor.ssd --end-time 2 --output-dir /tmp/dummy
```

The end-to-end tests (`tests/e2e`) run esmini with the example scenario and compare the traces with reference
traces in `tests/data/e2e` (Git LFS); after an intended change of esmini's output, regenerate them with
`tools/update_reference_traces.sh` and review their sizes in the pull request.

## Building on Windows

Requirements: Windows 10 (version 1903 or later) or 11, 64-bit, [Visual Studio 2022](https://visualstudio.microsoft.com/) or newer with the
"Desktop development with C++" workload (MSVC, CMake and Ninja are included), Git with Git LFS,
[7-Zip](https://www.7-zip.org) (for the Qt installer; recent Windows 11 versions can use their built-in `tar` instead) and
[vcpkg](https://github.com/microsoft/vcpkg), which builds protobuf and GoogleTest as listed in
`vcpkg.json`:

```powershell
git clone https://github.com/microsoft/vcpkg $env:USERPROFILE\vcpkg
& $env:USERPROFILE\vcpkg\bootstrap-vcpkg.bat
setx VCPKG_ROOT $env:USERPROFILE\vcpkg
```

Qt is installed with the bundled script, the counterpart of `tools/install_qt.sh`. It downloads the official
open-source binaries from the public Qt repository and checks their checksums, so no Qt account is needed:

```powershell
powershell -ExecutionPolicy Bypass -File tools\install_qt.ps1
```

The default location is `%USERPROFILE%\Qt`; CMake also finds Qt in `C:\Qt`. For other locations, set `QT_DIR` to the
Qt directory (e.g. `C:\Qt\6.12.0\msvc2022_64`).

Open a new "Developer PowerShell for VS" (64-bit: "x64 Native Tools", or `Enter-VsDevShell` with `-DevCmdArguments
-arch=x64`), clone with submodules, then configure, build and test with the Windows presets. The first configure run
builds protobuf and GoogleTest with vcpkg, which takes a while:

```powershell
git clone --recurse-submodules <repository-url>
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --preset windows-debug
build\vecosim.exe examples\trace_files\20250501T084511Z_sd_370_2112_84_example.osi
```

The build copies the Qt libraries next to `vecosim.exe` (with `windeployqt`), so Qt does not have to be on `PATH`.
As on Linux, the build builds the bundled esmini FMU (`build\fmus\esmini.fmu`, see above; `-DVECOSIM_BUILD_ESMINI=OFF`
to skip it).

Use the standalone vcpkg from above, not the one bundled with Visual Studio, which may not support your Visual Studio
version yet. The developer shell sets `VCPKG_ROOT` to the bundled one, so set it again before the first configure run
(`$env:VCPKG_ROOT = "$env:USERPROFILE\vcpkg"`). CMake keeps the toolchain and compiler of the first configure run: if
it picked the wrong vcpkg or a 32-bit compiler, delete the `build` folder and configure again.

The render smoke test is skipped on Windows (it needs `xvfb-run`), and the `sanitize` preset is Linux-only.

## Building the installers

The installer packages are not created by the normal build. They have their own CMake preset, `package` on Linux and
`windows-package` on Windows, followed by CPack, which creates the package from the installed files. The preset
builds a release without tests and turns on `VECOSIM_PACKAGE`: Qt's libraries and plugins are deployed next to Vecosim,
and on Linux protobuf is linked statically and the install prefix is `/usr`. The package's version is the project
version in `CMakeLists.txt` (`project(Vecosim VERSION ...)`).

### Debian package (Ubuntu)

Build on Ubuntu 24.04: a package built on a newer release does not install on 24.04, and 22.04 is not supported yet
(it needs Qt built from source). Besides the requirements of [Building on Linux](#building-on-linux), you need the
static protobuf library (`libprotobuf.a`) and `dpkg-dev`, whose `dpkg-shlibdeps` finds the system packages the
`.deb` depends on:

```bash
sudo apt install dpkg-dev
cmake --preset package
cmake --build --preset package
cpack --preset package
```

The package is `build-package/vecosim_<version>_amd64.deb` (a plain `cpack` in `build-package` creates the same). It
ships the bundled FMUs in `/usr/share/vecosim/fmus` (the lidar needs Git LFS: `git lfs pull`) and the example systems.
Check its contents without installing it, then test it in a clean container instead of installing it on your system;
the script installs it, checks the files, runs a copy of the example system `two_vehicles` headless and renders the
example trace off-screen:

```bash
tools/check_deb_contents.sh build-package/vecosim_1.0.0_amd64.deb
docker run --rm -v "$PWD:/work" ubuntu:24.04 /work/tools/test_deb_package.sh /work/build-package/vecosim_1.0.0_amd64.deb
```

### Windows installer

Besides the requirements of [Building on Windows](#building-on-windows), you need [NSIS](https://nsis.sourceforge.io)
3.06 or later with its **large strings build**: a standard NSIS build holds at most 1024 characters per string, and its
installer cannot add `vecosim-cli` to a longer `PATH` ("PATH too long installer unable to modify PATH!"), which is
common. Before 3.06, the uninstaller could remove another application's default for `.osi` or `.ssd` files.
Configuring the package checks both and stops otherwise. Install NSIS (e.g. `winget install NSIS.NSIS`), then unpack
the matching `nsis-<version>-strlen_8192.zip` from
[SourceForge](https://sourceforge.net/projects/nsis/files/NSIS%203/) over the installation folder (administrator
rights). Without administrator rights, unpack the portable `nsis-<version>.zip` and the large strings files over it into
a folder of your own, and put that folder first on `PATH`, as CI does (`.github/workflows/package.yml`):

```powershell
Expand-Archive nsis-3.12.zip C:\Tools                                        # C:\Tools\nsis-3.12
Expand-Archive nsis-3.12-strlen_8192.zip C:\Tools\nsis-3.12 -Force
$env:Path = "C:\Tools\nsis-3.12;$env:Path"
makensis /HDRINFO | Select-String "NSIS_MAX_STRLEN=8192"                      # must be found
```

The build uses the first `makensis` on `PATH`, else the one in `Program Files (x86)\NSIS`. In a "Developer PowerShell
for VS" (64-bit):

```powershell
cmake --preset windows-package
cmake --build --preset windows-package
cpack --preset windows-package
```

The installer is `build-package\vecosim-<version>-win64.exe`. It installs into `Program Files\Vecosim`; `/S` installs
silently, and the uninstaller is in the installation folder.

### Releases

CI builds and tests both packages in `.github/workflows/package.yml` when a version tag is pushed, on a manual run
(Actions > Packages > Run workflow; GitHub offers this only once the workflow is on the default branch, `main`) and
for pull requests that change the packaging. For a release, set the version in `CMakeLists.txt`, merge it, and push a matching tag, e.g.
`git tag v1.0.0 && git push origin v1.0.0`. The tag must match the project version, otherwise the workflow stops. CI
then creates a draft GitHub release with both packages and the release notes, which you review and publish, and
`.github/workflows/docs.yml` publishes the documentation of the tag `vX.Y.Z` as version `X.Y`
(see [documentation versions](docs/developer/documentation-versions.md)).

## Contributing

Contributions are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md) for the workflow and the sign-off every commit needs,
and [AGENTS.md](AGENTS.md) for the development conventions, which apply to humans and AI coding agents alike. What the
automated tests cannot cover (real keyboards, the file manager, drives and the engine process) is checked by hand with
the [manual test checklist](docs/developer/manual-test-checklist.md) before a release. Security vulnerabilities are reported
privately, see [SECURITY.md](SECURITY.md).
