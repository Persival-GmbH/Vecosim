// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_OSI_BUFFER_H_
#define VECOSIM_COSIM_OSI_BUFFER_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "cosim/rational.h"

namespace vecosim::cosim {

/**
 * @brief An engine-owned, immutable copy of one serialized OSI message produced by a node in one step.
 *
 * The scheduler passes buffers between nodes as `std::shared_ptr<const OsiBuffer>`: all consumers of a fan-out share
 * one buffer, and its memory is released when the last holder (output slot, a consumer's current step, a trace writer)
 * lets go. No consumer ever sees memory owned by an FMU. The scheduler never looks into the bytes.
 */
class OsiBuffer {
   public:
    /**
     * @brief Copies serialized message bytes into a new buffer.
     * @param data The bytes; may be null only if size is 0.
     * @param size Number of bytes.
     * @param time Simulation time of the step that produced the message.
     * @return The new buffer.
     * @throws std::invalid_argument if data is null and size is not 0.
     */
    static std::shared_ptr<const OsiBuffer> CopyOf(const void* data, std::size_t size, const Rational& time);

    /// @return The first byte; null for an empty buffer.
    [[nodiscard]] const std::uint8_t* Data() const { return bytes_.empty() ? nullptr : bytes_.data(); }

    /// @return Number of bytes.
    [[nodiscard]] std::size_t Size() const { return bytes_.size(); }

    /// @return Simulation time of the step that produced the message.
    [[nodiscard]] const Rational& Time() const { return time_; }

   private:
    OsiBuffer(std::vector<std::uint8_t> bytes, const Rational& time) : bytes_(std::move(bytes)), time_(time) {}

    std::vector<std::uint8_t> bytes_;
    Rational time_;
};

/// A shared, immutable message; null means "no message" (e.g. an input before its producer's first output).
using OsiBufferPtr = std::shared_ptr<const OsiBuffer>;

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_OSI_BUFFER_H_
