# Manual test checklist

Manual review checklist for what the automated tests cannot cover: real keyboards and mice, the platform's
file manager, native dialogs, drives and process handling on each operating system. Run it before a release (and once
for each phase that changes the covered features) on **Ubuntu** (24.04, X11 or Wayland) and on **Windows**
(10 or 11), with an installed package where possible, otherwise with a release build. Tick a column per platform and
write down the Vecosim version, the date and any finding next to the item.

Material:

- The test FMUs of a development build (`build/tests/fmus/fmus`: `TestSource.fmu` with the parameters `hang_at` and
  `crash_at`, `TestSensor.fmu`) and the test system `build/tests/cli/dummy_sensor` with its FMUs. Copy them
  into a working folder; never edit the files in the build tree.
- An installed package (for section 4); with a development build, the example systems come from `build/examples`.
- A folder whose name has non-ASCII characters, e.g. `Prüfstand Ä/系统`, for the UTF-8 items.
- On Windows a second drive (or a USB stick) for the drive letter items.

Vecosim version: ________ Tester: ________ Date: ________

## 1. Orchestration editor

| # | Check | Expected | Linux | Windows |
|---|---|---|---|---|
| 1.1 | File > New System, drag `TestSource.fmu` and `TestSensor.fmu` from the **file manager** (Nautilus, Windows Explorer) onto the canvas | Two nodes at the drop point with their ports; the library lists them under Recent FMUs | [ ] | [ ] |
| 1.2 | Drag a `.ssd` file from the file manager onto the window | The system opens in the Orchestration tab (after asking to save the modified one) | [ ] | [ ] |
| 1.3 | Drag a library entry and double-click another; use the library's Add FMU... | Nodes are added; a second visualizer is refused with a message in the status bar; the toolbar above the canvas has Run, Stop, Check Configuration, Fit and 100% only | [ ] | [ ] |
| 1.4 | Connect TestSource -> TestSensor -> Visualizer by dragging between ports; try SensorData into a SensorView input | Compatible ports are highlighted while dragging; the refused drop says why in the status bar | [ ] | [ ] |
| 1.5 | Move nodes with the mouse, rename one with F2, delete a connection with Delete, then Undo (Ctrl+Z) and Redo with the shortcut the Edit menu shows (Windows: Ctrl+Y) | Every edit is one undo step; the Undo menu entry names it | [ ] | [ ] |
| 1.6 | Edit a step size (`1/30`), a parameter, the system's end time and pacing in the properties; type invalid text (`0`, `abc`) | Committed with Enter or on focus loss as one undo step; invalid text is shown in the error color and not committed | [ ] | [ ] |
| 1.7 | Save As... into the UTF-8 folder with a UTF-8 file name (e.g. `Prüfung.ssd`); close Vecosim; reopen it from Open Recent | The system reopens unchanged (positions, parameters, settings); the title shows the name; no `*` | [ ] | [ ] |
| 1.8 | Put the FMUs into a UTF-8 folder, add them, save, run (F5) | The run works; FMU paths in the `.ssd` are relative and readable UTF-8 | [ ] | [ ] |
| 1.9 | Windows: save a system on drive `D:` that uses an FMU on `C:` | Save is refused with the hint that the FMU must be on the drive of the system | – | [ ] |
| 1.10 | Windows: open a system from a path with a drive letter given on the command line (`vecosim.exe D:\systems\test.ssd`) and from Open Recent; also a UNC path (`\\server\share\...`) if available | The system opens; relative FMU paths are resolved | – | [ ] |
| 1.11 | Point a node's FMU to a missing file (rename the `.fmu`), reopen the system | The node shows an error badge; Locate FMU... fixes it | [ ] | [ ] |
| 1.12 | Record: right-click an output port > Record; select a connection and press Ctrl+R; right-click a node with one output > Record Selected Output; Ctrl+Shift+R with a connected visualizer | Trace writers are added and connected; the context menus show the shortcuts; after a run, File > Traces of the Last Run lists the traces | [ ] | [ ] |
| 1.13 | Switch the desktop between light and dark mode while the Orchestration tab is shown | The canvas follows; error and warning badges stay readable | [ ] | [ ] |
| 1.14 | Open an SSD of another tool (easySSP or OpenMCx), change one parameter, save, open it in that tool | The other tool still reads it; its layout and settings are kept | [ ] | [ ] |
| 1.15 | Type a relative path (`../xosc/two_vehicles.xosc`) into `xosc_path` of an esmini node, save, open the `.ssd` in a text editor | The value is saved relative to the system file with `<vc:Path parameter="xosc_path"/>`; the parameter table has no Path column | [ ] | [ ] |
| 1.17 | Start Vecosim with no recent FMUs; look at the library; add an FMU | "FMUs you add appear here" is shown greyed under Recent FMUs and cannot be dragged or double-clicked; it disappears once the FMU is listed | [ ] | [ ] |
| 1.18 | Click the canvas background, then a node, then a connection | The labels of the properties panel have one width and the fields line up in all three views; the system view has no Status row | [ ] | [ ] |
| 1.16 | Press Check Configuration in the toolbar with a system that has an unconnected input | A native window titled "Check Configuration" lists the problem with where it is and how to fix it | [ ] | [ ] |
| 1.19 | Add a Trace Player from the library, choose the trace file with Browse... (the dialog offers `.osi` and `.mcap` files), connect it to a sensor model or the visualizer, and run | The file dialog filters OSI traces; the 3D view shows the played stream; the run ends after the last message with the end type First component | [ ] | [ ] |
| 1.20 | Set a trace writer's *Format* to *Multi channel trace (.mcap)*, run (F5), then open the `.mcap` from File > Traces of the Last Run, by drag and drop from the file manager, and with `vecosim <file>.mcap` | The trace is named like the `.osi` one with `.mcap`; it opens all three ways without a question; Foxglove Studio or the `mcap` CLI reads it | [ ] | [ ] |
| 1.21 | Linux, installed package: in the file manager, right-click an `.mcap` file with several OSI channels > Open With Vecosim; also rename a copy without extension and open it | Vecosim starts and asks which channel to show (topic and message type); Cancel opens nothing; the file type is detected as MCAP from its content as well | [ ] | n/a |

