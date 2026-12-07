# Changelog

All user-relevant changes to Vecosim are recorded here.

## Unreleased

First public release of Vecosim (1.0.0): co-simulation and live visualization of perception sensor models based on
ASAM OSI, for Ubuntu 24.04 and Windows 10 and 11.

### Added

- **Co-simulation:** runs systems of FMI 2.0 Co-Simulation FMUs that exchange OSI messages through OSI Sensor Model
  Packaging (OSMP), stored as SSP system structure descriptions (`.ssd`). Every FMU has its own step size; producers
  run before consumers, feedback loops are broken by a one-step delay, and a run ends with the first component that
  finishes or at the end time. Pacing in real time or as fast as possible.
- **Orchestration tab:** a graphical editor for systems with a library (built-in visualizer and trace writer, bundled
  FMUs, recent FMUs), a canvas to place and connect nodes, a properties panel for step sizes, parameters and system
  settings, undo and redo, Check Configuration, and keyboard control.
- **Live runs in the GUI:** Run (F5) runs the system in a separate engine process and shows it in the Visualization tab
  with play, pause, step and stop, a pacing choice and the real-time factor. Vecosim keeps running when the engine or
  an FMU crashes, and names the failing component.
- **Several streams in one view:** the visualizer shows the ground truth of one stream and the sensor output of every
  connected stream, with the age of each stream's message.
- **Trace writer:** records any OSI stream of a system as an `.osi` trace named after the OSI trace file convention.
- **Headless runs:** `vecosim-cli run system.ssd` runs systems without a display, for example in CI pipelines, with
  console and log output and meaningful exit codes.
- **Visualization:** 3D view of OSI ground truth with OpenMATERIAL 3D / glTF models, physically based shading, sky
  lighting, shadows, rain and haze, wet roads from the water film of the lanes and road spray behind vehicles; lanes, lane boundaries, bounding boxes, coordinate systems and labels; lidar and
  radar detections and reflections as point clouds with colors by channel, shapes and sizes; detected objects; camera
  images; camera modes First person, Pan & rotate and Track object.
- **Inputs:** OSI traces (GroundTruth, SensorView, SensorData) with playback, and OSI streams received over TCP
  (ZeroMQ). Other OSI 3.x minor versions are accepted with a note.
- **Bundled models:** the esmini scenario player as an OSMP FMU, and Persival's free lidar model "Lidar 32 layer"
  (needs an NVIDIA RTX GPU; without a driver, with a driver that is too old or without a GPU, it reports which).
- **Examples:** the example systems "Two vehicles" and "Two vehicles with lidar" (Help > Open Example System) and an
  example trace (Help > Open Example Trace).
- **Errors and logs:** every message has a severity, a source and a hint how to fix it; repeated messages are counted;
  log files per session (Help > Open Log Folder).
- **Packages:** a Debian package for Ubuntu 24.04 and a Windows installer for Windows 10 (version 1903 or later) and
  11, each with all dependencies, the bundled FMUs, the examples and the license texts of all third-party components
  (Help > About Vecosim).
- **OpenMATERIAL 3D 1.1:** asset, material mapping and material files of OpenMATERIAL 3D 1.0.0 and 1.1.0 are validated
  against the schema of the version they state. Files of a newer version that Vecosim does not know are used as well:
  they are checked against the 1.1.0 schema, Vecosim reads what it needs from them, and an Info lists them. The About
  dialog lists the OpenMATERIAL 3D schemas with their license.

### Fixed

- **Clicking a node changed the system:** a plain click on a node in the Orchestration tab could move it by a few
  pixels, so that Edit offered "Undo Move" and Run asked to save changes although nothing had changed. This happened
  when the properties panel got wider for the selected node and the canvas scrolled under the mouse. Nodes now move
  only when the mouse moves.
- **GNOME Shell crashes on Ubuntu 24.04 Wayland sessions:** GNOME Shell could crash while Vecosim loaded the 3D
  scene, which ended the desktop session and logged the user out. This is a bug of GNOME 46.0 to 46.2 (mutter#3552),
  triggered when a popup such as a tooltip closes while the GPU is busy. On these GNOME versions, Vecosim now runs on
  XWayland instead of Wayland; set `QT_QPA_PLATFORM=wayland` to use Wayland anyway. The log file header now names
  the Qt platform.
- **Media buttons in dark mode on Windows:** Play, Pause, Stop and the frame steps of the playback bar and Run and
  Stop in the Orchestration toolbar were black on the dark background and looked disabled. They now use Windows' own
  icons, which follow light and dark mode.
- **Windows installer and long PATHs:** the installer now puts `vecosim-cli` on the PATH also when the PATH is longer
  than 1024 characters, which is common; it showed "PATH too long installer unable to modify PATH!" and left the PATH
  unchanged.
- **NVIDIA GPUs on Wayland:** the 3D view now works with the NVIDIA EGL driver, e.g. with PRIME render offload
  (`__NV_PRIME_RENDER_OFFLOAD=1`). Vecosim now asks for desktop OpenGL explicitly; Qt otherwise requested OpenGL ES 4.5,
  and every OpenGL context failed with `QEGLPlatformContext: Failed to create context: 3009` (EGL_BAD_MATCH).
- **Left menu with wide fonts:** with wider system fonts (e.g. DejaVu Sans), long check box and radio button texts in
  the left menu of the Visualization tab are no longer cut off: the menu is as wide as its longest text. Only names of
  any length, such as stream names and section titles, are shortened with "…" and keep their full text in the tooltip
  and the accessible name.
