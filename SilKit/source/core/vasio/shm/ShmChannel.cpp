// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/shm/ShmChannel.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <random>
#include <utility>

#include "silkit/participant/exception.hpp"

#include "util/Assert.hpp"

namespace VSilKit {

using ByteSpan = SilKit::Util::Span<const uint8_t>;

namespace {

// ================================================================================
//  Layout of the shared memory and the records. Change LayoutVersion with any of it.
// ================================================================================

constexpr uint32_t LayoutVersion = 1;
constexpr uint32_t RingCapacity = 128 * 1024;
//! The number of payloads that a receiver can use at the same time, further ones are sent through the socket.
constexpr uint32_t SlotCount = 4096;

struct Direction
{
    ShmRingControl ringControl;
    ShmIndexQueueControl returnedControl;
    std::array<std::atomic<uint32_t>, SlotCount> returnedSlots;
    std::array<uint8_t, RingCapacity> ring;
};
static_assert(sizeof(Direction) == 256 + 128 + 4 * SlotCount + RingCapacity, "layout is shared with other processes");

namespace RecordKind {
//! A message, including its payload.
constexpr uint32_t Message = 1;
//! ReferenceRecord, then the message without its payload.
constexpr uint32_t Reference = 2;
//! Empty. The next message arrives through the socket.
constexpr uint32_t MessagesInSocket = 3;
//! SegmentRecord, then the name of a payload segment of the sender.
constexpr uint32_t SegmentOffer = 4;
//! SegmentRecord. The receiver can read the segment.
constexpr uint32_t SegmentAccept = 5;
//! SegmentRecord. The receiver cannot read the segment.
constexpr uint32_t SegmentReject = 6;
//! SegmentRecord. The segment will not be referenced anymore.
constexpr uint32_t SegmentWithdraw = 7;
} // namespace RecordKind

struct ReferenceRecord
{
    uint64_t offset;
    uint64_t size;
    uint32_t segmentId;
    uint32_t slot;
    uint32_t payloadPos;
    uint32_t reserved;
};
static_assert(sizeof(ReferenceRecord) == 32, "layout is shared with other processes");

struct SegmentRecord
{
    uint64_t size;
    uint32_t id;
    uint32_t reserved;
};
static_assert(sizeof(SegmentRecord) == 16, "layout is shared with other processes");

//! More than a pool ever creates. Protects against using up the address space.
constexpr size_t MaximumPeerSegments = 4096;

template <typename RecordT>
auto ToBytes(const RecordT& record) -> ByteSpan
{
    return {reinterpret_cast<const uint8_t*>(&record), sizeof(RecordT)};
}

template <typename RecordT>
auto FromBytes(ByteSpan bytes) -> RecordT
{
    if (bytes.size() < sizeof(RecordT))
    {
        throw ShmProtocolError{"A record in a shared memory ring is too short"};
    }
    RecordT record;
    std::memcpy(&record, bytes.data(), sizeof(RecordT));
    return record;
}

} // namespace

struct ShmChannel::Layout
{
    std::array<uint8_t, 16> nonce;
    uint32_t version;
    std::array<uint8_t, 44> padding;
    Direction fromCreator;
    Direction toCreator;
};

//! \brief Returns received payloads to their sender. Any thread may release a payload, also after the channel is gone.
struct ShmChannel::ReceivedPayloads
{
    ReceivedPayloads(SharedMemorySegment connectionSegment, bool isCreator)
        : segment{std::move(connectionSegment)}
        , layout{reinterpret_cast<Layout*>(segment.Data())}
        , outgoing{isCreator ? layout->fromCreator : layout->toCreator}
        , incoming{isCreator ? layout->toCreator : layout->fromCreator}
        , returnedSlots{&incoming.returnedControl, incoming.returnedSlots.data(), SlotCount}
    {
    }

    void Return(uint32_t slot)
    {
        std::lock_guard<std::mutex> lock{mutex};
        // NB: only fails if the sender has reused a slot, and then it is up to the sender what happens
        returnedSlots.TryPush(slot);
    }

