// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_MESSAGE_ARENA_POOL_H_
#define VECOSIM_OSI_MESSAGE_ARENA_POOL_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <vector>

#include "osi_sensordata.pb.h"

#include "osi/osi_message_type.h"

namespace vecosim::osi {

/// The limits of a MessageArenaPool.
struct ArenaPoolLimits {
    std::size_t minimum_block_size = std::size_t {1} << 20U;  ///< Smallest block, also the block before any message was parsed.
    std::size_t maximum_block_size = std::size_t {1} << 30U;  ///< Largest block; a larger message continues on the heap.
    std::size_t maximum_idle_blocks = 2;                      ///< Most blocks kept while no message uses them.
    std::size_t size_history = 8;                             ///< Number of recent messages the block size is learned from.
};

/**
 * @brief A thread-safe pool of memory blocks for protobuf arenas, into which OSI messages are parsed and normalized.
 *
 * A large message such as a lidar SensorData with hundreds of thousands of detections takes hundreds of megabytes once
 * parsed. Parsed onto the heap and released on another thread (the GUI's), that memory goes back to the operating
 * system, and every new message faults it in again, which costs several times the parsing itself. A message parsed by
 * Parse() lives on an arena whose initial block comes from this pool and returns to it when the last reference to the
 * message is released, on any thread, so the memory of the next message is already in place.
 *
 * The block size is learned: the largest space used by the recent messages (ArenaPoolLimits::size_history) plus 10 %,
 * rounded up to whole MiB, within the limits. Idle blocks that are smaller than that are dropped; so are blocks beyond
 * ArenaPoolLimits::maximum_idle_blocks and blocks more than twice the learned size. One pool per stream lets every
 * stream learn its own size, so small messages such as ground truth take small blocks.
 *
 * Idle blocks stay with the pool until it and all its messages are released, so the pool of a large stream keeps up to
 * ArenaPoolLimits::maximum_idle_blocks blocks of its learned size in addition to the messages in use.
 *
 * Owned through a std::shared_ptr (Create()); every parsed message holds the pool, so messages may outlive the pool's
 * owner.
 */
class MessageArenaPool : public std::enable_shared_from_this<MessageArenaPool> {
    struct Key {};

   public:
    /**
     * @brief Creates a pool.
     * @param limits The limits; a maximum block size below the minimum is raised to it.
     * @return The pool.
     */
    static std::shared_ptr<MessageArenaPool> Create(ArenaPoolLimits limits = {});

    /**
     * @brief Constructs a pool; only through Create().
     * @param key Restricts construction to Create().
     * @param limits The limits.
     */
    MessageArenaPool(Key key, ArenaPoolLimits limits);

    /**
     * @brief Parses a serialized OSI message into a block of the pool and normalizes it into a SensorData, as
     * ParseNormalized() does. Thread-safe.
     * @param data Serialized message.
     * @param size Size of the serialized message in bytes.
     * @param type Type of the serialized message.
     * @return The normalized message, which owns its arena and block; nullptr if the data cannot be parsed or the type
     * is not displayable (IsDisplayable()).
     */
    [[nodiscard]] std::shared_ptr<const osi3::SensorData> Parse(const char* data, std::size_t size, OsiMessageType type);

    /// @return The size of the next block, learned from the recent messages. Thread-safe.
    [[nodiscard]] std::size_t BlockSize() const;

    /// @return The number of idle blocks. Thread-safe.
    [[nodiscard]] std::size_t IdleBlocks() const;

    /// @return The number of blocks allocated since the pool was created; a reused block does not count. Thread-safe.
    [[nodiscard]] std::uint64_t AllocatedBlocks() const;

   private:
    /// A block of memory for an arena's initial block.
    struct Block {
        std::unique_ptr<char[]> memory;  // NOLINT(cppcoreguidelines-avoid-c-arrays): raw memory handed to the arena
        std::size_t size = 0;
    };

    class Lease;
    class Holder;

    Block Acquire();
    void Release(Block block);
    void Learn(std::uint64_t space_used);
    [[nodiscard]] std::size_t BlockSizeLocked() const;

    ArenaPoolLimits limits_;  // not changed after construction

    mutable std::mutex mutex_;
    std::vector<Block> idle_;
    std::deque<std::uint64_t> recent_sizes_;
    std::uint64_t allocated_blocks_ = 0;
};

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_MESSAGE_ARENA_POOL_H_
