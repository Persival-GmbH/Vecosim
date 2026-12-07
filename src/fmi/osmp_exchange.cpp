// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/osmp_exchange.h"

#include <array>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "report/report.h"

namespace vecosim::fmi {

namespace {

// Vecosim runs on 64-bit platforms only; on a 32-bit platform base.hi would always be 0.
static_assert(sizeof(std::uintptr_t) == sizeof(std::uint64_t), "OSMP addresses are exchanged as 64-bit values");

constexpr unsigned kHalfBits = 32U;
constexpr std::size_t kLo = 0;
constexpr std::size_t kHi = 1;
constexpr std::size_t kSize = 2;
constexpr std::size_t kParts = 3;
static_assert(std::tuple_size<decltype(OsmpPort::value_references)>::value == kParts, "an OSMP binary variable has the parts base.lo, base.hi and size");

const std::string kConventionHint = "The FMU does not follow the OSMP convention for binary variables (base.lo, base.hi, size); ask the FMU's supplier for a corrected FMU.";

// Same bits, other signedness; a plain conversion to a signed type is implementation-defined before C++20.
std::int32_t ToSigned(const std::uint32_t bits) noexcept {
    std::int32_t value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

std::uint32_t ToUnsigned(const std::int32_t value) noexcept {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::vector<ValueReference> References(const OsmpPort& port) { return {port.value_references.begin(), port.value_references.end()}; }

FmuError Failure(const Fmu& fmu, std::string message, std::string hint) {
    return FmuError(report::Report {report::Severity::kError, fmu.InstanceName(), std::move(message), std::move(hint)});
}

}  // namespace

OsmpAddress EncodeOsmpAddress(const std::uint64_t address) noexcept {
    return OsmpAddress {ToSigned(static_cast<std::uint32_t>(address & std::numeric_limits<std::uint32_t>::max())), ToSigned(static_cast<std::uint32_t>(address >> kHalfBits))};
}

std::uint64_t DecodeOsmpAddress(const OsmpAddress& address) noexcept {
    return (static_cast<std::uint64_t>(ToUnsigned(address.hi)) << kHalfBits) | static_cast<std::uint64_t>(ToUnsigned(address.lo));
}

cosim::OsiBufferPtr ReadOsmpOutput(Fmu& fmu, const OsmpPort& port, const cosim::Rational& time, const std::size_t max_size) {
    if (port.kind != OsmpPortKind::kOutput && port.kind != OsmpPortKind::kConfigRequest) {
        throw std::invalid_argument("ReadOsmpOutput: " + port.name + " is not an output");
    }
    // One call for all three variables: an FMU may renew its buffer on every call (as OSMPDummySensor does for its
    // configuration request), and then values from separate calls would not belong together.
    const std::vector<std::int32_t> values = fmu.GetInteger(References(port));
    if (values.size() != kParts) {
        throw Failure(fmu, "Reading " + port.name + " returned " + std::to_string(values.size()) + " instead of " + std::to_string(kParts) + " values.", kConventionHint);
    }
    const std::int32_t size = values[kSize];
    const std::uint64_t address = DecodeOsmpAddress(OsmpAddress {values[kLo], values[kHi]});
    if (size < 0) {
        throw Failure(fmu, "The FMU provides " + port.name + " with the invalid size " + std::to_string(size) + ".", kConventionHint);
    }
    if (size == 0) {
        // "No valid buffer" by the OSMP convention, whatever the address is.
        return nullptr;
    }
    if (address == 0) {
        throw Failure(fmu, "The FMU provides " + port.name + " with " + std::to_string(size) + " bytes at the address 0.", kConventionHint);
    }
    const auto byte_count = static_cast<std::size_t>(size);
    if (byte_count > max_size) {
        throw Failure(fmu, "The FMU provides " + port.name + " with " + std::to_string(byte_count) + " bytes, more than the limit of " + std::to_string(max_size) + " bytes.",
                      "The size is most likely invalid: " + kConventionHint);
    }
    // The address comes from the FMU, which runs in this process; the integer is the pointer it encoded.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
    const void* const data = reinterpret_cast<const void*>(static_cast<std::uintptr_t>(address));
    return cosim::OsiBuffer::CopyOf(data, byte_count, time);
}

void WriteOsmpInput(Fmu& fmu, const OsmpPort& port, const cosim::OsiBufferPtr& message) {
    if (port.kind == OsmpPortKind::kOutput || port.kind == OsmpPortKind::kConfigRequest) {
        throw std::invalid_argument("WriteOsmpInput: " + port.name + " is not an input");
    }
    OsmpAddress address;
    std::int32_t size = 0;
    if (message != nullptr && message->Size() > 0) {
        if (message->Size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            throw Failure(fmu, "The message for " + port.name + " has " + std::to_string(message->Size()) + " bytes, more than OSMP can pass to an FMU (2 GiB - 1).",
                          "Reduce the size of the message in its producer, e.g. the resolution of sensor images.");
        }
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): OSMP passes the address as integers.
        address = EncodeOsmpAddress(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(message->Data())));
        size = static_cast<std::int32_t>(message->Size());
    }
    fmu.SetInteger(References(port), {address.lo, address.hi, size});
}

}  // namespace vecosim::fmi
