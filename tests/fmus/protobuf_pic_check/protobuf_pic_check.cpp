// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Pulls the parts of protobuf into a shared library that fail to link if protobuf is not position-independent code:
// the arena (thread-local storage) and the descriptor pool.

#include <cstddef>

#include <google/protobuf/arena.h>
#include <google/protobuf/descriptor.h>

std::size_t VecosimProtobufPicCheck() {
    google::protobuf::Arena arena;
    static_cast<void>(google::protobuf::Arena::Create<int>(&arena));
    return google::protobuf::DescriptorPool::generated_pool() != nullptr ? arena.SpaceUsed() : 0;
}