## 2. Keyboard (real keyboard, also a non-US layout such as German)

| # | Check | Expected | Linux | Windows |
|---|---|---|---|---|
| 2.1 | Help > Keyboard Shortcuts | A native dialog lists every shortcut grouped by File, Edit, Playback, Simulation, Recording, the canvas and the 3D view; the keys use the platform's names | [ ] | [ ] |
| 2.2 | Click the canvas, press Tab repeatedly, then Shift+Tab | The nodes are selected from left to right and wrap around; the selected node has a dashed focus ring; the properties follow | [ ] | [ ] |
| 2.3 | Ctrl+Tab on the canvas, then Ctrl+Tab again | The Visualization tab is shown, then the Orchestration tab again (the canvas is no keyboard trap) | [ ] | [ ] |
| 2.4 | Select a node, hold Right, tap Down twice, press Shift+Left; then Ctrl+Z | The node moves by 1 and, with Shift, by one grid spacing; one Ctrl+Z undoes the whole key sequence | [ ] | [ ] |
| 2.5 | Escape on the canvas; F on the canvas | The selection is cleared; the whole system is shown | [ ] | [ ] |
| 2.6 | Ctrl++ (on German keyboards Ctrl and the `+` key), Ctrl+-, Ctrl+0 with the focus on the canvas and in a property field | Zoom in, out and to 100% | [ ] | [ ] |
| 2.7 | Type in a property field: Left/Right, Ctrl+Z, Delete, Ctrl+A, Tab | They act on the text only; no node moves, nothing is deleted or undone on the canvas | [ ] | [ ] |
| 2.8 | In the Visualization tab: Ctrl+Z, Delete, Ctrl+A, F2, Ctrl+R, Ctrl+Shift+R, Ctrl++ | Nothing happens to the system (Orchestration tab unchanged, no `*` in the title) | [ ] | [ ] |
| 2.9 | In the Visualization tab with the 3D view focused: W, A, S, D, E, Q (held); Space, Left, Right, Shift+Space during trace playback | Camera moves; playback controls work; none of these keys acts on the Orchestration tab | [ ] | [ ] |
| 2.10 | Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S, Ctrl+Shift+O, Ctrl+T, F5, Shift+F5 from both tabs | Each opens its dialog or acts as its menu entry or toolbar button says, in both tabs | [ ] | [ ] |
| 2.11 | Help > Quick Start, User Manual, F1, Keyboard Shortcuts (Online) and Report a Problem in an installed package; hover the entries | Each opens in the default web browser: the pages of the installed version (`.../vecosim/X.Y/first-run.html`, `index.html`, `keyboard-shortcuts.html`; a development build: `.../vecosim/dev/...`) and GitHub's issue templates; the status bar shows the address while hovering | [ ] | [ ] |

