// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "silkit/util/Span.hpp"

#include "core/vasio/ReceiveBlobPool.hpp"
#include "core/vasio/shm/SharedMemorySegment.hpp"
#include "core/vasio/shm/ShmPayloadPool.hpp"
#include "core/vasio/shm/ShmQueues.hpp"
#include "util/SharedSpan.hpp"

namespace VSilKit {

//! \brief Tells the other process how to open the channel.
struct ShmChannelOffer
{
    uint32_t layoutVersion{0};
    std::string segmentName;
    //! Also stored in the segment, to detect a different segment with the same name.
    std::array<uint8_t, 16> nonce{};
};

/*! \brief Exchanges messages with another process through shared memory, in both directions.
 *
 * Small messages are copied through a ring. Large payloads stay in the segments of the sender's payload pool, and only
 * a reference is sent. The receiver returns it when the payload is not used anymore.
 *
 * Messages that cannot be sent this way must be sent through a socket. Their place in the order is marked in the ring.
 * A small message to a sleeping receiver may also be sent through the socket, instead of a doorbell. It is only marked
 * once something else is written to the ring, therefore it may arrive before its mark. Both sides count these messages.
 *
 * To be used by one thread at a time, except for ReleaseReturnedPayloads. All functions throw a ShmProtocolError if the
 * other process does not follow the protocol. The channel cannot be used afterwards.
 */
class ShmChannel final : public IShmPayloadHolder
{
public:
    using SharedBytes = SilKit::Util::SharedSpan<uint8_t>;

    //! Larger messages are only sent through shared memory if their payload is in a payload segment.
    static constexpr size_t MaximumInlineSize{16 * 1024};
    //! Up to this size, a message through the socket is faster than a message in the ring and a doorbell.
    static constexpr size_t MaximumDirectSize{2 * 1024};

    /*! \brief Create a channel that another process can open.
     *
     * \throw SilKit::SilKitError There is not enough shared memory.
     */
    static auto Create(std::shared_ptr<ShmPayloadPool> pool) -> std::shared_ptr<ShmChannel>;

    /*! \brief Open the channel of another process.
     *
     * \throw SilKit::SilKitError The channel does not exist on this computer, or is not compatible.
     */
    static auto Open(const ShmChannelOffer& offer, std::shared_ptr<ShmPayloadPool> pool) -> std::shared_ptr<ShmChannel>;

    ~ShmChannel() override;
    ShmChannel(const ShmChannel&) = delete;
    auto operator=(const ShmChannel&) -> ShmChannel& = delete;

    auto GetOffer() const -> const ShmChannelOffer&;

    //! \brief To be called by the creator once the channel was opened, so that nothing is left behind after a crash.
    void Unlink();

public: // sending
    struct OutgoingMessage
    {
        SilKit::Util::Span<const uint8_t> metadata;
        //! Belongs at sharedPos of the metadata. May be empty.
        const SharedBytes& shared;
        size_t sharedPos;
        //! The shared bytes are the payload that the receiver will read as one block.
        bool sharedIsPayload;
    };

    enum class SendResult
    {
        Sent,
        //! Nothing was sent, try again after a doorbell.
        Full,
        //! The message must be sent through the socket. Its place in the order is reserved.
        UseSocket,
    };

    auto TrySend(const OutgoingMessage& message) -> SendResult;

    /*! \brief Reserve a place for a message that is sent through the socket instead of a doorbell.
     *
     * \return False if the message is too large or the receiver is not idle. Then TrySend must be used.
     */
    auto TrySendDirectly(size_t messageSize) -> bool;

    //! \brief Send what the channel itself wants to tell the other side. Does nothing if the ring is full.
    void SendPendingNotices();

    /*! \brief True if the other side has to be woken up, with a doorbell through the socket.
     *
     * To be called after a batch of calls to TrySend or TryReceive.
     */
    auto ConsumeNeedsDoorbell() -> bool;
    //! \brief Like ConsumeNeedsDoorbell, but the doorbell is still needed.
    auto NeedsDoorbell() -> bool;

    void ReleaseReturnedPayloads() override;

public: // receiving
    struct IncomingMessage
    {
        //! The next message arrives through the socket, all other members are empty. Returned again until
        //! CountMessageFromSocket was called.
        bool isInSocket{false};
        SharedBytes metadata;
        SharedBytes payload;
        size_t payloadPos{0};
    };

    auto TryReceive(SilKit::Core::ReceiveBlobPool& blobPool) -> std::optional<IncomingMessage>;

    //! \brief To be called for each message from the socket, after everything that TryReceive returns before it.
    void CountMessageFromSocket();

    //! \brief To be called if a message from the socket has woken up this side, and it will not sleep again soon.
    void StayAwake();

    //! \brief Request a doorbell. Returns false if there is something to receive first.
    auto PrepareToSleep() -> bool;

public: // for diagnostics
    auto PayloadsInUseByReceiver() const -> size_t;
    auto MappedSegmentCount() const -> size_t;

private:
    struct Layout;
    struct ReceivedPayloads;

    enum class SegmentState
    {
        Offered,
        Accepted,
        Rejected,
    };

    //! \brief A payload that the receiver may currently read.
    struct Lending
    {
        SharedBytes payload;
        uint32_t segmentId{0};
    };

    struct Reference
    {
        uint32_t slot;
        ShmPayloadLocation location;
    };

    ShmChannel(SharedMemorySegment segment, ShmChannelOffer offer, bool isCreator,
               std::shared_ptr<ShmPayloadPool> pool);

    auto TryLend(const SharedBytes& payload) -> std::optional<Reference>;
    void TakeBack(uint32_t slot);
    void ReleaseReturnedPayloadsLocked();
    void ThrowIfFailed() const;
    void UpdateOfferedSegments();
    void AddNotice(uint32_t kind, uint32_t segmentId, uint64_t segmentSize = 0, const std::string& segmentName = {});
    auto TrySendPendingNotices() -> bool;
    auto TryMarkMessagesInSocket(uint32_t additionalCount) -> bool;
    void ReceiveNotice(uint32_t kind, SilKit::Util::Span<const uint8_t> body);
    auto ReceiveReference(const SharedBytes& record) -> IncomingMessage;

    ShmChannelOffer _offer;
    bool _isCreator;
    std::shared_ptr<ShmPayloadPool> _pool;
    //! Shared with the received payloads, which return themselves through it.
    std::shared_ptr<ReceivedPayloads> _receivedPayloads;

    ShmRingWriter _writer;
    ShmRingReader _reader;

    // sending
    struct Notice
    {
        uint32_t kind;
        std::vector<uint8_t> body;
    };
    std::deque<Notice> _pendingNotices;
    uint64_t _knownPoolVersion{0};
    uint32_t _unmarkedMessagesInSocket{0};
    std::unordered_map<uint32_t, SegmentState> _ownSegments;

    // sending, also used by threads that allocate a payload
    mutable std::mutex _lendingsMutex;
    std::vector<Lending> _lendings;
    std::vector<uint32_t> _freeSlots;
    ShmIndexQueueReader _returnedSlots;
    std::atomic<bool> _hasFailed{false};

    // receiving
    std::unordered_map<uint32_t, std::shared_ptr<const SharedMemorySegment>> _peerSegments;
    //! Received minus marked. If negative, that many messages must arrive before the ring may be read any further.
    int64_t _messagesFromSocketBalance{0};
};

} // namespace VSilKit
