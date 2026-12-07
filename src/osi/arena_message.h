// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_ARENA_MESSAGE_H_
#define VECOSIM_OSI_ARENA_MESSAGE_H_

#include <google/protobuf/arena.h>
#include <google/protobuf/stubs/common.h>

namespace vecosim::osi {

/**
 * @brief Constructs a protobuf message on an arena, so that the message and all its submessages live in the arena.
 *
 * Works with every protobuf version Vecosim builds against: Ubuntu's protobuf 3.21 on Linux and vcpkg's protobuf
 * 6.x on Windows. Up to protobuf 3.21, Arena::Create<T> treats a message as an ordinary object, so its submessages
 * would be allocated on the heap; Arena::CreateMessage<T> is needed there. Protobuf 6.30 removed CreateMessage, and
 * Create<T> constructs messages on the arena.
 *
 * @tparam Message Generated protobuf message type, e.g. osi3::SensorData.
 * @param arena Arena that owns the message; it must outlive the message.
 * @return The new message, owned by the arena; never deleted by the caller.
 */
template <typename Message>
Message* CreateArenaMessage(google::protobuf::Arena& arena) {
#if GOOGLE_PROTOBUF_VERSION >= 6030000
    return google::protobuf::Arena::Create<Message>(&arena);
#else
    return google::protobuf::Arena::CreateMessage<Message>(&arena);
#endif
}

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_ARENA_MESSAGE_H_