## 3. Live runs and the engine process

| # | Check | Expected | Linux | Windows |
|---|---|---|---|---|
| 3.1 | Run the test system `dummy_sensor` (F5) | The Visualization tab shows "Preparing the first frame...", then the run; objects and detections move | [ ] | [ ] |
| 3.2 | Windows: watch the screen and the task bar while a run starts | The engine `vecosim-cli.exe` opens **no console window** | – | [ ] |
| 3.3 | During a run, end the GUI process hard (Linux: `kill -9 <pid of vecosim>`; Windows: Task Manager > End task on `vecosim.exe`) | The engine process `vecosim-cli` ends within a few seconds (Linux: parent death signal; Windows: Job Object); no orphan remains | [ ] | [ ] |
| 3.4 | Set `hang_at` of a TestSource node to `1.0`, run, press Stop (Shift+Space) after the hang | After 5 s the engine is ended and reported; the GUI stays responsive; the last frame stays visible | [ ] | [ ] |
| 3.5 | Same with `crash_at` = `1.0` | An error names the crashing component and the engine's log file; the GUI keeps running | [ ] | [ ] |
| 3.6 | Close the window during a run; answer the question with Cancel, then close again and answer Yes | Cancel keeps the run going; after Yes the window closes at once and no engine process remains | [ ] | [ ] |
| 3.7 | While a run is active, try to edit the system | The canvas is locked, the banner offers Stop; after the run, editing works again | [ ] | [ ] |
| 3.8 | Run a system with unsaved changes | "Save changes before running?" is asked; only the saved file runs | [ ] | [ ] |
| 3.9 | Run the saved system headless: `vecosim-cli run <system>.ssd --end-time 5` | Same traces as the GUI run; exit code 0 | [ ] | [ ] |
| 3.10 | Run a system whose path and FMUs are in the UTF-8 folder, also headless | Both runs work; the log names the paths correctly | [ ] | [ ] |
| 3.11 | Add the bundled esmini FMU from the library, set `xosc_path` to a scenario, connect `OSMPSensorViewOut` to a visualizer and run it from a folder you can write to (GUI, then `vecosim-cli run` in a terminal there) | esmini's warnings appear as warnings of the node; no `log.txt` appears in the current folder or next to the system; the terminal shows no raw esmini lines (`[info]`, `esmini GIT`) | [ ] | [ ] |
| 3.12 | NVIDIA GPU: drag "esmini" and "Lidar 32 layer" from the library's Bundled section onto the canvas, connect esmini's `OSMPSensorViewOut` to the lidar's `OSMPSensorViewIn`, add a visualizer with esmini's SensorView as ground truth and the lidar's `OSMPSensorDataOut` as second input, set `xosc_path` to a scenario whose environment and vehicles are OpenMATERIAL 3D models (`.xoma`), e.g. `tests/data/esmini/lidar_scene.xosc`, Run (F5) | The library shows the display names, the lidar's tooltip says "Requires an NVIDIA GPU"; the 3D view shows the lidar's points (detections and reflections) moving with the scenario; the lidar (OSI 3.8) causes no OSI version message | [ ] | [ ] |
| 3.13 | Same system on a machine without NVIDIA GPU (or with `CUDA_VISIBLE_DEVICES=` set; Windows: `CUDA_VISIBLE_DEVICES=-1`) | The run stops with an error of the lidar node whose hint says that the bundled lidar model needs an NVIDIA GPU | [ ] | [ ] |
| 3.14 | NVIDIA GPU: during a run of "Two vehicles with lidar", uncheck the esmini stream in the Streams section, then check it again | Without esmini's stream, the road, the vehicles, lanes and the environment disappear while the lidar points stay in place; the ground-truth choice is unchanged | [ ] | [ ] |
| 3.15 | During a run, look at the playback bar | Previous frame is disabled in every state of the run | [ ] | [ ] |
| 3.16 | Open the example trace and expand a sensor section; then run "Two vehicles with lidar" with its Streams section | The left menu keeps its width; labels, check boxes and drop-down menus line up in two columns; no horizontal scroll bar | [ ] | [ ] |
| 3.17 | Add `<EnvironmentAction>` with `<RoadCondition frictionScaleFactor="1.0" wetness="wetWithPuddles"/>` to a copy of the example scenario, set the car's speed to 25 m/s, run it, then try `moist` and `highFlooded`; also switch Environmental effects off and on | The road is darker and reflects the sky, with puddles for `wetWithPuddles` and one sheet of water for `highFlooded`; the car throws up spray behind its wheels that rises and swirls; nothing changes on vehicles and lane markings; without Environmental effects the road is dry and there is no spray | [ ] | [ ] |
| 3.18 | NVIDIA GPU: build a system with esmini and two lidar or other CPU-heavy sensor models on esmini's `OSMPSensorViewOut`, each recorded by a trace writer, and a third trace writer on esmini's `OSMPSensorViewOut`; run it headless with `--execution sequential`, then with `--execution parallel` (note the run times), then set *Execution* to *Parallel* in the system's properties and run it in the GUI | The parallel run is faster; esmini's SensorView traces of both headless runs are byte-identical (the sensors' traces may differ in a few values if the sensor model is not deterministic itself, as the bundled lidar is not: compare two sequential runs); the GUI run shows both sensors' points; the log says that nodes step in parallel | [ ] | [ ] |
| 3.19 | Same system in the parallel mode with `crash_at` = `1.0` on a TestSource next to the sensors, then with `hang_at` = `1.0` and Stop | As 3.5 and 3.4: the error names the crashing component; after a hang, Stop ends the engine after 5 s | [ ] | [ ] |

## 4. Example systems and bundled FMUs (installed package)

| # | Check | Expected | Linux | Windows |
|---|---|---|---|---|
| 4.1 | Help > Open Example System; hover the entries | "Two vehicles" and "Two vehicles with lidar" are listed; the tooltips describe them, the lidar's says it needs an NVIDIA GPU | [ ] | [ ] |
| 4.2 | Choose "Two vehicles" | The Orchestration tab shows esmini, the visualizer and the trace writer without errors; the title names `two_vehicles.ssd` in the temporary folder (`/tmp/vecosim-examples/two_vehicles`, `%TEMP%\vecosim-examples\two_vehicles`); the installation folder is unchanged | [ ] | [ ] |
| 4.3 | Run it (F5) | The car changes lanes and passes the truck on the road with trees, with the 3D models of both vehicles; the run ends after about 8 s ("finished"); File > Traces of the Last Run lists a SensorView trace in the copy's `output` folder | [ ] | [ ] |
| 4.4 | Move a node, save, then choose "Two vehicles" again; answer No, then repeat and answer Yes | A native question asks whether to replace the copy; No opens the copy with the moved node, Yes a fresh copy; traces of the earlier run stay in `output` | [ ] | [ ] |
| 4.5 | NVIDIA GPU: choose "Two vehicles with lidar" and run it | The lidar's points (detections and reflections) move with the car and hit the truck and the environment; the run ends after about 8 s | [ ] | [ ] |
| 4.6 | "Two vehicles with lidar" on a machine without NVIDIA GPU (or with `CUDA_VISIBLE_DEVICES=` set; Windows: `CUDA_VISIBLE_DEVICES=-1`) | The run stops at its first step with an error of the lidar node whose hint says that the bundled lidar model needs an NVIDIA GPU; the GUI keeps running | [ ] | [ ] |
| 4.7 | Headless in a terminal: `vecosim-cli run <installed examples>/systems/two_vehicles/two_vehicles.ssd --output-dir <writable folder>` | Exit code 0; "esmini has finished"; one SensorView trace in the folder | [ ] | [ ] |
| 4.8 | Look into the installation: `fmus` and `licenses` | `esmini.fmu`; `lidar_32layer.fmu` with `lidar_32layer_LICENSE.md` next to it and in the license folder; `THIRD-PARTY-NOTICES.txt` lists the lidar under "Bundled sensor models" | [ ] | [ ] |
| 4.9 | Ubuntu 24.04 GNOME **Wayland** session: start Vecosim from the application menu, open the example trace, then look at the log file (Help menu or `~/.local/state/vecosim/logs`); start it again with `QT_QPA_PLATFORM=wayland vecosim` | The header says `Qt platform: xcb` and an Info message says Vecosim runs on XWayland because of GNOME bug mutter#3552; with the variable, the header says `wayland` and the message is missing. Tooltips and menus work in both | [ ] | n/a |

## 5. 3D models across traces and runs

Work on a copy of the example models (or of a large environment of your own) and a trace that references it; never
edit the files of the installation.

| # | Check | Expected | Linux | Windows |
|---|---|---|---|---|
| 5.1 | Open a trace with a large environment (Help > Open Example Trace, or your own), wait until it is drawn; open the same trace again (File > Open OSI Trace...) | The second time, the environment is drawn at once, without the wait for loading and texture upload; OpenMATERIAL 3D warnings of the trace, if any, are shown again | [ ] | [ ] |
| 5.2 | Run "Two vehicles" (F5) twice | In the second run, the environment and the vehicles are drawn from the first frame | [ ] | [ ] |
| 5.3 | With the trace open, change a texture of the environment in an image editor (or replace it with another image) and save it; open the trace again | The environment is loaded again and shows the changed texture | [ ] | [ ] |
| 5.4 | Rename the environment's `.gltf` file, open the trace again; rename it back, open the trace again | First an error names the missing file and the environment is missing; then it is drawn again | [ ] | [ ] |
| 5.5 | Keep a copy of the environment's `.gltf` file; in the file, change one digit of a material's `baseColorFactor` (same length, e.g. `0.8` to `0.2`) and give it the copy's modification time (Linux: `touch -r <copy> <file>`; Windows PowerShell: `(Get-Item <file>).LastWriteTime = (Get-Item <copy>).LastWriteTime`); open the trace again, then choose View > Reload 3D Models | Opening again still shows the old color (size and time are unchanged); after Reload 3D Models the new color is shown | [ ] | [ ] |
| 5.6 | View > Reload 3D Models during a live run and while nothing is shown | The models disappear for a moment and are loaded again; the run goes on; nothing happens without a scene | [ ] | [ ] |

## 6. Desktop integration (installed package)

Use a copy of an example system (Help > Open Example System writes one to `/tmp/vecosim-examples` or
`%TEMP%\vecosim-examples`) and the example trace. Items 6.5 and 6.6 uninstall Vecosim, so run them last.

| # | Check | Expected | Linux | Windows |
|---|---|---|---|---|
| 6.1 | Linux: in GNOME Files, look at the properties of `two_vehicles.ssd`, then double-click it, with Vecosim closed and again with Vecosim open | The type is "SSP system structure description"; Vecosim starts with the system in the Orchestration tab and does not run it, the title names the file; with Vecosim open, a second Vecosim window opens with the system | [ ] | n/a |
| 6.2 | Linux: right-click the `.ssd` file, *Open With...*, choose the Text Editor with *Always use for this file type*; double-click it; reinstall the package (`sudo apt install --reinstall ./vecosim_<version>_amd64.deb`) and double-click again | Both times the Text Editor opens it; Vecosim is still offered under *Open With...* | [ ] | n/a |
| 6.3 | Windows: right-click `two_vehicles.ssd` in Explorer, *Open with*; choose *Choose another app*, select Vecosim and make it the default (Windows 11: *Always*; Windows 10: *Always use this app to open .ssd files*, *OK*); double-click the file, with Vecosim closed and again with Vecosim open | Vecosim is offered before it is the default; then Vecosim starts with the system in the Orchestration tab and does not run it, the title names the file; with Vecosim open, a second Vecosim window opens with the system | n/a | [ ] |
| 6.4 | Do the same with the example `.osi` trace (on Linux it opens with a double-click at once) | Vecosim is offered and opens the trace in the Visualization tab | [ ] | [ ] |
| 6.5 | Windows: uninstall Vecosim; make Notepad the default application of `.ssd` files; install Vecosim again, double-click a `.ssd` file, then check *Open with* | Notepad still opens it; Vecosim is offered under *Open with* | n/a | [ ] |
| 6.6 | Uninstall Vecosim (Linux: `sudo apt remove vecosim`; Windows: *Apps* in the settings); right-click a `.ssd` and a `.osi` file | Vecosim is no longer offered; the defaults chosen in 6.2 and 6.5 are kept | [ ] | [ ] |
