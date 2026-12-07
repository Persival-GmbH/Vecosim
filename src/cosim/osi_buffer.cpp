// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/osi_buffer.h"

#include <stdexcept>

namespace vecosim::cosim {

std::shared_ptr<const OsiBuffer> OsiBuffer::CopyOf(const void* data, const std::size_t size, const Rational& time) {
    const auto* const bytes = static_cast<const std::uint8_t*>(data);
    if (bytes == nullptr && size > 0) {
        throw std::invalid_argument("An OSI buffer of non-zero size needs data.");
    }
    std::vector<std::uint8_t> copy;
    if (size > 0) {
        copy.assign(bytes, bytes + size);
    }
    // The constructor is private, so std::make_shared cannot call it; the shared_ptr owns the object at once.
    return std::shared_ptr<const OsiBuffer>(new OsiBuffer(std::move(copy), time));  // NOLINT(cppcoreguidelines-owning-memory)
}

}  // namespace vecosim::cosim
