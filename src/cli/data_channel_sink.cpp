// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/data_channel_sink.h"

#include <string>
#include <string_view>

#include "link/engine_link.h"

namespace vecosim::cli {

bool DataChannelSink::Send(const engine::VisualizerItem& item, const std::chrono::milliseconds timeout) {
    link::proto::DataHeader header;
    header.set_token(token_.Bytes());
    if (!item.message || !item.input) {
        link::proto::TickEnd& tick_end = *header.mutable_tick_end();
        tick_end.set_tick(item.tick);
        *tick_end.mutable_time() = link::ToProto(item.time);
        return socket_->SendParts({link::Encode(header)}, timeout);
    }
    link::proto::FrameHeader& frame = *header.mutable_frame();
    frame.set_input(static_cast<std::uint32_t>(*item.input));
    *frame.mutable_time() = link::ToProto(item.time);
    frame.set_tick(item.tick);
    const std::string bytes = link::Encode(header);
    const std::string_view message(reinterpret_cast<const char*>(item.message->Data()), item.message->Size());
    return socket_->SendParts({bytes, message}, timeout);
}

}  // namespace vecosim::cli
