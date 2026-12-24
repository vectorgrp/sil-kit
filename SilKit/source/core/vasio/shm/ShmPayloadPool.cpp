// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/shm/ShmPayloadPool.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <utility>

#include "silkit/participant/exception.hpp"

#include "core/vasio/shm/SharedMemorySegment.hpp"

namespace VSilKit {

namespace {

constexpr size_t MinimumChunkSize = 1024;
//! The first segment for a size is small, because many different sizes may be in use. The next ones double the memory.
constexpr size_t InitialSegmentSize = 256 * 1024;
constexpr size_t MaximumSegmentSize = 4 * 1024 * 1024;
constexpr size_t MinimumChunksPerSegment = 2;

//! After a segment could not be created, because creating one is expensive, also if it fails.
constexpr std::chrono::seconds RetryDelay{1};

/*! \brief Round up to one of four sizes between two powers of two, which wastes at most a quarter of the chunk.
 *
 * All of them are multiples of the size of a cache line.
 */
auto ToChunkSize(size_t size) -> size_t
{
    size_t powerOfTwo{MinimumChunkSize};
    if (size <= powerOfTwo)
    {
        return powerOfTwo;
    }
    while (powerOfTwo < size - powerOfTwo)
    {
        powerOfTwo *= 2;
    }
    const auto step = powerOfTwo / 4;
    return (size + step - 1) / step * step;
}

} // namespace


struct ShmPayloadPool::Segment
{
    Segment(uint32_t segmentId, SharedMemorySegment&& sharedMemory, size_t sizeOfChunk, size_t numberOfChunks,
            std::shared_ptr<std::atomic<size_t>> sizeOfAllSegments)
        : id{segmentId}
        , memory{std::move(sharedMemory)}
        , chunkSize{sizeOfChunk}
        , chunkCount{numberOfChunks}
        , mappedSize{std::move(sizeOfAllSegments)}
    {
        freeChunks.reserve(chunkCount);
        for (auto chunk = chunkCount; chunk > 0; --chunk)
        {
            freeChunks.push_back(static_cast<uint32_t>(chunk - 1));
        }
    }

    ~Segment()
    {
        *mappedSize -= memory.Size();
    }

    Segment(const Segment&) = delete;
    auto operator=(const Segment&) -> Segment& = delete;

    const uint32_t id;
    const SharedMemorySegment memory;
    const size_t chunkSize;
    const size_t chunkCount;
    const std::shared_ptr<std::atomic<size_t>> mappedSize;

    //! Protected by the mutex of the state. The most recently used chunk is last, it is likely to be in the cache.
    std::vector<uint32_t> freeChunks;
};

//! Shared with the payloads, which may be released after the pool was destroyed.
struct ShmPayloadPool::State
{
    std::mutex mutex;
    std::map<uint32_t, std::shared_ptr<Segment>> segments;
    std::vector<std::weak_ptr<IShmPayloadHolder>> holders;
    uint32_t nextSegmentId{0};
    std::chrono::steady_clock::time_point nextCreationAllowedAt{};

    size_t maximumSize{0};
    //! Includes segments that are being created. Outlives the state, for segments that do.
    std::shared_ptr<std::atomic<size_t>> mappedSize{std::make_shared<std::atomic<size_t>>(0)};
    std::atomic<uint64_t> heapFallbackCount{0};
    //! Starts at one, so that zero can stand for never having looked.
    std::atomic<uint64_t> version{1};

