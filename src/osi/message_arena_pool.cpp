// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/message_arena_pool.h"

#include <algorithm>
#include <utility>

#include "osi/arena_message.h"
#include "osi/osi_normalization.h"

#include <google/protobuf/arena.h>

namespace vecosim::osi {

namespace {

// Blocks are whole MiB.
constexpr std::uint64_t kBlockGranularity = std::uint64_t {1} << 20U;

// Headroom on the largest recent message, in percent.
constexpr std::uint64_t kHeadroomPercent = 10;
constexpr std::uint64_t kPercent = 100;

// Largest block an arena allocates on the heap once its initial block is full.
constexpr std::size_t kMaximumHeapBlockSize = std::size_t {64} << 20U;

// An idle block more than this many times the learned size wastes memory and is dropped.
constexpr std::size_t kMaximumOversize = 2;

}  // namespace

/// A block lent to one arena: returned to the pool when the lease ends, on whichever thread that happens.
class MessageArenaPool::Lease {
   public:
    Lease(std::shared_ptr<MessageArenaPool> pool, Block block) : pool_(std::move(pool)), block_(std::move(block)) {}

    ~Lease() {
        try {
            pool_->Release(std::move(block_));
        } catch (...) {  // NOLINT(bugprone-empty-catch): a destructor must not throw; the block is then freed instead of kept
        }
    }

    Lease(const Lease&) = delete;
    Lease(Lease&&) = delete;
    Lease& operator=(const Lease&) = delete;
    Lease& operator=(Lease&&) = delete;

    /// @return The options of an arena whose initial block is the lent one.
    [[nodiscard]] google::protobuf::ArenaOptions ArenaOptions() const {
        google::protobuf::ArenaOptions options;
        options.initial_block = block_.memory.get();
        options.initial_block_size = block_.size;
        options.max_block_size = kMaximumHeapBlockSize;
        return options;
    }

   private:
    std::shared_ptr<MessageArenaPool> pool_;
    Block block_;
};

/**
 * Owns the arena of one message and the lease of its initial block; held by the control block of the message's
 * shared_ptr. Members are destroyed in reverse order: the arena first, then the lease returns the block.
 */
class MessageArenaPool::Holder {
   public:
    Holder(std::shared_ptr<MessageArenaPool> pool, Block block) : lease_(std::move(pool), std::move(block)), arena_(lease_.ArenaOptions()) {}

    google::protobuf::Arena& Arena() { return arena_; }

   private:
    Lease lease_;                    // destroyed last
    google::protobuf::Arena arena_;  // destroyed first, while its initial block is still lent
};

std::shared_ptr<MessageArenaPool> MessageArenaPool::Create(const ArenaPoolLimits limits) { return std::make_shared<MessageArenaPool>(Key {}, limits); }

MessageArenaPool::MessageArenaPool(Key /*key*/, ArenaPoolLimits limits)
    : limits_([&limits] {
          limits.minimum_block_size = std::max<std::size_t>(limits.minimum_block_size, 1);
          limits.maximum_block_size = std::max(limits.maximum_block_size, limits.minimum_block_size);
          limits.size_history = std::max<std::size_t>(limits.size_history, 1);
          return limits;
      }()) {}

std::shared_ptr<const osi3::SensorData> MessageArenaPool::Parse(const char* data, const std::size_t size, const OsiMessageType type) {
    if (!IsDisplayable(type)) {
        return nullptr;
    }
    auto holder = std::make_shared<Holder>(shared_from_this(), Acquire());
    auto* sensor_data = CreateArenaMessage<osi3::SensorData>(holder->Arena());
    if (!ParseNormalizedInto(*sensor_data, data, size, type)) {
        return nullptr;
    }
    Learn(holder->Arena().SpaceUsed());
    // Aliasing constructor: the message shares the holder's control block, which owns the arena and its block.
    return {holder, sensor_data};
}

std::size_t MessageArenaPool::BlockSize() const {
    const std::lock_guard lock(mutex_);
    return BlockSizeLocked();
}

std::size_t MessageArenaPool::IdleBlocks() const {
    const std::lock_guard lock(mutex_);
    return idle_.size();
}

std::uint64_t MessageArenaPool::AllocatedBlocks() const {
    const std::lock_guard lock(mutex_);
    return allocated_blocks_;
}

MessageArenaPool::Block MessageArenaPool::Acquire() {
    std::vector<Block> dropped;  // freed after the lock is released
    std::size_t size = 0;
    {
        const std::lock_guard lock(mutex_);
        size = BlockSizeLocked();
        const auto unsuitable = [size](const Block& block) { return block.size < size || block.size > kMaximumOversize * size; };
        for (auto& block : idle_) {
            if (unsuitable(block)) {
                dropped.push_back(std::move(block));
            }
        }
        idle_.erase(std::remove_if(idle_.begin(), idle_.end(), [](const Block& block) { return !block.memory; }), idle_.end());
        if (!idle_.empty()) {
            Block block = std::move(idle_.back());
            idle_.pop_back();
            return block;
        }
        ++allocated_blocks_;
    }
    return Block {std::make_unique<char[]>(size), size};  // NOLINT(cppcoreguidelines-avoid-c-arrays): raw memory for the arena
}

void MessageArenaPool::Release(Block block) {
    Block dropped;  // freed after the lock is released
    {
        const std::lock_guard lock(mutex_);
        const std::size_t size = BlockSizeLocked();
        if (block.size >= size && block.size <= kMaximumOversize * size && idle_.size() < limits_.maximum_idle_blocks) {
            idle_.push_back(std::move(block));
        } else {
            dropped = std::move(block);
        }
    }
}

void MessageArenaPool::Learn(const std::uint64_t space_used) {
    const std::lock_guard lock(mutex_);
    recent_sizes_.push_back(space_used);
    while (recent_sizes_.size() > limits_.size_history) {
        recent_sizes_.pop_front();
    }
}

std::size_t MessageArenaPool::BlockSizeLocked() const {
    if (recent_sizes_.empty()) {
        return limits_.minimum_block_size;
    }
    const std::uint64_t largest = *std::max_element(recent_sizes_.begin(), recent_sizes_.end());
    const std::uint64_t maximum = limits_.maximum_block_size;
    if (largest >= maximum) {
        return limits_.maximum_block_size;
    }
    const std::uint64_t with_headroom = std::min(maximum, largest + largest / kPercent * kHeadroomPercent + (largest % kPercent) * kHeadroomPercent / kPercent);
    const std::uint64_t rounded = std::min(maximum, (with_headroom + kBlockGranularity - 1) / kBlockGranularity * kBlockGranularity);
    return std::max(limits_.minimum_block_size, static_cast<std::size_t>(rounded));
}

}  // namespace vecosim::osi