    SharedMemorySegment segment;
    Layout* layout;
    Direction& outgoing;
    Direction& incoming;

    std::mutex mutex;
    ShmIndexQueueWriter returnedSlots;
};


// ================================================================================
//  Set up
// ================================================================================

auto ShmChannel::Create(std::shared_ptr<ShmPayloadPool> pool) -> std::shared_ptr<ShmChannel>
{
    auto segment = SharedMemorySegment::Create(sizeof(Layout));

    ShmChannelOffer offer;
    offer.layoutVersion = LayoutVersion;
    offer.segmentName = segment.Name();
    std::random_device randomDevice;
    for (auto& byte : offer.nonce)
    {
        byte = static_cast<uint8_t>(randomDevice());
    }

    auto* layout = reinterpret_cast<Layout*>(segment.Data());
    layout->nonce = offer.nonce;
    layout->version = LayoutVersion;

    std::shared_ptr<ShmChannel> channel{new ShmChannel{std::move(segment), std::move(offer), true, std::move(pool)}};
    channel->_pool->AddHolder(channel);
    return channel;
}

auto ShmChannel::Open(const ShmChannelOffer& offer, std::shared_ptr<ShmPayloadPool> pool) -> std::shared_ptr<ShmChannel>
{
    if (offer.layoutVersion != LayoutVersion)
    {
        throw SilKit::SilKitError{"The layout of the shared memory is not supported"};
    }

    auto segment = SharedMemorySegment::Open(offer.segmentName, sizeof(Layout), SharedMemorySegment::Access::ReadWrite);
    const auto* layout = reinterpret_cast<const Layout*>(segment.Data());
    if (layout->version != LayoutVersion || layout->nonce != offer.nonce)
    {
        throw SilKit::SilKitError{"The shared memory belongs to a different connection"};
    }

    std::shared_ptr<ShmChannel> channel{new ShmChannel{std::move(segment), offer, false, std::move(pool)}};
    channel->_pool->AddHolder(channel);
    return channel;
}

ShmChannel::ShmChannel(SharedMemorySegment segment, ShmChannelOffer offer, bool isCreator,
                       std::shared_ptr<ShmPayloadPool> pool)
    : _offer{std::move(offer)}
    , _isCreator{isCreator}
    , _pool{std::move(pool)}
    , _receivedPayloads{std::make_shared<ReceivedPayloads>(std::move(segment), isCreator)}
    , _writer{&_receivedPayloads->outgoing.ringControl, _receivedPayloads->outgoing.ring.data(), RingCapacity}
    , _reader{&_receivedPayloads->incoming.ringControl, _receivedPayloads->incoming.ring.data(), RingCapacity}
    , _lendings(SlotCount)
    , _returnedSlots{&_receivedPayloads->outgoing.returnedControl, _receivedPayloads->outgoing.returnedSlots.data(),
                     SlotCount}
{
    _freeSlots.reserve(SlotCount);
    for (auto slot = SlotCount; slot > 0; --slot)
    {
        _freeSlots.push_back(slot - 1);
    }
}

ShmChannel::~ShmChannel()
{
    ReleaseReturnedPayloads();

    // The receiver might still read these payloads, so their memory must never be used for another one.
    for (const auto& lending : _lendings)
    {
        if (!lending.payload.empty())
        {
            _pool->Retire(lending.segmentId);
        }
    }
}

auto ShmChannel::GetOffer() const -> const ShmChannelOffer&
{
    return _offer;
}

void ShmChannel::Unlink()
{
    if (_isCreator)
    {
        _receivedPayloads->segment.Unlink();
    }
}


// ================================================================================
//  Sending
// ================================================================================

auto ShmChannel::TrySend(const OutgoingMessage& message) -> SendResult
{
    ThrowIfFailed();
    UpdateOfferedSegments();
    if (!TrySendPendingNotices() || !TryMarkMessagesInSocket(0))
    {
        return SendResult::Full;
    }

    const auto totalSize = message.metadata.size() + message.shared.size();

    if (message.sharedIsPayload && !message.shared.empty() && message.metadata.size() <= MaximumInlineSize)
    {
        auto reference = TryLend(message.shared);
        if (!reference.has_value() && totalSize > MaximumInlineSize)
        {
            // the payload is somewhere else, for example forwarded from another participant
            if (auto copy = _pool->TryAllocate(message.shared.size()))
            {
                reference = TryLend(SharedBytes{std::move(copy->owner), copy->bytes});
                if (reference.has_value())
                {
                    std::memcpy(copy->bytes.data(), message.shared.AsSpan().data(), message.shared.size());
                }
            }
        }

        if (reference.has_value())
        {
            const ReferenceRecord record{reference->location.offset,
                                         message.shared.size(),
                                         reference->location.segmentId,
                                         reference->slot,
                                         static_cast<uint32_t>(message.sharedPos),
                                         0};
            if (_writer.TryWrite(RecordKind::Reference, {ToBytes(record), message.metadata}))
            {
                return SendResult::Sent;
            }
            TakeBack(reference->slot);
            return SendResult::Full;
        }
    }

    if (totalSize <= MaximumInlineSize)
    {
        const auto& metadata = message.metadata;
        const ByteSpan prefix{metadata.data(), message.sharedPos};
        const ByteSpan suffix{metadata.data() + message.sharedPos, metadata.size() - message.sharedPos};
        return _writer.TryWrite(RecordKind::Message, {prefix, message.shared.AsSpan(), suffix}) ? SendResult::Sent
                                                                                                : SendResult::Full;
    }

    return TryMarkMessagesInSocket(1) ? SendResult::UseSocket : SendResult::Full;
}

auto ShmChannel::TrySendDirectly(size_t messageSize) -> bool
{
    ThrowIfFailed();
    if (messageSize > MaximumDirectSize || _unmarkedMessagesInSocket == (std::numeric_limits<uint32_t>::max)() - 1
        || !_writer.IsReaderIdle())
    {
        return false;
    }
    // NB: nothing is written to the shared memory, this is what makes it fast
    ++_unmarkedMessagesInSocket;
    return true;
}

auto ShmChannel::TryMarkMessagesInSocket(uint32_t additionalCount) -> bool
{
    const auto count = _unmarkedMessagesInSocket + additionalCount;
    if (count != 0)
    {
        if (!_writer.TryWrite(RecordKind::MessagesInSocket, {ToBytes(count)}))
        {
            return false;
        }
        _unmarkedMessagesInSocket = 0;
    }
    return true;
}

void ShmChannel::SendPendingNotices()
{
    ThrowIfFailed();
    TrySendPendingNotices();
}

auto ShmChannel::ConsumeNeedsDoorbell() -> bool
{
    // NB: both must be asked, one doorbell is enough for both
    const auto readerSleeps = _writer.ConsumeReaderSleeps();
    const auto writerSleeps = _reader.ConsumeWriterSleeps();
    return readerSleeps || writerSleeps;
}

auto ShmChannel::NeedsDoorbell() -> bool
{
    return _writer.ReaderSleeps() || _reader.WriterSleeps();
}

auto ShmChannel::TryLend(const SharedBytes& payload) -> std::optional<Reference>
{
    const auto location = _pool->Locate(payload.AsSpan());
    if (!location.has_value())
    {
        return std::nullopt;
    }
    const auto it = _ownSegments.find(location->segmentId);
    if (it == _ownSegments.end() || it->second != SegmentState::Accepted)
    {
        return std::nullopt;
    }

    std::lock_guard<std::mutex> lock{_lendingsMutex};
    ReleaseReturnedPayloadsLocked();
    if (_freeSlots.empty())
    {
        return std::nullopt;
    }
    const auto slot = _freeSlots.back();
    _freeSlots.pop_back();
    _lendings[slot] = Lending{payload, location->segmentId};
    return Reference{slot, *location};
}

void ShmChannel::TakeBack(uint32_t slot)
{
    std::lock_guard<std::mutex> lock{_lendingsMutex};
    _lendings[slot] = Lending{};
    _freeSlots.push_back(slot);
}

void ShmChannel::ReleaseReturnedPayloads()
{
    std::lock_guard<std::mutex> lock{_lendingsMutex};
    if (_hasFailed)
    {
        return;
    }
    try
    {
        ReleaseReturnedPayloadsLocked();
    }
    catch (const ShmProtocolError&)
    {
        // This is any thread. The next call on the thread of the channel throws.
        _hasFailed = true;
    }
}

void ShmChannel::ReleaseReturnedPayloadsLocked()
{
    while (const auto slot = _returnedSlots.TryPop())
    {
        if (*slot >= SlotCount || _lendings[*slot].payload.empty())
        {
            throw ShmProtocolError{"A payload was returned that is not in use"};
        }
        _lendings[*slot] = Lending{};
        _freeSlots.push_back(*slot);
    }
}

void ShmChannel::ThrowIfFailed() const
{
    if (_hasFailed)
    {
        throw ShmProtocolError{"A payload was returned that is not in use"};
    }
}

void ShmChannel::UpdateOfferedSegments()
{
    // NB: before the segments, so that a concurrent change is noticed the next time
    const auto version = _pool->Version();
    if (version == _knownPoolVersion)
    {
        return;
    }
    _knownPoolVersion = version;

    const auto segments = _pool->Segments();

    for (auto it = _ownSegments.begin(); it != _ownSegments.end();)
    {
        const auto id = it->first;
        const auto exists =
            std::any_of(segments.begin(), segments.end(), [id](const auto& segment) { return segment.id == id; });
        if (exists)
        {
            ++it;
            continue;
        }
        AddNotice(RecordKind::SegmentWithdraw, id);
        it = _ownSegments.erase(it);
    }

    for (const auto& segment : segments)
    {
        if (!_ownSegments.emplace(segment.id, SegmentState::Offered).second)
        {
            continue;
        }
        AddNotice(RecordKind::SegmentOffer, segment.id, segment.size, segment.name);
    }
}

void ShmChannel::AddNotice(uint32_t kind, uint32_t segmentId, uint64_t segmentSize, const std::string& segmentName)
{
    const SegmentRecord record{segmentSize, segmentId, 0};
    const auto bytes = ToBytes(record);

    Notice notice{kind, {bytes.begin(), bytes.end()}};
    notice.body.insert(notice.body.end(), segmentName.begin(), segmentName.end());
    _pendingNotices.push_back(std::move(notice));
}

auto ShmChannel::TrySendPendingNotices() -> bool
{
    while (!_pendingNotices.empty())
    {
        const auto& notice = _pendingNotices.front();
        if (!_writer.TryWrite(notice.kind, {ByteSpan{notice.body}}))
        {
            return false;
        }
        _pendingNotices.pop_front();
    }
    return true;
}


// ================================================================================
//  Receiving
// ================================================================================

auto ShmChannel::TryReceive(SilKit::Core::ReceiveBlobPool& blobPool) -> std::optional<IncomingMessage>
{
    ThrowIfFailed();

    while (true)
    {
        if (_messagesFromSocketBalance < 0)
        {
            IncomingMessage message;
            message.isInSocket = true;
            return message;
        }

        const auto info = _reader.Peek();
        if (!info.has_value())
        {
            return std::nullopt;
        }

        if (info->kind == RecordKind::MessagesInSocket)
        {
            std::array<uint8_t, sizeof(uint32_t)> bytes{};
            if (info->size != bytes.size())
            {
                throw ShmProtocolError{"A record in a shared memory ring has an unexpected size"};
            }
            _reader.Read(SilKit::Util::Span<uint8_t>{bytes.data(), bytes.size()});
            _messagesFromSocketBalance -= FromBytes<uint32_t>(ByteSpan{bytes.data(), bytes.size()});
            continue;
        }

        // Copied to private memory, because the sender could still change it while it is parsed.
        auto blob = blobPool.Acquire(info->size);
        _reader.Read(SilKit::Util::Span<uint8_t>{blob->data(), info->size});
        const auto record = SharedBytes{std::move(blob)}.Subspan(0, info->size);

        if (info->kind == RecordKind::Message)
        {
            IncomingMessage message;
            message.metadata = record;
            return message;
        }
        if (info->kind == RecordKind::Reference)
        {
            return ReceiveReference(record);
        }
        ReceiveNotice(info->kind, record.AsSpan());
    }
}

void ShmChannel::CountMessageFromSocket()
{
    ++_messagesFromSocketBalance;
}

void ShmChannel::StayAwake()
{
    _reader.StayAwake();
}

auto ShmChannel::PrepareToSleep() -> bool
{
    return _reader.PrepareToSleep();
}

auto ShmChannel::ReceiveReference(const SharedBytes& record) -> IncomingMessage
{
    const auto reference = FromBytes<ReferenceRecord>(record.AsSpan());

    const auto it = _peerSegments.find(reference.segmentId);
    if (it == _peerSegments.end())
    {
        throw ShmProtocolError{"A payload refers to an unknown shared memory segment"};
    }
    const auto& segment = it->second;
    if (reference.offset > segment->Size() || reference.size > segment->Size() - reference.offset
        || reference.slot >= SlotCount || reference.size == 0)
    {
        throw ShmProtocolError{"A payload refers to invalid shared memory"};
    }

    IncomingMessage message;
    message.metadata = record.Subspan(sizeof(ReferenceRecord), record.size() - sizeof(ReferenceRecord));
    message.payloadPos = reference.payloadPos;
    if (message.payloadPos > message.metadata.size())
    {
        throw ShmProtocolError{"The position of a payload in its message is invalid"};
    }

    const ByteSpan bytes{segment->Data() + reference.offset, static_cast<size_t>(reference.size)};
    std::shared_ptr<const void> owner{bytes.data(), [segment = segment, returnTo = _receivedPayloads,
                                                     slot = reference.slot](const void*) { returnTo->Return(slot); }};
    message.payload = SharedBytes{std::move(owner), bytes};
    return message;
}

void ShmChannel::ReceiveNotice(uint32_t kind, ByteSpan body)
{
    const auto record = FromBytes<SegmentRecord>(body);

    switch (kind)
    {
    case RecordKind::SegmentOffer:
    {
        if (_peerSegments.count(record.id) != 0 || _peerSegments.size() >= MaximumPeerSegments)
        {
            throw ShmProtocolError{"A shared memory segment was offered unexpectedly"};
        }

        auto reply = RecordKind::SegmentReject;
        try
        {
            const std::string name{body.begin() + sizeof(SegmentRecord), body.end()};
            if (record.size <= SIZE_MAX)
            {
                _peerSegments.emplace(
                    record.id, std::make_shared<const SharedMemorySegment>(SharedMemorySegment::Open(
                                   name, static_cast<size_t>(record.size), SharedMemorySegment::Access::ReadOnly)));
                reply = RecordKind::SegmentAccept;
            }
        }
        catch (const SilKit::SilKitError&)
        {
            // Not an error, the payloads are sent through the socket. It also happens if the segment is gone already.
        }

        AddNotice(reply, record.id);
        return;
    }
    case RecordKind::SegmentWithdraw:
        // NB: unknown if it was rejected. Payloads that are still in use keep it mapped.
        _peerSegments.erase(record.id);
        return;
    case RecordKind::SegmentAccept:
    case RecordKind::SegmentReject:
    {
        // NB: unknown if it was withdrawn in the meantime
        const auto it = _ownSegments.find(record.id);
        if (it != _ownSegments.end())
        {
            it->second = kind == RecordKind::SegmentAccept ? SegmentState::Accepted : SegmentState::Rejected;
        }
        return;
    }
    default:
        throw ShmProtocolError{"A record in a shared memory ring has an unknown kind"};
    }
}


// ================================================================================
//  Diagnostics
// ================================================================================

auto ShmChannel::PayloadsInUseByReceiver() const -> size_t
{
    std::lock_guard<std::mutex> lock{_lendingsMutex};
    return SlotCount - _freeSlots.size();
}

auto ShmChannel::MappedSegmentCount() const -> size_t
{
    return _peerSegments.size();
}

} // namespace VSilKit
