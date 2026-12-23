// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once


#include <array>
#include <chrono>
#include <deque>
#include <vector>
#include <queue>
#include <mutex>
#include <sstream>

#include "silkit/services/logging/ILogger.hpp"

#include "core/vasio/IVAsioPeer.hpp"
#include "core/internal/EndpointAddress.hpp"
#include "core/internal/MessageBuffer.hpp"
#include "core/vasio/RingBuffer.hpp"
#include "core/vasio/ReceiveBlobPool.hpp"
#include "core/vasio/VAsioPeerInfo.hpp"
#include "core/internal/ProtocolVersion.hpp"

#include "core/vasio/io/IIoContext.hpp"
#include "core/vasio/io/IRawByteStream.hpp"
#include "core/vasio/io/ITimer.hpp"

#include "core/vasio/PeerMetrics.hpp"
#include "core/vasio/shm/ShmChannel.hpp"
#include "core/vasio/shm/ShmPayloadPool.hpp"

namespace SilKit {
namespace Core {

class VAsioPeer
    : public IVAsioPeer
    , private IRawByteStreamListener
    , private ITimerListener
{
public:
    // ----------------------------------------
    // Public Data Types

    //! Limits for gathering queued messages into one write. A single larger message is written alone.
    static constexpr size_t MaxItemsPerWrite{16};
    static constexpr size_t MaxBytesPerWrite{64 * 1024};

    //! Messages to receive from shared memory before other work of the io thread gets its turn.
    static constexpr size_t MaxSharedMemoryMessagesPerTurn{256};

    struct SharedMemoryOptions
    {
        //! Null if shared memory must not be used.
        std::shared_ptr<VSilKit::ShmPayloadPool> payloadPool;
        //! How long to poll for further messages before waiting for a doorbell.
        std::chrono::microseconds spinDuration{0};
    };

public:
    // ----------------------------------------
    // Constructors and Destructor
    VAsioPeer() = delete;
    VAsioPeer(const VAsioPeer& other) = delete;
    VAsioPeer(VAsioPeer&& other) = delete; //clang warning: implicitly deleted because of mutex

    VAsioPeer& operator=(const VAsioPeer& other) = delete;
    VAsioPeer& operator=(VAsioPeer&& other) = delete; //implicitly deleted because of mutex

    //! receiveBlobPool must outlive the peer and is only used on the io thread.
    VAsioPeer(IVAsioPeerListener* listener, IIoContext* ioContext, std::unique_ptr<IRawByteStream> stream,
              Services::Logging::ILoggerInternal* logger, std::unique_ptr<VSilKit::IPeerMetrics> metrics,
              ReceiveBlobPool* receiveBlobPool, SharedMemoryOptions sharedMemoryOptions);
    VAsioPeer(IVAsioPeerListener* listener, IIoContext* ioContext, std::unique_ptr<IRawByteStream> stream,
              Services::Logging::ILoggerInternal* logger, std::unique_ptr<VSilKit::IPeerMetrics> metrics,
              ReceiveBlobPool* receiveBlobPool);

    ~VAsioPeer() override;

public:
    // ----------------------------------------
    // Public Methods
    void SendSilKitMsg(SerializedMessage buffer) override;
    void SendSilKitMsg(const SharedSerializedMessage& msg, EndpointId remoteIdx) override;
    void Subscribe(VAsioMsgSubscriber subscriber) override;

    auto GetInfo() const -> const VAsioPeerInfo& override;
    void SetInfo(VAsioPeerInfo info) override;
    //!< Return the socket address as URI encoded string or throw if not connected
    auto GetRemoteAddress() const -> std::string override;
    auto GetLocalAddress() const -> std::string override;

    void SetSimulationName(const std::string& simulationName) override;
    auto GetSimulationName() const -> const std::string& override;

    void StartAsyncRead() override;

    // IServiceEndpoint
    inline void SetServiceDescriptor(const Core::ServiceDescriptor& serviceDescriptor) override;
    inline auto GetServiceDescriptor() const -> const Core::ServiceDescriptor& override;

    inline void SetProtocolVersion(ProtocolVersion v) override;
    inline auto GetProtocolVersion() const -> ProtocolVersion override;

    void Shutdown() override;

    void EnableAggregation() override;

    void OfferSharedMemory() override;

    void InitializeMetrics(VSilKit::IMetricsManager* manager) override;

private:
    // ----------------------------------------
    // Private Methods
    //! \brief One queued write: metadata, with shared bytes inserted at one position of it.
    struct SendItem
    {
        //! Metadata up to this size is stored inline. Covers bus sized messages, CAN FD included.
        static constexpr size_t MaxInlineSize{SharedSerializedMessage::MaxUnsharedSize};

        std::array<uint8_t, MaxInlineSize> inlineMetadata{};
        size_t inlineSize{0};
        //! Used instead of inlineMetadata if larger.
        std::vector<uint8_t> ownedMetadata;

        //! The payload, or the part of the message shared with the other peers it is sent to. May be empty.
        SilKit::Util::SharedSpan<uint8_t> shared;
        size_t sharedPos{0};
        bool sharedIsPayload{false};

        void SetMetadata(SilKit::Util::Span<const uint8_t> metadata);
        void SetMetadata(std::vector<uint8_t>&& metadata);
        auto MutableMetadata() -> uint8_t*;
        auto Metadata() const -> SilKit::Util::Span<const uint8_t>;

        auto Size() const -> size_t;
        //! The bytes in the order in which they are written, some of the spans may be empty.
        auto Segments() const -> std::array<SilKit::Util::Span<const uint8_t>, 3>;
    };

    void StartAsyncWrite();
    void WriteSomeAsync();
    void ReadSomeAsync();
    void DispatchBuffer();
    void DispatchBlob(SilKit::Util::SharedSpan<uint8_t> blob);
    void DispatchReadAhead(size_t bytesTransferred);
    //! \brief Memory for a message that does not fit the ring buffer.
    auto AcquireLargeBlob(size_t size) -> std::shared_ptr<std::vector<uint8_t>>;
    //! \brief Keep the memory for the next large message, unless its payload has been retained.
    void ReleaseLargeBlob(std::shared_ptr<std::vector<uint8_t>> blob);
    void WriteToRingBuffer(SilKit::Util::Span<const uint8_t> bytes);
    auto CheckMessageSize(size_t size) -> bool;
    void EnqueueSendItem(SendItem item);
    void DispatchSendItem(SendItem item, MessageAggregationKind aggregationKind);
    void BuildCurrentSendingBuffers();
    void Aggregate(const SendItem& item);
    void Flush();
    void QueueForSocket(SendItem item);

private: // Shared memory
    // Both sides start on the socket. After the handshake (see SharedMemoryControl), each direction continues in shared
    // memory at a defined position. The socket is then used for doorbells, and for messages that do not fit into shared
    // memory. All functions are called on the io thread.
    auto IsPeerOnThisHost() const -> bool;
    void HandleSharedMemoryControl(const SharedMemoryControl& control);
    void AcceptSharedMemory(const SharedMemoryControl& offer);
    void SendSharedMemoryControl(SharedMemoryControlKind kind);
    //! Send the control message as the last ordinary message through the socket.
    void SwitchSendingToSharedMemory(SharedMemoryControlKind kind);
    void SwitchReceivingToSharedMemory();

    void SendThroughSharedMemory();
    void ReceiveFromSharedMemory();
    void ReceiveRemainingFromSharedMemory();
    //! Deliver a message from the socket at its place among the messages in shared memory.
    void DeliverInOrder(SerializedMessage& messageFromSocket);
    void DeliverFromSharedMemory(VSilKit::ShmChannel::IncomingMessage message);
    void ScheduleReceiveFromSharedMemory();
    void ScheduleDoorbell();

    //! Call a function that uses the channel. Disconnect if the other side violates the protocol.
    template <typename FunctionT>
    void UseSharedMemory(FunctionT&& function);
    //! Call a member function later on the io thread, unless the peer is destroyed until then.
    void Post(void (VAsioPeer::*function)());
    void RingDoorbell();
    void HandleDoorbell();
    void EndTurn();
    auto IsTakingTurns() const -> bool;
    auto HasMessagesForSharedMemory() -> bool;
    void ReceiveScheduledFromSharedMemory();

private: // IRawByteStreamListener
    void OnAsyncReadSomeDone(IRawByteStream& stream, size_t bytesTransferred) override;
    void OnAsyncWriteSomeDone(IRawByteStream& stream, size_t bytesTransferred) override;
    void OnShutdown(IRawByteStream& stream) override;

    // ITimerListener
    void OnTimerExpired(ITimer& timer) override;

private:
    // ----------------------------------------
    // Private Members
    ProtocolVersion _protocolVersion{};
    IVAsioPeerListener* _listener{nullptr};
    IIoContext* _ioContext{nullptr};
    std::unique_ptr<IRawByteStream> _socket;
    VAsioPeerInfo _info;
    std::string _simulationName;

    Services::Logging::ILoggerInternal* _logger;

    std::atomic_bool _isShuttingDown{false};

    // receiving
    std::atomic<uint32_t> _currentMsgSize{0u};
    RingBuffer _msgBuffer;
    std::vector<MutableBuffer> _currentReceivingBuffers;
    ReceiveBlobPool* _receiveBlobPool{nullptr};
    // A message that does not fit the ring buffer is read directly into its blob. Null if there is none.
    std::shared_ptr<std::vector<uint8_t>> _directBlob;
    size_t _directBlobFilled{0};

    // While a peer sends large messages, an idle peer reads directly into a blob with the size of the last one of them.
    // Otherwise the first read would get no more than what fits the ring buffer, and each message would take two reads.
    static constexpr size_t MaxReadAheadSize{2 * 1024 * 1024};
    static constexpr size_t MaxReadsWithoutLargeMessage{64};
    std::shared_ptr<std::vector<uint8_t>> _readAheadBlob; //!< used by the pending read, null if it does not read ahead
    std::shared_ptr<std::vector<uint8_t>> _largeBlob; //!< reused, see ReleaseLargeBlob
    size_t _readAheadSize{0}; //!< 0 if no large message is expected
    size_t _readsWithoutLargeMessage{0};

    // sending
    mutable std::mutex _sendingQueueMutex;
    std::deque<SendItem> _sendingQueue;
    // NB: _currentSendingBuffers points into _currentSendItems, including their inline metadata, so
    //     move all items into place before building the buffers.
    std::vector<SendItem> _currentSendItems;
    std::vector<ConstBuffer> _currentSendingBuffers;
    std::vector<uint8_t> _aggregatedMessages;

    std::atomic_bool _sending{false};
    Core::ServiceDescriptor _serviceDescriptor;

    bool _useAggregation{false};
    const size_t _aggregationBufferThreshold{100 * 1000};

    // we trigger a flush of aggregated messages, if too much time has passed since the last flush
    std::unique_ptr<ITimer> _flushTimer;
    const std::chrono::milliseconds _flushTimeout{50};
    bool _initialTimerStarted{false};
    std::unique_ptr<VSilKit::IPeerMetrics> _peerMetrics;

    // shared memory
    SharedMemoryOptions _sharedMemoryOptions;
    //! Null until the handshake starts. Used on the io thread only.
    std::shared_ptr<VSilKit::ShmChannel> _sharedMemory;
    //! Written on the io thread, with _sendingQueueMutex.
    std::atomic_bool _sendsThroughSharedMemory{false};
    bool _receivesFromSharedMemory{false};
    //! Messages that are waiting for space in shared memory. Protected by _sendingQueueMutex.
    std::deque<SendItem> _sharedMemorySendingQueue;
    //! The next message arrives through the socket.
    bool _waitsForMessageFromSocket{false};
    bool _receiveIsScheduled{false};
    bool _doorbellIsScheduled{false};
    // Busy-waiting is only worth its CPU time if both sides send, not for the receiver of a stream.
    bool _hasSentSinceLastReceive{false};
    bool _bothSidesSend{false};
    // A turn ends when a message is received.
    size_t _messagesSentInThisTurn{0};
    bool _hasSentOneMessageInLastTurn{false};
    bool _lastDoorbellWasForOneMessage{false};
    size_t _messagesSinceDoorbell{0};
    std::chrono::steady_clock::time_point _lastReceivedFromSharedMemory{};
    //! Expires with the peer.
    std::shared_ptr<VAsioPeer*> _self{std::make_shared<VAsioPeer*>(this)};
};

// ================================================================================
//  Inline Implementations
// ================================================================================

void VAsioPeer::SetServiceDescriptor(const Core::ServiceDescriptor& serviceDescriptor)
{
    _serviceDescriptor = serviceDescriptor;
}
auto VAsioPeer::GetServiceDescriptor() const -> const Core::ServiceDescriptor&
{
    return _serviceDescriptor;
}

void VAsioPeer::SetProtocolVersion(ProtocolVersion v)
{
    _protocolVersion = std::move(v);
}

auto VAsioPeer::GetProtocolVersion() const -> ProtocolVersion
{
    return _protocolVersion;
}


} // namespace Core
} // namespace SilKit
