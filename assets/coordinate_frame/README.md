# Coordinate system model

`coordinate_frame.glb` is the model the 3D view draws for coordinate systems: the world origin, the host
vehicle's reference point and the sensors mounted on it. It is stored with Git LFS.

| Axis | Color | Direction in the model (glTF, y up) | Direction in the scene (OSI) |
|---|---|---|---|
| x | red | +x | +x (forward) |
| y | green | -z | +y (left) |
| z | blue | +y | +z (up) |

Each axis is a cylinder of 1 m with a cone tip, starting at the origin. The renderer converts the model from the glTF
frame to the OSI frame (`GltfToOsiMatrix()`), so the axes match the OSI axes of the pose they are drawn at, and scales
it (1.0 for the world, 0.25 for the host vehicle and its sensors). It is drawn unlit, so the base colors of its three
materials are shown as they are.

## Source

Created by Persival GmbH in Blender (exported with the Khronos glTF Blender I/O add-on); licensed under the
[MPL-2.0](../../LICENSE) like the rest of Vecosim.
