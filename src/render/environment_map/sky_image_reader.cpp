// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/environment_map/sky_image_reader.h"

#include <exception>
#include <functional>
#include <system_error>
#include <utility>

#include "render/environment_map/sky_paths.h"

namespace vecosim::render {

namespace {

bool IsCanceled(const std::atomic<bool>* cancel) { return cancel != nullptr && cancel->load(); }

/// The body of the background thread; catches everything, so that the future never holds an exception.
SkyImageReader::Result ReadInBackground(const SkyType sky, const std::filesystem::path& sky_directory, const std::atomic<bool>& cancel) {
    SkyImageReader::Result result;
    result.sky = sky;
    try {
        result.images = ReadSkyImages(sky_directory, &result.error, &cancel);
    } catch (const std::exception& exception) {  // e.g. std::bad_alloc
        result.images.reset();
        result.error = std::string("reading the sky failed: ") + exception.what();
    } catch (...) {
        result.images.reset();
        result.error = "reading the sky failed with an unknown error";
    }
    result.canceled = !result.images && cancel.load();
    if (result.canceled) {
        result.error.clear();
    }
    return result;
}

}  // namespace

std::optional<SkyImages> ReadSkyImages(const std::filesystem::path& sky_directory, std::string* error, const std::atomic<bool>* cancel) {
    if (IsCanceled(cancel)) {
        return std::nullopt;
    }
    auto irradiance = CubeMapImage::LoadKtx2(IrradianceKtxPath(sky_directory), error);
    if (!irradiance || IsCanceled(cancel)) {
        return std::nullopt;
    }
    auto specular = CubeMapImage::LoadKtx2(SpecularKtxPath(sky_directory), error);
    if (!specular || IsCanceled(cancel)) {
        return std::nullopt;
    }
    return SkyImages {std::move(*irradiance), std::move(*specular)};
}

SkyImageReader::~SkyImageReader() { Cancel(); }

bool SkyImageReader::Start(const SkyType sky, const std::filesystem::path& sky_directory, std::string* error) {
    if (Busy()) {
        if (error != nullptr) {
            *error = "another sky is still being read";
        }
        return false;
    }
    cancel_ = false;
    try {
        // std::launch::async: a thread of its own, joined by the future (in TakeResult(), Cancel() or the destructor).
        future_ = std::async(std::launch::async, ReadInBackground, sky, sky_directory, std::cref(cancel_));
    } catch (const std::exception& exception) {  // std::system_error if no thread can be started, or std::bad_alloc
        if (error != nullptr) {
            *error = std::string("no thread can be started to read the sky: ") + exception.what();
        }
        return false;
    }
    return true;
}

std::optional<SkyImageReader::Result> SkyImageReader::TakeResult(const std::chrono::milliseconds wait) {
    if (!Busy() || future_.wait_for(wait) != std::future_status::ready) {
        return std::nullopt;
    }
    try {
        return future_.get();
    } catch (...) {  // only if building the error message itself threw in the worker (e.g. out of memory)
        Result result;
        result.error = "reading the sky failed with an unknown error";
        return result;
    }
}

void SkyImageReader::Cancel() {
    if (!Busy()) {
        return;
    }
    cancel_ = true;
    future_.wait();
    future_ = {};
}

}  // namespace vecosim::render
