// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/osi_buffer.h"

#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

namespace vecosim::cosim {
namespace {

// The buffer is a copy; later changes to the producer's memory do not reach it.
TEST(OsiBufferTest, CopiesTheBytes) {
    std::string bytes = "abc";
    const OsiBufferPtr buffer = OsiBuffer::CopyOf(bytes.data(), bytes.size(), Rational(1, 30));
    bytes[0] = 'x';

    ASSERT_EQ(buffer->Size(), 3U);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(buffer->Data()), buffer->Size()), "abc");
    EXPECT_EQ(buffer->Time(), Rational(1, 30));
}

TEST(OsiBufferTest, MayBeEmpty) {
    const OsiBufferPtr buffer = OsiBuffer::CopyOf(nullptr, 0, Rational());

    EXPECT_EQ(buffer->Size(), 0U);
    EXPECT_EQ(buffer->Data(), nullptr);
}

TEST(OsiBufferTest, RejectsMissingData) { EXPECT_THROW(OsiBuffer::CopyOf(nullptr, 1, Rational()), std::invalid_argument); }

}  // namespace
}  // namespace vecosim::cosim
