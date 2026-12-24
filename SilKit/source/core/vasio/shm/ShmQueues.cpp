// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/shm/ShmQueues.hpp"

#include <cstring>
#include <utility>

#include "util/Assert.hpp"

namespace VSilKit {

using namespace ShmRingDetail;

namespace {

constexpr auto IsPowerOfTwo(uint32_t value) -> bool
{
    return value != 0 && (value & (value - 1)) == 0;
}

// If both sides do this, at least one of them sees the change of the other one:
//   sleeping side: set the flag,   fence, look for changes
//   active side:   make a change,  fence, look at the flag
void FullFence()
{
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

auto IsFlagSet(const ShmAtomic& flag) -> bool
{
    FullFence();
    return flag.value.load(std::memory_order_relaxed) != 0;
}

auto ConsumeFlag(ShmAtomic& flag) -> bool
{
    // NB: reading first is much cheaper, and the flag is rarely set
    return IsFlagSet(flag) && flag.value.exchange(0, std::memory_order_relaxed) != 0;
}

} // namespace


// ================================================================================
//  ShmRingWriter
// ================================================================================

ShmRingWriter::ShmRingWriter(ShmRingControl* control, uint8_t* data, uint32_t capacity)
    : _control{control}
    , _data{data}
    , _capacity{capacity}
{
    SILKIT_ASSERT(IsPowerOfTwo(capacity) && capacity >= 64 && capacity <= (1u << 30));
}

auto ShmRingWriter::TryWrite(uint32_t kind, std::initializer_list<SilKit::Util::Span<const uint8_t>> parts) -> bool
{
    size_t bodySize{0};
    for (const auto& part : parts)
    {
        bodySize += part.size();
    }
    SILKIT_ASSERT(kind != PaddingKind && bodySize <= MaximumBodySize(_capacity));

    const auto recordSize = RecordSize(static_cast<uint32_t>(bodySize));
    const auto offset = _head & (_capacity - 1);
    const auto sizeUntilEnd = _capacity - offset;
    const auto paddingSize = recordSize > sizeUntilEnd ? sizeUntilEnd : 0;

    if (!HasSpaceFor(paddingSize + recordSize))
    {
        _control->writerSleeps.value.store(1, std::memory_order_relaxed);
        FullFence();
        if (!HasSpaceFor(paddingSize + recordSize))
        {
            return false;
        }
        _control->writerSleeps.value.store(0, std::memory_order_relaxed);
    }

    if (paddingSize > 0)
    {
        // NB: the header always fits, because of the alignment of the records
        WriteHeader(offset, PaddingKind, paddingSize - static_cast<uint32_t>(sizeof(RecordHeader)));
        _head += paddingSize;
    }

    const auto recordOffset = _head & (_capacity - 1);
    WriteHeader(recordOffset, kind, static_cast<uint32_t>(bodySize));
    auto* body = _data + recordOffset + sizeof(RecordHeader);
    for (const auto& part : parts)
    {
        if (!part.empty())
        {
            std::memcpy(body, part.data(), part.size());
            body += part.size();
        }
    }

    _head += recordSize;
    _control->head.value.store(_head, std::memory_order_release);
    _hasNews = true;
    return true;
}

auto ShmRingWriter::IsReaderIdle() const -> bool
{
    return _control->tail.value.load(std::memory_order_acquire) == _head
           && _control->readerSleeps.value.load(std::memory_order_relaxed) != 0;
}

auto ShmRingWriter::ConsumeReaderSleeps() -> bool
{
    return std::exchange(_hasNews, false) && ConsumeFlag(_control->readerSleeps);
}

auto ShmRingWriter::ReaderSleeps() -> bool
{
    // NB: a reader that is awake now sees the news before it sleeps
    _hasNews = _hasNews && IsFlagSet(_control->readerSleeps);
    return _hasNews;
}

auto ShmRingWriter::HasSpaceFor(uint32_t size) -> bool
{
    if (_capacity - (_head - _knownTail) >= size)
    {
        return true;
    }

    const auto tail = _control->tail.value.load(std::memory_order_acquire);
    if (_head - tail > _head - _knownTail)
    {
        throw ShmProtocolError{"The read position of a shared memory ring is invalid"};
    }
    _knownTail = tail;

    return _capacity - (_head - _knownTail) >= size;
}

void ShmRingWriter::WriteHeader(uint32_t offset, uint32_t kind, uint32_t size)
{
    auto* header = reinterpret_cast<RecordHeader*>(_data + offset);
    header->kind.store(kind, std::memory_order_relaxed);
    header->size.store(size, std::memory_order_relaxed);
}


// ================================================================================
//  ShmRingReader
// ================================================================================

ShmRingReader::ShmRingReader(ShmRingControl* control, const uint8_t* data, uint32_t capacity)
    : _control{control}
    , _data{data}
    , _capacity{capacity}
{
    SILKIT_ASSERT(IsPowerOfTwo(capacity) && capacity >= 64 && capacity <= (1u << 30));
}

auto ShmRingReader::Peek() -> std::optional<ShmRecordInfo>
{
    while (!_current.has_value())
    {
        if (_knownHead == _tail)
        {
            const auto head = _control->head.value.load(std::memory_order_acquire);
            if (head == _tail)
            {
                return std::nullopt;
            }
            if (head - _tail > _capacity || (head - _tail) % RecordAlignment != 0)
            {
                throw ShmProtocolError{"The write position of a shared memory ring is invalid"};
            }
            _knownHead = head;
        }

        const auto available = _knownHead - _tail;
        const auto offset = _tail & (_capacity - 1);
        const auto sizeUntilEnd = _capacity - offset;

        // NB: read exactly once, the other process may change it at any time
        const auto* header = reinterpret_cast<const RecordHeader*>(_data + offset);
        const ShmRecordInfo info{header->kind.load(std::memory_order_relaxed),
                                 header->size.load(std::memory_order_relaxed)};

        if (info.size > _capacity || RecordSize(info.size) > available || RecordSize(info.size) > sizeUntilEnd)
        {
            throw ShmProtocolError{"The size of a record in a shared memory ring is invalid"};
        }

        if (info.kind == PaddingKind)
        {
            Advance(RecordSize(info.size));
            continue;
        }
        _current = info;
    }
    return _current;
}

void ShmRingReader::Read(SilKit::Util::Span<uint8_t> body)
{
    SILKIT_ASSERT(_current.has_value() && body.size() == _current->size);

    if (!body.empty())
    {
        std::memcpy(body.data(), _data + (_tail & (_capacity - 1)) + sizeof(RecordHeader), body.size());
    }
    Advance(RecordSize(_current->size));
    _current.reset();
}

auto ShmRingReader::PrepareToSleep() -> bool
{
    if (_current.has_value() || _knownHead != _tail)
    {
        return false;
    }

    _control->readerSleeps.value.store(1, std::memory_order_relaxed);
    FullFence();
    if (_control->head.value.load(std::memory_order_relaxed) == _tail)
    {
        return true;
    }
    _control->readerSleeps.value.store(0, std::memory_order_relaxed);
    return false;
}

void ShmRingReader::StayAwake()
{
    _control->readerSleeps.value.store(0, std::memory_order_relaxed);
}

auto ShmRingReader::ConsumeWriterSleeps() -> bool
{
    return std::exchange(_hasNews, false) && ConsumeFlag(_control->writerSleeps);
}

auto ShmRingReader::WriterSleeps() -> bool
{
    _hasNews = _hasNews && IsFlagSet(_control->writerSleeps);
    return _hasNews;
}

void ShmRingReader::Advance(uint32_t size)
{
    _tail += size;
    _control->tail.value.store(_tail, std::memory_order_release);
    _hasNews = true;
}


// ================================================================================
//  Index queue
// ================================================================================

ShmIndexQueueWriter::ShmIndexQueueWriter(ShmIndexQueueControl* control, std::atomic<uint32_t>* entries,
                                         uint32_t capacity)
    : _control{control}
    , _entries{entries}
    , _capacity{capacity}
{
    SILKIT_ASSERT(IsPowerOfTwo(capacity));
}

auto ShmIndexQueueWriter::TryPush(uint32_t index) -> bool
{
    if (_head - _control->tail.value.load(std::memory_order_acquire) >= _capacity)
    {
        return false;
    }
    _entries[_head & (_capacity - 1)].store(index, std::memory_order_relaxed);
    _control->head.value.store(++_head, std::memory_order_release);
    return true;
}

ShmIndexQueueReader::ShmIndexQueueReader(ShmIndexQueueControl* control, const std::atomic<uint32_t>* entries,
                                         uint32_t capacity)
    : _control{control}
    , _entries{entries}
    , _capacity{capacity}
{
    SILKIT_ASSERT(IsPowerOfTwo(capacity));
}

auto ShmIndexQueueReader::TryPop() -> std::optional<uint32_t>
{
    const auto head = _control->head.value.load(std::memory_order_acquire);
    if (head == _tail)
    {
        return std::nullopt;
    }
    if (head - _tail > _capacity)
    {
        throw ShmProtocolError{"The write position of a shared memory queue is invalid"};
    }

    const auto index = _entries[_tail & (_capacity - 1)].load(std::memory_order_relaxed);
    _control->tail.value.store(++_tail, std::memory_order_release);
    return index;
}

} // namespace VSilKit
