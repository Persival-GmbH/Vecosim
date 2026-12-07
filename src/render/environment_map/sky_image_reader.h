// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_IMAGE_READER_H_
#define VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_IMAGE_READER_H_

#include <atomic>
#include <chrono>
#include <filesystem>
#include <future>
#include <optional>
#include <string>

#include "render/environment_map/cube_map_image.h"
#include "render/lighting/light_settings.h"

namespace vecosim::render {

/**
 * @brief The decoded cube maps of one sky in CPU memory, ready for upload (see SkyEnvironment::Upload()).
 */
struct SkyImages {
    CubeMapImage irradiance;  ///< Diffuse irradiance map.
    CubeMapImage specular;    ///< GGX pre-filtered specular radiance map with mip levels.
};

/**
 * @brief Reads and decompresses the KTX2 files of one sky. No OpenGL is involved, so it can run on any thread.
 * @param sky_directory The directory of one sky (see SkyDirectory()), with irradiance.ktx2 and specular.ktx2.
 * @param error Receives the reason if a file is missing or invalid; may be nullptr.
 * @param cancel If not nullptr and set, reading stops before the next file and no value is returned (error untouched).
 * @return The images, or no value on failure or cancellation.
 */
std::optional<SkyImages> ReadSkyImages(const std::filesystem::path& sky_directory, std::string* error, const std::atomic<bool>* cancel = nullptr);

/**
 * @brief Reads the images of one sky on a background thread, so that the 1 to 2 seconds of reading and ZSTD
 * decompression do not block the thread that renders.
 *
 * At most one read runs at a time. The thread is owned by this object: Cancel() and the destructor ask a running read
 * to stop (it stops before its next file) and wait for it, so no thread outlives the reader. All member functions must
 * be called from the same thread (the render thread); only the read itself runs elsewhere and shares no data with it
 * except through the future of its result.
 */
class SkyImageReader {
   public:
    /// The outcome of one read.
    struct Result {
        SkyType sky = SkyType::kClear;    ///< The sky that was read.
        std::optional<SkyImages> images;  ///< The images, or no value on failure or cancellation.
        std::string error;                ///< The reason of a failure; empty on success or cancellation.
        bool canceled = false;            ///< True if the read was canceled before it finished.
    };

    SkyImageReader() = default;
    ~SkyImageReader();
    SkyImageReader(const SkyImageReader&) = delete;
    SkyImageReader& operator=(const SkyImageReader&) = delete;
    SkyImageReader(SkyImageReader&&) = delete;
    SkyImageReader& operator=(SkyImageReader&&) = delete;

    /**
     * @brief Starts reading a sky in the background.
     * @param sky The sky, returned with the result.
     * @param sky_directory The directory of that sky (see SkyDirectory()).
     * @param error Receives the reason if no thread can be started; may be nullptr.
     * @return True if the read started; false if another read is still busy or no thread can be started.
     */
    [[nodiscard]] bool Start(SkyType sky, const std::filesystem::path& sky_directory, std::string* error);

    /// @return True from Start() until its result has been taken (or the read canceled).
    [[nodiscard]] bool Busy() const { return future_.valid(); }

    /**
     * @brief Takes the result of the read once it has finished.
     * @param wait How long to wait for it; zero (the default) only checks.
     * @return The result, or no value if nothing is running or the read has not finished yet. Never throws for a
     *   failed read; the failure is described in Result::error (Result::sky is then kClear if it was lost).
     */
    [[nodiscard]] std::optional<Result> TakeResult(std::chrono::milliseconds wait = std::chrono::milliseconds(0));

    /// @brief Asks a running read to stop, waits for it and drops its result. Does nothing if no read is busy. The read
    /// only checks the request between its two files, so this can block for up to about a second.
    void Cancel();

   private:
    std::future<Result> future_;
    std::atomic<bool> cancel_ {false};
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_IMAGE_READER_H_
