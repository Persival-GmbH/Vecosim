// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_OSMP_EXCHANGE_H_
#define VECOSIM_FMI_OSMP_EXCHANGE_H_

#include <cstddef>
#include <cstdint>

#include "cosim/osi_buffer.h"
#include "cosim/rational.h"
#include "fmi/fmu.h"
#include "fmi/osmp_ports.h"

namespace vecosim::fmi {

/// The two Integer variables `base.lo` and `base.hi` that carry the address of an OSMP binary variable (FMI 2.0).
struct OsmpAddress {
    std::int32_t lo = 0;  ///< Least significant 32 bits of the address, as a signed integer with the same bits.
    std::int32_t hi = 0;  ///< Most significant 32 bits of the address, as a signed integer with the same bits.

    /// @return Whether both parts are equal.
    friend bool operator==(const OsmpAddress& lhs, const OsmpAddress& rhs) { return lhs.lo == rhs.lo && lhs.hi == rhs.hi; }
};

/**
 * @brief Splits a 64-bit address into the two Integer values of the OSMP convention.
 *
 * The bits are kept: an address part of 0x80000000 or above becomes a negative integer.
 *
 * @param address The address; 0 means "no buffer".
 * @return The low and the high half.
 */
OsmpAddress EncodeOsmpAddress(std::uint64_t address) noexcept;

/**
 * @brief Joins the two Integer values of the OSMP convention to the 64-bit address; the inverse of EncodeOsmpAddress().
 *
 * A negative low half does not spill into the high half (no sign extension).
 *
 * @param address The low and the high half.
 * @return The address; 0 means "no buffer".
 */
std::uint64_t DecodeOsmpAddress(const OsmpAddress& address) noexcept;

/// Largest message ReadOsmpOutput() accepts by default: 1 GiB. The OSMP convention itself allows up to 2 GiB - 1.
inline constexpr std::size_t kDefaultMaxOsmpMessageSize = std::size_t {1} << 30U;

/**
 * @brief Reads the message an FMU provides in an OSMP variable and copies it into an engine-owned buffer.
 *
 * To be called right after the step (or, for a configuration request, in the initialization mode) that produced the
 * value: an FMU only keeps its buffer until its next step but one, so the bytes are copied before this function
 * returns, and no consumer ever sees memory of the FMU. The three Integer variables are read in one FMI call.
 *
 * The values of the FMU are checked as far as possible:
 * - size 0: the FMU provides no message, whatever the address is; the result is null;
 * - a negative size, a size above max_size, or a size above 0 with the address 0: error; nothing is read;
 * - a non-zero address and a valid size are trusted: whether the memory is readable cannot be checked, so an FMU that
 *   provides a wrong address still crashes the engine (its crash report says where).
 *
 * @param fmu The FMU.
 * @param port An output or a configuration request of the FMU.
 * @param time Simulation time the message belongs to, stored in the buffer.
 * @param max_size Largest accepted message in bytes.
 * @return The copy, or null if the FMU provides no message.
 * @throws FmuError if reading the variables fails or the values are invalid; the report names the FMU instance
 * and the port.
 * @throws std::invalid_argument if the port is not an output or a configuration request (a programming error).
 */
[[nodiscard]] cosim::OsiBufferPtr ReadOsmpOutput(Fmu& fmu, const OsmpPort& port, const cosim::Rational& time, std::size_t max_size = kDefaultMaxOsmpMessageSize);

/**
 * @brief Passes an engine-owned message to an FMU through an OSMP variable: writes its address and size.
 *
 * Lifetime contract: the FMU reads the bytes later, so the caller must keep the buffer alive (hold the OsiBufferPtr)
 * - for an input: until the FMU's next step has returned;
 * - for a configuration or the initial ground truth: until the FMU has left the initialization mode.
 *
 * The bytes are immutable, so the same buffer may be passed again for later steps (hold-last-value) and to
 * several FMUs. An input must be written again before a step whenever the buffer written before is released.
 *
 * @param fmu The FMU.
 * @param port An input, a configuration or the ground truth initialization parameter of the FMU.
 * @param message The message; null or empty: "no message", the address and the size are set to 0.
 * @throws FmuError if writing the variables fails, or the message is larger than the OSMP convention allows (2 GiB - 1).
 * @throws std::invalid_argument if the port is an output or a configuration request (a programming error).
 */
void WriteOsmpInput(Fmu& fmu, const OsmpPort& port, const cosim::OsiBufferPtr& message);

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_OSMP_EXCHANGE_H_
