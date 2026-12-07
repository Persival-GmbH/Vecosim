# Sky environment maps

Pre-baked image-based lighting cube maps of the three skies the 3D view offers. Each sky directory holds:

| File | Content | Use |
|---|---|---|
| `irradiance.ktx2` | 6 faces, 32x32, RGBA16F, ZSTD supercompression | Diffuse (Lambertian) irradiance |
| `specular.ktx2` | 6 faces, 1024x1024 with 5 mip levels, RGBA16F, ZSTD supercompression | GGX pre-filtered specular radiance; mip level 0 is also drawn as the sky background |

The cube maps follow the OpenGL convention with y up; the renderer maps the OSI world frame (x forward, y left, z up)
onto them. The files are stored with Git LFS. The BRDF lookup table is not stored here: it is generated at runtime.

## Sources

High dynamic range panoramas from [Poly Haven](https://polyhaven.com), released under
[CC0](https://creativecommons.org/publicdomain/zero/1.0/), each in its 4k HDR version:

| Directory | Sky | Poly Haven asset |
|---|---|---|
| `clear/` | Clear sky | [autumn_field_puresky](https://polyhaven.com/a/autumn_field_puresky) (`autumn_field_puresky_4k.hdr`) |
| `partially_cloudy/` | Partially cloudy sky | [sunflowers_puresky](https://polyhaven.com/a/sunflowers_puresky) (`sunflowers_puresky_4k.hdr`) |
| `fully_clouded/` | Overcast sky | [scythian_tombs_puresky](https://polyhaven.com/a/scythian_tombs_puresky) (`scythian_tombs_puresky_4k.hdr`) |

The sun direction baked into each panorama is hard-coded in `src/render/lighting/sun_light.cpp`
(`BakedSkySunDirection()`), so that the directional light and the shadows match the visible sky. Update it when a
panorama is replaced.

## How the files were baked

1. `cmgen` from [Google Filament](https://github.com/google/filament) v1.70.1 filters each panorama into cube map
   faces (Radiance `.hdr` per face, in OpenGL face order `px nx py ny pz nz`):
   - specular: `cmgen --format=hdr --size=1024 --ibl-samples=1024 --ibl-ld=<out> <panorama>.hdr`, which writes the 5
     mip levels `m0_<face>.hdr` to `m4_<face>.hdr`;
   - irradiance: `cmgen --format=hdr --size=32 --ibl-samples=1024 --ibl-irradiance=<out> <panorama>.hdr`, which writes
     `i_<face>.hdr`.
2. A small converter built against KTX-Software (`lib/KTX-Software`) packs the faces into one KTX2 container per map:
   it reads the `.hdr` faces (mip-major, faces in OpenGL order), stores them as `VK_FORMAT_R16G16B16A16_SFLOAT` and
   applies ZSTD supercompression.

The converter and a script automating both steps are not part of this repository yet; the panoramas only have to be
re-baked when a sky is replaced.
