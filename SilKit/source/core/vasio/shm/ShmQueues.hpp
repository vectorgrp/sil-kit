// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>

#include "silkit/participant/exception.hpp"
#include "silkit/util/Span.hpp"

// Queues in shared memory, from one process to another one. Neither side trusts the other: everything that is read from
// shared memory is copied before it is validated, and an invalid value causes a ShmProtocolError.
//
// Positions count since the start of the queue and wrap around at 2^32. The capacities are powers of two.

namespace VSilKit {

//! \brief The other process does not follow the protocol. The connection to it cannot be used anymore.
class ShmProtocolError : public SilKit::SilKitError
{
public:
    using SilKitError::SilKitError;
};

static_assert(sizeof(std::atomic<uint32_t>) == sizeof(uint32_t) && std::atomic<uint32_t>::is_always_lock_free,
              "both processes, possibly built for different architectures, must access the same bytes");

//! \brief An atomic variable that does not share a cache line with others.
struct ShmAtomic
{
    std::atomic<uint32_t> value;
    std::array<uint8_t, 60> padding;
};
static_assert(sizeof(ShmAtomic) == 64, "layout is shared with other processes");


// ================================================================================
//  Message ring
// ================================================================================

//! \brief The shared part of a message ring, besides its data. All zero initially.
struct ShmRingControl
{
    ShmAtomic head;         //!< end of the written records, set by the writer
    ShmAtomic tail;         //!< end of the read records, set by the reader
    ShmAtomic readerSleeps; //!< the reader waits for a doorbell
    ShmAtomic writerSleeps; //!< the writer waits for a doorbell
};
static_assert(sizeof(ShmRingControl) == 256, "layout is shared with other processes");

struct ShmRecordInfo
{
    uint32_t kind;
    uint32_t size;
};

namespace ShmRingDetail {

//! \brief In front of each record.
struct RecordHeader
{
    std::atomic<uint32_t> kind;
    std::atomic<uint32_t> size;
};
static_assert(sizeof(RecordHeader) == 8, "layout is shared with other processes");

constexpr uint32_t RecordAlignment = 8;
//! Fills the space up to the end of the ring, because records are contiguous.
constexpr uint32_t PaddingKind = 0xffffffff;

//! \brief The number of bytes in the ring, including the header.
constexpr auto RecordSize(uint32_t bodySize) -> uint32_t
{
    return (static_cast<uint32_t>(sizeof(RecordHeader)) + bodySize + RecordAlignment - 1) & ~(RecordAlignment - 1);
}

} // namespace ShmRingDetail

/*! \brief Writes records to a message ring. To be used by one thread at a time.
 *
 * The other process is notified with a doorbell, that is by other means than the ring, but only if it sleeps. Ask
 * ConsumeReaderSleeps after having written all available records. Without new records there is no doorbell, otherwise two
 * idle processes would wake up each other forever.
 */
class ShmRingWriter
{
public:
    ShmRingWriter(ShmRingControl* control, uint8_t* data, uint32_t capacity);

    //! \brief Larger records might never fit, depending on the position in the ring.
    static constexpr auto MaximumBodySize(uint32_t capacity) -> uint32_t
    {
        return capacity / 2 - static_cast<uint32_t>(sizeof(ShmRingDetail::RecordHeader));
    }

    /*! \brief Append a record that consists of all parts.
     *
     * \param kind Any value but 0xffffffff.
     * \return False if the ring is full. The reader will ring the doorbell once it has made progress, try again then.
     */
    auto TryWrite(uint32_t kind, std::initializer_list<SilKit::Util::Span<const uint8_t>> parts) -> bool;

    //! \brief True if the reader has read all records, and waits for a doorbell.
    auto IsReaderIdle() const -> bool;

    //! \brief True if the reader has to be woken up. Then it is up to the caller to do that.
    auto ConsumeReaderSleeps() -> bool;
    //! \brief Like ConsumeReaderSleeps, but the reader still has to be woken up.
    auto ReaderSleeps() -> bool;

private:
    auto HasSpaceFor(uint32_t size) -> bool;
    void WriteHeader(uint32_t offset, uint32_t kind, uint32_t size);

    ShmRingControl* _control;
    uint8_t* _data;
    uint32_t _capacity;
    uint32_t _head{0};
    uint32_t _knownTail{0};
    bool _hasNews{false}; //!< records the reader may not know about
};

//! \brief Reads records from a message ring. To be used by one thread at a time.
class ShmRingReader
{
public:
    ShmRingReader(ShmRingControl* control, const uint8_t* data, uint32_t capacity);

    //! \brief Describe the next record, if there is one.
    auto Peek() -> std::optional<ShmRecordInfo>;

    /*! \brief Copy the body of the record that Peek returned, and remove it from the ring.
     *
     * \param body Has the size that Peek returned.
     */
    void Read(SilKit::Util::Span<uint8_t> body);

    //! \brief Request a doorbell for the next record. Returns false if there already is one, which must be read first.
    auto PrepareToSleep() -> bool;

    //! \brief The opposite of PrepareToSleep, to be called by a sleeping reader that was not woken up by a doorbell.
    void StayAwake();

    //! \brief True if the writer waits for space, and has to be woken up. Then it is up to the caller to do that.
    auto ConsumeWriterSleeps() -> bool;
    //! \brief Like ConsumeWriterSleeps, but the writer still has to be woken up.
    auto WriterSleeps() -> bool;

private:
    void Advance(uint32_t size);

    ShmRingControl* _control;
    const uint8_t* _data;
    uint32_t _capacity;
    uint32_t _tail{0};
    uint32_t _knownHead{0};
    std::optional<ShmRecordInfo> _current;
    bool _hasNews{false}; //!< space the writer may not know about
};


// ================================================================================
//  Index queue
// ================================================================================

//! \brief The shared part of an index queue, besides its entries. All zero initially.
struct ShmIndexQueueControl
{
    ShmAtomic head;
    ShmAtomic tail;
};

//! \brief Writes numbers to a queue. To be used by one thread at a time.
class ShmIndexQueueWriter
{
public:
    ShmIndexQueueWriter(ShmIndexQueueControl* control, std::atomic<uint32_t>* entries, uint32_t capacity);

    //! \brief Append a number. Returns false if the queue is full.
    auto TryPush(uint32_t index) -> bool;

private:
    ShmIndexQueueControl* _control;
    std::atomic<uint32_t>* _entries;
    uint32_t _capacity;
    uint32_t _head{0};
};

//! \brief Reads numbers from a queue. To be used by one thread at a time.
class ShmIndexQueueReader
{
public:
    ShmIndexQueueReader(ShmIndexQueueControl* control, const std::atomic<uint32_t>* entries, uint32_t capacity);

    //! \brief Remove the next number. It may have any value, because it comes from the other process.
    auto TryPop() -> std::optional<uint32_t>;

private:
    ShmIndexQueueControl* _control;
    const std::atomic<uint32_t>* _entries;
    uint32_t _capacity;
    uint32_t _tail{0};
};

} // namespace VSilKit
