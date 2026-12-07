// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/osmp_exchange.h"

#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "cosim/osi_buffer.h"
#include "cosim/rational.h"
#include "fake_fmu.h"
#include "fmi/fmu.h"
#include "fmi/osmp_ports.h"

namespace vecosim::fmi {
namespace {

using test::FakeFmu;
using test::MakePort;

const cosim::Rational kTime(3, 50);

std::string Bytes(const cosim::OsiBuffer& buffer) { return {reinterpret_cast<const char*>(buffer.Data()), buffer.Size()}; }  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)

cosim::OsiBufferPtr MakeBuffer(const std::string& bytes) { return cosim::OsiBuffer::CopyOf(bytes.data(), bytes.size(), kTime); }

// Expects an FmuError with a complete Error report of the FMU that mentions the text.
template <typename Action>
void ExpectFmuError(const Action& action, const std::string& message_part) {
    try {
        action();
        FAIL() << "expected an FmuError containing \"" << message_part << "\"";
    } catch (const FmuError& error) {
        EXPECT_EQ(error.Report().severity, report::Severity::kError);
        EXPECT_EQ(error.Report().source, "fake");
        EXPECT_NE(error.Report().message.find(message_part), std::string::npos) << error.Report().message;
        EXPECT_FALSE(error.Report().hint.empty());
    }
}

// --- Address encoding ---

TEST(OsmpAddressTest, SplitsAnAddressIntoLowAndHighHalf) {
    const OsmpAddress address = EncodeOsmpAddress(0x00007F1234567890ULL);

    EXPECT_EQ(address.lo, 0x34567890);
    EXPECT_EQ(address.hi, 0x00007F12);
    EXPECT_EQ(DecodeOsmpAddress(address), 0x00007F1234567890ULL);
}

TEST(OsmpAddressTest, ZeroIsZeroInBothHalves) {
    EXPECT_EQ(EncodeOsmpAddress(0), (OsmpAddress {0, 0}));
    EXPECT_EQ(DecodeOsmpAddress(OsmpAddress {0, 0}), 0U);
}

TEST(OsmpAddressTest, KeepsTheBitsOfALowHalfWithTheSignBitSet) {
    // Typical for Linux heap addresses such as 0x55d5_9f3c_8a10: the low half is negative as a signed integer.
    const OsmpAddress address = EncodeOsmpAddress(0x000055D59F3C8A10ULL);

    EXPECT_LT(address.lo, 0);
    EXPECT_EQ(static_cast<std::uint32_t>(address.lo), 0x9F3C8A10U);
    EXPECT_EQ(address.hi, 0x000055D5);
    EXPECT_EQ(DecodeOsmpAddress(address), 0x000055D59F3C8A10ULL);
}

TEST(OsmpAddressTest, ANegativeLowHalfDoesNotSpillIntoTheHighHalf) {
    EXPECT_EQ(DecodeOsmpAddress(OsmpAddress {-1, 0}), 0x00000000FFFFFFFFULL);
    EXPECT_EQ(DecodeOsmpAddress(OsmpAddress {std::numeric_limits<std::int32_t>::min(), 1}), 0x0000000180000000ULL);
}

TEST(OsmpAddressTest, KeepsTheBitsOfHighAddresses) {
    // Kernel-half and all-ones addresses: both halves negative.
    for (const std::uint64_t value : {0xFFFF800000001000ULL, 0xFFFFFFFFFFFFFFFFULL, 0x8000000080000000ULL, 0x00000000FFFFFFFFULL, 0xFFFFFFFF00000000ULL}) {
        const OsmpAddress address = EncodeOsmpAddress(value);
        EXPECT_EQ(static_cast<std::uint32_t>(address.lo), static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
        EXPECT_EQ(static_cast<std::uint32_t>(address.hi), static_cast<std::uint32_t>(value >> 32U));
        EXPECT_EQ(DecodeOsmpAddress(address), value);
    }
    EXPECT_EQ(EncodeOsmpAddress(0xFFFFFFFFFFFFFFFFULL), (OsmpAddress {-1, -1}));
    EXPECT_EQ(EncodeOsmpAddress(0x8000000080000000ULL), (OsmpAddress {std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::min()}));
}

// --- Reading outputs ---

class ReadOsmpOutputTest : public ::testing::Test {
   protected:
    FakeFmu fmu_;
    OsmpPort output_ = MakePort("OSMPSensorViewOut", OsmpPortKind::kOutput, 10);
};

TEST_F(ReadOsmpOutputTest, CopiesTheMessageWithItsTime) {
    const std::string message = "serialized sensor view";
    fmu_.Provide(output_, message.data(), static_cast<std::int32_t>(message.size()));

    const cosim::OsiBufferPtr buffer = ReadOsmpOutput(fmu_, output_, kTime);

    ASSERT_NE(buffer, nullptr);
    EXPECT_EQ(Bytes(*buffer), message);
    EXPECT_EQ(buffer->Time(), kTime);
    EXPECT_NE(static_cast<const void*>(buffer->Data()), static_cast<const void*>(message.data()));
}

TEST_F(ReadOsmpOutputTest, ReadsAllThreeVariablesInOneCall) {
    const std::string message = "abc";
    fmu_.Provide(output_, message.data(), static_cast<std::int32_t>(message.size()));

    static_cast<void>(ReadOsmpOutput(fmu_, output_, kTime));

    ASSERT_EQ(fmu_.calls.size(), 1U);
    EXPECT_FALSE(fmu_.calls.front().is_set);
    EXPECT_EQ(fmu_.calls.front().references, (std::vector<ValueReference> {10, 11, 12}));
}

TEST_F(ReadOsmpOutputTest, TheCopyOutlivesTheBufferOfTheFmu) {
    // an FMU reuses or frees its buffer in a later step.
    auto fmu_buffer = std::make_unique<std::vector<char>>(std::vector<char> {'o', 'l', 'd', '!'});
    fmu_.Provide(output_, fmu_buffer->data(), static_cast<std::int32_t>(fmu_buffer->size()));

    const cosim::OsiBufferPtr buffer = ReadOsmpOutput(fmu_, output_, kTime);
    (*fmu_buffer)[0] = 'X';
    const cosim::OsiBufferPtr changed = ReadOsmpOutput(fmu_, output_, kTime);
    fmu_buffer.reset();

    ASSERT_NE(buffer, nullptr);
    EXPECT_EQ(Bytes(*buffer), "old!");
    ASSERT_NE(changed, nullptr);
    EXPECT_EQ(Bytes(*changed), "Xld!");
}

TEST_F(ReadOsmpOutputTest, NoMessageIfAddressAndSizeAreZero) { EXPECT_EQ(ReadOsmpOutput(fmu_, output_, kTime), nullptr); }

TEST_F(ReadOsmpOutputTest, NoMessageIfTheSizeIsZero) {
    const std::string message = "abc";
    fmu_.Provide(output_, message.data(), 0);

    EXPECT_EQ(ReadOsmpOutput(fmu_, output_, kTime), nullptr);
}

TEST_F(ReadOsmpOutputTest, RejectsASizeAtTheAddressZero) {
    fmu_.ProvideRaw(output_, 0, 0, 16);

    ExpectFmuError([this] { static_cast<void>(ReadOsmpOutput(fmu_, output_, kTime)); }, "OSMPSensorViewOut with 16 bytes at the address 0");
}

TEST_F(ReadOsmpOutputTest, RejectsANegativeSize) {
    const std::string message = "abc";
    fmu_.Provide(output_, message.data(), -3);

    ExpectFmuError([this] { static_cast<void>(ReadOsmpOutput(fmu_, output_, kTime)); }, "OSMPSensorViewOut with the invalid size -3");
}

TEST_F(ReadOsmpOutputTest, RejectsASizeAboveTheLimitWithoutReading) {
    // The address is not readable: reading it would crash the test.
    fmu_.ProvideRaw(output_, 1, 0, 101);

    ExpectFmuError([this] { static_cast<void>(ReadOsmpOutput(fmu_, output_, kTime, 100)); }, "101 bytes, more than the limit of 100 bytes");
}

TEST_F(ReadOsmpOutputTest, RejectsTheLargestSizeByDefault) {
    fmu_.ProvideRaw(output_, 1, 0, std::numeric_limits<std::int32_t>::max());

    ExpectFmuError([this] { static_cast<void>(ReadOsmpOutput(fmu_, output_, kTime)); }, "more than the limit");
}

TEST_F(ReadOsmpOutputTest, AcceptsAMessageOfExactlyTheLimit) {
    const std::string message = "12345";
    fmu_.Provide(output_, message.data(), static_cast<std::int32_t>(message.size()));

    const cosim::OsiBufferPtr buffer = ReadOsmpOutput(fmu_, output_, kTime, message.size());

    ASSERT_NE(buffer, nullptr);
    EXPECT_EQ(buffer->Size(), message.size());
}

TEST_F(ReadOsmpOutputTest, RejectsAnFmuThatReturnsTooFewValues) {
    fmu_.missing_values = 1;

    ExpectFmuError([this] { static_cast<void>(ReadOsmpOutput(fmu_, output_, kTime)); }, "2 instead of 3 values");
}

TEST_F(ReadOsmpOutputTest, PassesOnAFailingFmiCall) {
    fmu_.fail_integer_calls = true;

    ExpectFmuError([this] { static_cast<void>(ReadOsmpOutput(fmu_, output_, kTime)); }, "fmi2GetInteger failed");
}

TEST_F(ReadOsmpOutputTest, ReadsConfigurationRequestsButNoInputs) {
    const std::string message = "request";
    const OsmpPort request = MakePort("OSMPSensorViewInConfigRequest", OsmpPortKind::kConfigRequest, 20, "SensorViewConfiguration");
    fmu_.Provide(request, message.data(), static_cast<std::int32_t>(message.size()));

    EXPECT_NE(ReadOsmpOutput(fmu_, request, kTime), nullptr);
    for (const OsmpPortKind kind : {OsmpPortKind::kInput, OsmpPortKind::kConfig, OsmpPortKind::kGroundTruthInit}) {
        EXPECT_THROW(static_cast<void>(ReadOsmpOutput(fmu_, MakePort("Port", kind, 30), kTime)), std::invalid_argument);
    }
}

// --- Writing inputs ---

class WriteOsmpInputTest : public ::testing::Test {
   protected:
    FakeFmu fmu_;
    OsmpPort input_ = MakePort("OSMPSensorViewIn", OsmpPortKind::kInput, 0);
};

TEST_F(WriteOsmpInputTest, WritesAddressAndSizeOfTheBufferInOneCall) {
    const cosim::OsiBufferPtr buffer = MakeBuffer("serialized sensor view");

    WriteOsmpInput(fmu_, input_, buffer);

    ASSERT_EQ(fmu_.calls.size(), 1U);
    EXPECT_TRUE(fmu_.calls.front().is_set);
    EXPECT_EQ(fmu_.calls.front().references, (std::vector<ValueReference> {0, 1, 2}));
    EXPECT_EQ(fmu_.AddressOf(input_), static_cast<const void*>(buffer->Data()));
    EXPECT_EQ(fmu_.SizeOf(input_), 22);
}

TEST_F(WriteOsmpInputTest, NoMessageIsAddressAndSizeZero) {
    WriteOsmpInput(fmu_, input_, MakeBuffer("something"));

    WriteOsmpInput(fmu_, input_, nullptr);

    EXPECT_EQ(fmu_.integers.at(0), 0);
    EXPECT_EQ(fmu_.integers.at(1), 0);
    EXPECT_EQ(fmu_.integers.at(2), 0);
}

TEST_F(WriteOsmpInputTest, AnEmptyMessageIsAddressAndSizeZero) {
    WriteOsmpInput(fmu_, input_, MakeBuffer(""));

    EXPECT_EQ(fmu_.AddressOf(input_), nullptr);
    EXPECT_EQ(fmu_.SizeOf(input_), 0);
}

TEST_F(WriteOsmpInputTest, TheSameBufferCanBeWrittenAgainAndToSeveralFmus) {
    // Hold-last-value and fan-out: the buffer is immutable and shared.
    const cosim::OsiBufferPtr buffer = MakeBuffer("held");
    FakeFmu other("other");

    WriteOsmpInput(fmu_, input_, buffer);
    WriteOsmpInput(fmu_, input_, buffer);
    WriteOsmpInput(other, input_, buffer);

    EXPECT_EQ(fmu_.AddressOf(input_), static_cast<const void*>(buffer->Data()));
    EXPECT_EQ(other.AddressOf(input_), static_cast<const void*>(buffer->Data()));
    EXPECT_EQ(Bytes(*buffer), "held");
}

TEST_F(WriteOsmpInputTest, WritesConfigurationsAndInitialGroundTruthButNoOutputs) {
    const cosim::OsiBufferPtr buffer = MakeBuffer("data");

    for (const OsmpPortKind kind : {OsmpPortKind::kConfig, OsmpPortKind::kGroundTruthInit}) {
        const OsmpPort port = MakePort("Port", kind, 40);
        WriteOsmpInput(fmu_, port, buffer);
        EXPECT_EQ(fmu_.AddressOf(port), static_cast<const void*>(buffer->Data()));
    }
    for (const OsmpPortKind kind : {OsmpPortKind::kOutput, OsmpPortKind::kConfigRequest}) {
        EXPECT_THROW(WriteOsmpInput(fmu_, MakePort("Port", kind, 50), buffer), std::invalid_argument);
    }
}

TEST_F(WriteOsmpInputTest, PassesOnAFailingFmiCall) {
    fmu_.fail_integer_calls = true;

    ExpectFmuError([this] { WriteOsmpInput(fmu_, input_, MakeBuffer("data")); }, "fmi2SetInteger failed");
}

TEST_F(WriteOsmpInputTest, AConsumerReadsWhatAProducerProvided) {
    // The whole path: producer buffer -> engine copy -> consumer input, decoded as an FMU decodes it.
    FakeFmu producer("producer");
    const OsmpPort output = MakePort("OSMPSensorViewOut", OsmpPortKind::kOutput, 0);
    std::string produced = "message of the producer";
    producer.Provide(output, produced.data(), static_cast<std::int32_t>(produced.size()));

    const cosim::OsiBufferPtr buffer = ReadOsmpOutput(producer, output, kTime);
    produced.assign(produced.size(), '#');
    WriteOsmpInput(fmu_, input_, buffer);

    const std::string seen(static_cast<const char*>(fmu_.AddressOf(input_)), static_cast<std::size_t>(fmu_.SizeOf(input_)));
    EXPECT_EQ(seen, "message of the producer");
}

}  // namespace
}  // namespace vecosim::fmi