    static auto TryUseFreeChunk(const std::shared_ptr<State>& self, size_t chunkSize,
                                size_t size) -> std::optional<PayloadBuffer>;
    void ReleaseReturnedPayloads();
    auto CreateSegment(size_t chunkSize) -> bool;
};


auto ShmPayloadPool::State::TryUseFreeChunk(const std::shared_ptr<State>& self, size_t chunkSize,
                                            size_t size) -> std::optional<PayloadBuffer>
{
    std::unique_lock<std::mutex> lock{self->mutex};
    for (const auto& entry : self->segments)
    {
        if (entry.second->chunkSize != chunkSize || entry.second->freeChunks.empty())
        {
            continue;
        }

        // NB: not a reference, because the segment may be retired as soon as the lock is released
        auto segment = entry.second;
        const auto chunk = segment->freeChunks.back();
        segment->freeChunks.pop_back();
        lock.unlock();

        const SilKit::Util::Span<uint8_t> bytes{segment->memory.Data() + chunk * chunkSize, size};
        std::shared_ptr<const void> owner{bytes.data(), [self, segment = std::move(segment), chunk](const void*) {
            std::lock_guard<std::mutex> releaseLock{self->mutex};
            segment->freeChunks.push_back(chunk);
        }};
        return PayloadBuffer{std::move(owner), bytes};
    }
    return std::nullopt;
}

void ShmPayloadPool::State::ReleaseReturnedPayloads()
{
    std::vector<std::shared_ptr<IShmPayloadHolder>> currentHolders;
    {
        std::lock_guard<std::mutex> lock{mutex};
        for (auto it = holders.begin(); it != holders.end();)
        {
            if (auto holder = it->lock())
            {
                currentHolders.push_back(std::move(holder));
                ++it;
            }
            else
            {
                it = holders.erase(it);
            }
        }
    }

    // NB: without the lock, because releasing a payload locks the mutex
    for (const auto& holder : currentHolders)
    {
        holder->ReleaseReturnedPayloads();
    }
}

auto ShmPayloadPool::State::CreateSegment(size_t chunkSize) -> bool
{
    // NB: destroyed after the lock is released, because unmapping memory is slow
    std::vector<std::shared_ptr<Segment>> unusedSegments;
    size_t chunkCount{0};
    uint32_t id{0};
    {
        std::lock_guard<std::mutex> lock{mutex};
        if (std::chrono::steady_clock::now() < nextCreationAllowedAt)
        {
            return false;
        }

        // make space by removing segments for other sizes that are not used at all
        size_t unusedSize{0};
        const auto fits = [&](size_t size) {
            const auto usedSize = mappedSize->load() - unusedSize;
            return usedSize <= maximumSize && size <= maximumSize - usedSize;
        };

        size_t sizeForSameChunks{0};
        for (const auto& entry : segments)
        {
            if (entry.second->chunkSize == chunkSize)
            {
                sizeForSameChunks += entry.second->memory.Size();
            }
        }
        const auto preferredSize = std::min(std::max(sizeForSameChunks, InitialSegmentSize), MaximumSegmentSize);
        chunkCount = std::max(preferredSize / chunkSize, MinimumChunksPerSegment);

        for (auto it = segments.begin(); it != segments.end() && !fits(chunkCount * chunkSize);)
        {
            if (it->second->freeChunks.size() == it->second->chunkCount)
            {
                unusedSize += it->second->memory.Size();
                unusedSegments.push_back(std::move(it->second));
                it = segments.erase(it);
                ++version;
            }
            else
            {
                ++it;
            }
        }
        while (chunkCount > 0 && !fits(chunkCount * chunkSize))
        {
            chunkCount /= 2;
        }
        if (chunkCount == 0)
        {
            return false;
        }

        id = nextSegmentId++;
        *mappedSize += chunkCount * chunkSize;
    }
    unusedSegments.clear();

    const auto size = chunkCount * chunkSize;
    try
    {
        auto memory = SharedMemorySegment::Create(size);
        auto segment = std::make_shared<Segment>(id, std::move(memory), chunkSize, chunkCount, mappedSize);

        std::lock_guard<std::mutex> lock{mutex};
        segments.emplace(id, std::move(segment));
        ++version;
        return true;
    }
    catch (const SilKit::SilKitError&)
    {
        *mappedSize -= size;

        std::lock_guard<std::mutex> lock{mutex};
        nextCreationAllowedAt = std::chrono::steady_clock::now() + RetryDelay;
        return false;
    }
}


ShmPayloadPool::ShmPayloadPool(size_t maximumSize)
    : _state{std::make_shared<State>()}
{
    _state->maximumSize = maximumSize;
}

ShmPayloadPool::~ShmPayloadPool()
{
    // NB: payloads that are still in use refer to the state, which must not keep unused segments
    decltype(_state->segments) segments;
    std::lock_guard<std::mutex> lock{_state->mutex};
    segments.swap(_state->segments);
}

auto ShmPayloadPool::Allocate(size_t size) -> PayloadBuffer
{
    if (size < MinimumSharedSize)
    {
        return _heap.Allocate(size);
    }
    if (auto buffer = TryAllocate(size))
    {
        return std::move(*buffer);
    }
    ++_state->heapFallbackCount;
    return _heap.Allocate(size);
}

auto ShmPayloadPool::TryAllocate(size_t size) -> std::optional<PayloadBuffer>
{
    if (size > _state->maximumSize)
    {
        return std::nullopt;
    }
    const auto chunkSize = ToChunkSize(size);

    if (auto buffer = State::TryUseFreeChunk(_state, chunkSize, size))
    {
        return buffer;
    }

    _state->ReleaseReturnedPayloads();
    if (auto buffer = State::TryUseFreeChunk(_state, chunkSize, size))
    {
        return buffer;
    }

    if (!_state->CreateSegment(chunkSize))
    {
        return std::nullopt;
    }
    return State::TryUseFreeChunk(_state, chunkSize, size);
}

auto ShmPayloadPool::Locate(SilKit::Util::Span<const uint8_t> bytes) const -> std::optional<ShmPayloadLocation>
{
    const auto address = reinterpret_cast<uintptr_t>(bytes.data());

    std::lock_guard<std::mutex> lock{_state->mutex};
    for (const auto& entry : _state->segments)
    {
        const auto& memory = entry.second->memory;
        const auto start = reinterpret_cast<uintptr_t>(memory.Data());
        if (address >= start && address - start < memory.Size() && bytes.size() <= memory.Size() - (address - start))
        {
            return ShmPayloadLocation{entry.first, address - start};
        }
    }
    return std::nullopt;
}

auto ShmPayloadPool::Segments() const -> std::vector<ShmSegmentInfo>
{
    std::lock_guard<std::mutex> lock{_state->mutex};

    std::vector<ShmSegmentInfo> result;
    result.reserve(_state->segments.size());
    for (const auto& entry : _state->segments)
    {
        result.push_back({entry.first, entry.second->memory.Name(), entry.second->memory.Size()});
    }
    return result;
}

auto ShmPayloadPool::Version() const -> uint64_t
{
    return _state->version;
}

void ShmPayloadPool::Retire(uint32_t segmentId)
{
    std::shared_ptr<Segment> segment;

    std::lock_guard<std::mutex> lock{_state->mutex};
    const auto it = _state->segments.find(segmentId);
    if (it != _state->segments.end())
    {
        segment = std::move(it->second);
        _state->segments.erase(it);
        ++_state->version;
    }
}

void ShmPayloadPool::AddHolder(std::weak_ptr<IShmPayloadHolder> holder)
{
    std::lock_guard<std::mutex> lock{_state->mutex};
    _state->holders.push_back(std::move(holder));
}

auto ShmPayloadPool::MappedSize() const -> size_t
{
    return *_state->mappedSize;
}

auto ShmPayloadPool::HeapFallbackCount() const -> uint64_t
{
    return _state->heapFallbackCount;
}

} // namespace VSilKit
