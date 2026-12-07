<!--
SPDX-FileCopyrightText: 2026 Persival GmbH
SPDX-License-Identifier: MPL-2.0
-->

# OpenMATERIAL 3D 1.1.0 example files

Unchanged copies of example files of the ASAM OpenMATERIAL 3D standard, release `v1.1.0`
(<https://github.com/asam-ev/OpenMATERIAL-3D/tree/v1.1.0/examples>, Mozilla Public License 2.0):

| File | Source | Uses |
|---|---|---|
| `vehicle_example.xoma` | `examples/vehicle_example/` | light definitions and emissive light mapping |
| `traffic_light_example.xoma` | `examples/traffic_light_example/` | light definitions |
| `external_reference_example.xoma` | `examples/external_reference_example/` | external asset references |
| `example_mapping.xomm` | `examples/` | material mapping (states version 1.0.0 in the 1.1.0 release) |

`tests/assets/open_material_file_loader_test.cpp` checks that Vecosim validates and reads them as OpenMATERIAL 3D 1.1.0
files. Only the asset and mapping files are copied; the geometry and material files they reference are not needed.
