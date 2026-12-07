// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_GLTF_MODEL_H_
#define VECOSIM_ASSETS_GLTF_MODEL_H_

// Include this header instead of tiny_gltf.h: tinygltf is configured (TINYGLTF_NO_INCLUDE_JSON) to use the
// nlohmann/json of lib/json, which must be included first.

// clang-format off
#include <nlohmann/json.hpp>
#include <tiny_gltf.h>
// clang-format on

#endif  // VECOSIM_ASSETS_GLTF_MODEL_H_
