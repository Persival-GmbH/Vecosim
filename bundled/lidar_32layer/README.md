<!-- SPDX-FileCopyrightText: 2026 Persival GmbH -->
<!-- SPDX-License-Identifier: MPL-2.0 -->

# Bundled lidar model: lidar_32layer.fmu

Persival's free sensor model of a generic 32-layer spinning lidar, shipped with Vecosim as an OSMP FMU. It
is closed source and under its own license, [LICENSE.md](LICENSE.md), not under Vecosim's MPL-2.0: it may be
redistributed only unmodified and together with that license file. Both files are stored here exactly as
delivered by Persival; never rebuild, repack or edit them in this repository. The build copies them into `<build>/fmus` (`lidar_32layer.fmu` and
`lidar_32layer_LICENSE.md`, see `CMakeLists.txt`); the About dialog shows the license under "Bundled sensor models".

## Source

| | |
|---|---|
| `lidar_32layer.fmu` | Free build of model version 0.6.0 by Persival for Vecosim, delivered 2026-12-04, with binaries for Linux (`binaries/linux64`) and Windows (`binaries/win64`). It replaces the 0.6.0 FMUs delivered 2026-12-02 and 2026-12-03. |
| `LICENSE.md` | `fmus/lidar_32layer_LICENSE.md` of <https://github.com/Persival-GmbH/standardized-co-simulation-demo> at commit `0839d00175792025a3c2647d05bfcfe2959c2723` (2026-10-14), where the license was added |
| Size | 25,998,626 bytes (FMU), 15,833 bytes (license) |
| SHA-256 of the FMU | `53588d9b96a04aaaa899b3af779c99a85a926ea75b912d2aae1cbb13fb7e7268` |
| SHA-256 of the license | `52e7a13ed494322f8f08566c5e32133822105c9eb813b5978b3a4cabbf7aed29` |

The FMU is stored with Git LFS (`*.fmu` in `.gitattributes`). If `lidar_32layer.fmu` is a small text file starting
with `version https://git-lfs`, run `git lfs pull`; until then the build skips the lidar and its tests with a warning.

## Model

- FMI 2.0 Co-Simulation, model name and identifier `lidar_32layer`, version 0.6.0, generated 2026-12-04. The FMU also contains `3rd_party_licenses.md` with the licenses of the components compiled into it.
- OSMP 1.0.0 with **OSI 3.8.0**, the OSI version of Vecosim.
- Ports: `OSMPSensorViewIn` (SensorView), `OSMPSensorDataOut` (SensorData) and the sensor view configuration ports
  `OSMPSensorViewInConfigRequest` / `OSMPSensorViewInConfig`.
- Parameters: `sensor_id`; the mounting position `mounting_pos_x`, `mounting_pos_y`, `mounting_pos_z` (default 2.0 m)
  and orientation `mounting_orient_yaw`, `mounting_orient_pitch`, `mounting_orient_roll`; `return_mode`, the
  returns reported per beam (0 strongest, the default; 1 last; 2 dual). Default step size 0.1 s.
- Inputs: the environment and every object of the ground truth need OpenMATERIAL 3D models (`.xoma`) as their
  `model_reference`, e.g. the example models in `examples/models`. A model reference it cannot use is reported as an
  error naming the object and the file.

## Requirements

- **An NVIDIA GPU**: the model ray-traces with CUDA and NVIDIA OptiX (the OptiX license allows
  NVIDIA hardware only). Before ray tracing, the model checks the GPU and the driver: without a driver, with a driver
  that is too old for the model's CUDA version, or without a CUDA device, its first step fails with an error that
  names the cause, e.g. "No CUDA capable NVIDIA GPU found"; Vecosim adds the hint that the model needs an NVIDIA RTX
  GPU with a current driver (`src/fmi/known_fmus.cpp`).
- **An NVIDIA driver that supports the model's CUDA version**, no CUDA Toolkit: OptiX compiles the model's GPU code
  (PTX) with the driver when the model starts, and a driver rejects PTX of a newer CUDA version. `nvidia-smi` shows the
  driver version and the CUDA version it supports.

| | Linux (`binaries/linux64`) | Windows (`binaries/win64`) |
|---|---|---|
| NVIDIA driver | 535 or later (535.54.03) | 595 or later |
| CUDA version of the driver | 12.2 or later | 13.2 or later |
| GPU architectures | Pascal (6.1) to Hopper (9.0), PTX for newer | Turing (7.5) to Hopper (9.0), PTX for newer |
| System | x86-64, glibc 2.29 or newer (Ubuntu 20.04 and later) | x86-64, Windows 10/11, the Microsoft Visual C++ runtime (shipped with Vecosim) |

The tests in `tests/bundled/lidar_fmu_test.cpp` check its interface without a GPU; the run with lidar detections is
skipped unless the NVIDIA driver reports a GPU.
