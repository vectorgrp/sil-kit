// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/VAsioPeer.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <thread>

#include "services/logging/LoggerMessage.hpp"
#include "core/vasio/VAsioMsgKind.hpp"
#include "core/vasio/VAsioConnection.hpp"
#include "util/Uri.hpp"
#include "util/Assert.hpp"

#include "core/vasio/io/util/TracingMacros.hpp"


#if SILKIT_ENABLE_TRACING_INSTRUMENTATION_VAsioPeer
#define SILKIT_TRACE_METHOD_(logger, ...) SILKIT_TRACE_METHOD(logger, __VA_ARGS__)
#else
#define SILKIT_TRACE_METHOD_(...)
#endif


using namespace std::chrono_literals;


namespace SilKit {
namespace Core {

VAsioPeer::VAsioPeer(IVAsioPeerListener* listener, IIoContext* ioContext, std::unique_ptr<IRawByteStream> stream,
                     Services::Logging::ILoggerInternal* logger, std::unique_ptr<VSilKit::IPeerMetrics> peerMetrics,
                     ReceiveBlobPool* receiveBlobPool)
    : VAsioPeer{listener,
                ioContext,
                std::move(stream),
                logger,
                std::move(peerMetrics),
                receiveBlobPool,
                SharedMemoryOptions{}}
{
}

VAsioPeer::VAsioPeer(IVAsioPeerListener* listener, IIoContext* ioContext, std::unique_ptr<IRawByteStream> stream,
                     Services::Logging::ILoggerInternal* logger, std::unique_ptr<VSilKit::IPeerMetrics> peerMetrics,
                     ReceiveBlobPool* receiveBlobPool, SharedMemoryOptions sharedMemoryOptions)
    : _listener{listener}
    , _ioContext{ioContext}
    , _socket{std::move(stream)}
    , _logger{logger}
    , _msgBuffer{4096}
    , _receiveBlobPool{receiveBlobPool}
    , _peerMetrics{std::move(peerMetrics)}
    , _sharedMemoryOptions{std::move(sharedMemoryOptions)}
{
    _socket->SetListener(*this);

    // set up timer (guarantees working communication in case of message aggregation)
    _flushTimer = _ioContext->MakeTimer();
    _flushTimer->SetListener(*this);
}

VAsioPeer::~VAsioPeer()
{
    SILKIT_TRACE_METHOD_(_logger, "()");
}


void VAsioPeer::Shutdown()
{
    _isShuttingDown = true;

    {
        std::unique_lock<decltype(_sendingQueueMutex)> lock{_sendingQueueMutex};
        _sendingQueue.clear();
        _sharedMemorySendingQueue.clear();
    }

    _socket->Shutdown();
    _flushTimer->Shutdown();
}


auto VAsioPeer::GetInfo() const -> const VAsioPeerInfo&
{
    return _info;
}

void VAsioPeer::SetInfo(VAsioPeerInfo peerInfo)
{
    _info = std::move(peerInfo);
}


auto VAsioPeer::GetRemoteAddress() const -> std::string
{
    return _socket->GetRemoteEndpoint();
}

auto VAsioPeer::GetLocalAddress() const -> std::string
{
    return _socket->GetLocalEndpoint();
}

void VAsioPeer::SetSimulationName(const std::string& simulationName)
{
    _simulationName = simulationName;
    _serviceDescriptor.SetSimulationName(simulationName);
}

auto VAsioPeer::GetSimulationName() const -> const std::string&
{
    return _simulationName;
}

void VAsioPeer::SendSilKitMsg(SerializedMessage buffer)
{
    const auto aggregationKind = buffer.GetAggregationKind();

    _peerMetrics->TxBytes(buffer.GetStorageSize());
    _peerMetrics->TxPacket();

    auto parts = buffer.ReleaseParts();

    SendItem item;
    item.SetMetadata(std::move(parts.metadata));
    item.shared = std::move(parts.payload);
    item.sharedPos = parts.payloadPos;
    item.sharedIsPayload = !item.shared.empty();

    DispatchSendItem(std::move(item), aggregationKind);
}

void VAsioPeer::SendSilKitMsg(const SharedSerializedMessage& msg, EndpointId remoteIdx)
{
    _peerMetrics->TxBytes(msg.TotalSize());
    _peerMetrics->TxPacket();

    SILKIT_ASSERT(msg.RemoteIndexOffset() + sizeof(EndpointId) <= msg.Metadata().size());

    SendItem item;
    item.SetMetadata(msg.Metadata());
    item.shared = msg.Shared();
    item.sharedPos = msg.SharedPos();
    item.sharedIsPayload = msg.SharedIsPayload();

    // NB: same encoding as MessageBuffer uses for an EndpointId.
    std::memcpy(item.MutableMetadata() + msg.RemoteIndexOffset(), &remoteIdx, sizeof(remoteIdx));

    DispatchSendItem(std::move(item), msg.GetAggregationKind());
}

void VAsioPeer::DispatchSendItem(SendItem item, MessageAggregationKind aggregationKind)
{
    if (_sendsThroughSharedMemory)
    {
        // aggregation would only delay the messages
        EnqueueSendItem(std::move(item));
    }
    else if (_useAggregation && aggregationKind == MessageAggregationKind::UserDataMessage)
    {
        Aggregate(item);
    }
    else if (_useAggregation && aggregationKind == MessageAggregationKind::FlushAggregationMessage)
    {
        Aggregate(item); // don't forget to send (current) time sync message
        Flush();
    }
    else
    {
        // NB: must not overtake the aggregated messages sent before it
        if (_useAggregation && !_aggregatedMessages.empty())
        {
            Flush();
        }
        EnqueueSendItem(std::move(item));
    }
}

void VAsioPeer::SendItem::SetMetadata(SilKit::Util::Span<const uint8_t> metadata)
{
    if (metadata.size() > MaxInlineSize)
    {
        ownedMetadata.assign(metadata.begin(), metadata.end());
        return;
    }

    inlineSize = metadata.size();
    std::copy(metadata.begin(), metadata.end(), inlineMetadata.begin());
}

void VAsioPeer::SendItem::SetMetadata(std::vector<uint8_t>&& metadata)
{
    if (metadata.size() > MaxInlineSize)
    {
        ownedMetadata = std::move(metadata);
        return;
    }

    SetMetadata(SilKit::Util::ToSpan(metadata));
    RecycleSerializationBuffer(std::move(metadata));
}

auto VAsioPeer::SendItem::MutableMetadata() -> uint8_t*
{
    return ownedMetadata.empty() ? inlineMetadata.data() : ownedMetadata.data();
}

auto VAsioPeer::SendItem::Metadata() const -> SilKit::Util::Span<const uint8_t>
{
    using ByteSpan = SilKit::Util::Span<const uint8_t>;
    return ownedMetadata.empty() ? ByteSpan{inlineMetadata.data(), inlineSize}
                                 : ByteSpan{ownedMetadata.data(), ownedMetadata.size()};
}

auto VAsioPeer::SendItem::Segments() const -> std::array<SilKit::Util::Span<const uint8_t>, 3>
{
    using ByteSpan = SilKit::Util::Span<const uint8_t>;

    const auto metadata = Metadata();
    if (shared.empty())
    {
        return {metadata, ByteSpan{}, ByteSpan{}};
    }

    return {ByteSpan{metadata.data(), sharedPos}, shared.AsSpan(),
            ByteSpan{metadata.data() + sharedPos, metadata.size() - sharedPos}};
}

void VAsioPeer::EnqueueSendItem(SendItem item)
{
    // Prevent sending when shutting down
    if (!_isShuttingDown && _socket != nullptr)
    {
        std::unique_lock<std::mutex> lock{_sendingQueueMutex};

        if (_sendsThroughSharedMemory)
        {
            _sharedMemorySendingQueue.emplace_back(std::move(item));

            _peerMetrics->TxQueueSize(_sharedMemorySendingQueue.size());

            lock.unlock();

            _ioContext->Dispatch([this] { SendThroughSharedMemory(); });
            return;
        }

        _sendingQueue.emplace_back(std::move(item));

        _peerMetrics->TxQueueSize(_sendingQueue.size());

        lock.unlock();

        _ioContext->Dispatch([this] { StartAsyncWrite(); });
    }
}

auto VAsioPeer::SendItem::Size() const -> size_t
{
    return inlineSize + ownedMetadata.size() + shared.size();
}

void VAsioPeer::BuildCurrentSendingBuffers()
{
    _currentSendingBuffers.clear();

    for (const auto& item : _currentSendItems)
    {
        for (const auto& segment : item.Segments())
        {
            if (!segment.empty())
            {
                _currentSendingBuffers.emplace_back(segment.data(), segment.size());
            }
        }
    }
}

void VAsioPeer::Aggregate(const SendItem& item)
{
    // start initial timer
    // NB: resetting timer in every Aggregate() is costly
    if (!_initialTimerStarted)
    {
        _flushTimer->AsyncWaitFor(_flushTimeout);
        _initialTimerStarted = true;
    }

    for (const auto& segment : item.Segments())
    {
        _aggregatedMessages.insert(_aggregatedMessages.end(), segment.begin(), segment.end());
    }

    // ensure that the aggregation buffer does not exceed a certain size
    if (_aggregatedMessages.size() > _aggregationBufferThreshold)
    {
        _logger->MakeMessage(Services::Logging::Level::Debug, TopicOf(*this))
            .SetMessage("VAsioPeer: Automated flush of aggregation buffer has been triggered, since the "
                        "maximum buffer size of {}Byte has been exceeded.",
                        _aggregationBufferThreshold)
            .Dispatch();
        Flush();
    }
}

void VAsioPeer::Flush()
{
    decltype(_aggregatedMessages) blob;
    blob.swap(_aggregatedMessages);

    SendItem item;
    item.SetMetadata(std::move(blob));
    EnqueueSendItem(std::move(item));

    // reset timer when flush is triggered
    _flushTimer->AsyncWaitFor(_flushTimeout);
}

void VAsioPeer::StartAsyncWrite()
{
    if (_sending)
        return;

    std::unique_lock<std::mutex> lock{_sendingQueueMutex};
    if (_sendingQueue.empty())
    {
        return;
    }

    _sending = true;

    size_t size{0};
    do
    {
        size += _sendingQueue.front().Size();
        _currentSendItems.push_back(std::move(_sendingQueue.front()));
        _sendingQueue.pop_front();
    } while (!_sendingQueue.empty() && _currentSendItems.size() < MaxItemsPerWrite
             && size + _sendingQueue.front().Size() <= MaxBytesPerWrite);
    lock.unlock();

    BuildCurrentSendingBuffers();
    WriteSomeAsync();
}

void VAsioPeer::WriteSomeAsync()
{
    _socket->AsyncWriteSome(ConstBufferSequence{_currentSendingBuffers.data(), _currentSendingBuffers.size()});
}

void VAsioPeer::Subscribe(VAsioMsgSubscriber subscriber)
{
    _logger->MakeMessage(Services::Logging::Level::Debug, TopicOf(*this))
        .SetMessage("VAsioTcpPeer: Subscribing to messages of type '{}' on link '{}' from participant '{}'",
                    subscriber.msgTypeName, subscriber.networkName, _info.participantName)
        .Dispatch();
    SendSilKitMsg(SerializedMessage{subscriber});
}

void VAsioPeer::StartAsyncRead()
{
    _currentMsgSize = 0u;

    ReadSomeAsync();
}

void VAsioPeer::ReadSomeAsync()
{
    SILKIT_ASSERT(_msgBuffer.Capacity() - _msgBuffer.Size() > 0);

    _currentReceivingBuffers.clear();
    if (_directBlob != nullptr)
    {
        _currentReceivingBuffers.emplace_back(_directBlob->data() + _directBlobFilled,
                                              _currentMsgSize - _directBlobFilled);
    }
    else if (_readAheadSize != 0 && _currentMsgSize == 0 && _msgBuffer.Size() == 0)
    {
        _readAheadBlob = AcquireLargeBlob(_readAheadSize);
        _currentReceivingBuffers.emplace_back(_readAheadBlob->data(), _readAheadSize);
    }
    // NB: also behind a direct blob, so that the start of the following messages needs no extra read.
    _msgBuffer.GetWritingBuffers(_currentReceivingBuffers);

    _socket->AsyncReadSome(MutableBufferSequence{_currentReceivingBuffers.data(), _currentReceivingBuffers.size()});
}

void VAsioPeer::DispatchBuffer()
{
    while(true) 
    {
        if (_currentMsgSize == 0)
        {
            if (_isShuttingDown)
            {
                break;
            }
            if (_msgBuffer.Size() >= sizeof(uint32_t))
            {
                std::array<uint8_t, sizeof(uint32_t)> msgSizeInBytes{};
                if (!_msgBuffer.Peek(SilKit::Util::MakeSpan(msgSizeInBytes)))
                {
                    throw SilKitError("Reading message size from ring buffer failed.");
                }
                uint32_t msgSize{0};
                std::memcpy(&msgSize, msgSizeInBytes.data(), sizeof(msgSize));
                _currentMsgSize = msgSize;
            }
            else
            {
                // not enough data to even determine the message size...
                // restart the async read operation
                ReadSomeAsync();
                break;
            }
        }

        // validate the received size
        if (!CheckMessageSize(_currentMsgSize))
        {
            break;
        }


        if (_msgBuffer.Size() < _currentMsgSize)
        {
            if (_msgBuffer.Capacity() < _currentMsgSize)
            {
                // Continue in the blob of the message, which saves copying the rest of it out of the ring buffer.
                _directBlob = AcquireLargeBlob(_currentMsgSize);
                _directBlobFilled = _msgBuffer.Size();
                if (!_msgBuffer.Read(SilKit::Util::Span<uint8_t>{_directBlob->data(), _directBlobFilled}))
                {
                    throw SilKitError("Reading data from ring buffer failed.");
                }
            }

            ReadSomeAsync();
            break;
        }
        else
        {
            // NB: linearised into a shared blob, so that deserialized payloads can alias it.
            const size_t blobSize = _currentMsgSize;
            auto currentMsg = _receiveBlobPool->Acquire(blobSize);

            // NB: a pooled blob may be larger than this message, so read and view exactly the
            //     message's bytes rather than the whole buffer.
            if (!_msgBuffer.Read(SilKit::Util::Span<uint8_t>{currentMsg->data(), blobSize}))
            {
                throw SilKitError("Reading data from ring buffer failed.");
            }
            DispatchBlob(SilKit::Util::SharedSpan<uint8_t>{std::move(currentMsg)}.Subspan(0, blobSize));
        }
    }
}

auto VAsioPeer::CheckMessageSize(size_t size) -> bool
{
    if (size != 0 && size <= 1024 * 1024 * 1024)
    {
        return true;
    }
    _logger->MakeMessage(Services::Logging::Level::Error, TopicOf(*this))
        .SetMessage("Received invalid Message Size: {}", size)
        .Dispatch();
    Shutdown();
    return false;
}

auto VAsioPeer::AcquireLargeBlob(size_t size) -> std::shared_ptr<std::vector<uint8_t>>
{
    if (_largeBlob != nullptr && _largeBlob->size() >= size)
    {
        return std::move(_largeBlob);
    }
    return std::make_shared<std::vector<uint8_t>>(size);
}

void VAsioPeer::ReleaseLargeBlob(std::shared_ptr<std::vector<uint8_t>> blob)
{
    if (_receiveBlobPool->IsEnabled() && blob.use_count() == 1 && blob->size() <= MaxReadAheadSize)
    {
        // NB: same reason as in ReceiveBlobPool::Acquire
        std::atomic_thread_fence(std::memory_order_acquire);
        _largeBlob = std::move(blob);
    }
}

void VAsioPeer::WriteToRingBuffer(SilKit::Util::Span<const uint8_t> bytes)
{
    if (_msgBuffer.Capacity() < _msgBuffer.Size() + bytes.size())
    {
        _msgBuffer.Reserve(_msgBuffer.Size() + bytes.size());
    }

    _currentReceivingBuffers.clear();
    _msgBuffer.GetWritingBuffers(_currentReceivingBuffers);
    auto remaining = bytes;
    for (const auto& buffer : _currentReceivingBuffers)
    {
        const auto count = (std::min)(remaining.size(), buffer.GetSize());
        std::copy_n(remaining.begin(), count, static_cast<uint8_t*>(buffer.GetData()));
        remaining = {remaining.data() + count, remaining.size() - count};
    }
    _msgBuffer.AdvanceWPos(bytes.size());
}

void VAsioPeer::DispatchReadAhead(size_t bytesTransferred)
{
    auto blob = std::move(_readAheadBlob);
    const auto filled = (std::min)(bytesTransferred, _readAheadSize);
    _msgBuffer.AdvanceWPos(bytesTransferred - filled);

    if (++_readsWithoutLargeMessage > MaxReadsWithoutLargeMessage)
    {
        // The peer sends small messages only, do not keep the memory for large ones.
        _readAheadSize = 0;
    }

    size_t position{0};
    uint32_t size{0};
    while (filled - position >= sizeof(size))
    {
        std::memcpy(&size, blob->data() + position, sizeof(size));
        if (!CheckMessageSize(size))
        {
            return;
        }
        if (size > filled - position)
        {
            break;
        }

        if (size > _msgBuffer.Capacity())
        {
            _readsWithoutLargeMessage = 0;
            DispatchBlob(SilKit::Util::SharedSpan<uint8_t>{blob}.Subspan(position, size));
        }
        else
        {
            // NB: copied, because a retained payload would keep the memory of the large blob
            auto smallBlob = _receiveBlobPool->Acquire(size);
            std::copy_n(blob->data() + position, size, smallBlob->data());
            DispatchBlob(SilKit::Util::SharedSpan<uint8_t>{std::move(smallBlob)}.Subspan(0, size));
        }
        if (_isShuttingDown)
        {
            return;
        }
        position += size;
    }

    const auto remaining = filled - position;
    if (remaining > 0)
    {
        const auto isSizeKnown = remaining >= sizeof(size);
        if (isSizeKnown && size > _msgBuffer.Capacity() && bytesTransferred == filled)
        {
            // the start of a large message, which is completed like any other
            _currentMsgSize = size;
            _directBlobFilled = remaining;
            if (position == 0 && size <= blob->size())
            {
                _directBlob = std::move(blob);
            }
            else
            {
                _directBlob = AcquireLargeBlob(size);
                std::copy_n(blob->data() + position, remaining, _directBlob->data());
                ReleaseLargeBlob(std::move(blob));
            }
            ReadSomeAsync();
            return;
        }

        // The ring buffer continues where the blob ends, so the remaining bytes must get in front of its content.
        std::vector<uint8_t> bytes(remaining + _msgBuffer.Size());
        std::copy_n(blob->data() + position, remaining, bytes.data());
        if (_msgBuffer.Size() > 0
            && !_msgBuffer.Read(SilKit::Util::Span<uint8_t>{bytes.data() + remaining, bytes.size() - remaining}))
        {
            throw SilKitError("Reading data from ring buffer failed.");
        }
        SilKit::Util::Span<const uint8_t> rest{bytes};

        if (isSizeKnown && size > _msgBuffer.Capacity() && size <= rest.size())
        {
            auto message = std::make_shared<std::vector<uint8_t>>(rest.begin(), rest.begin() + size);
            _readsWithoutLargeMessage = 0;
            DispatchBlob(SilKit::Util::SharedSpan<uint8_t>{std::move(message)});
            rest = {rest.data() + size, rest.size() - size};
        }
        else if (isSizeKnown && size > _msgBuffer.Capacity())
        {
            _currentMsgSize = size;
            _directBlob = AcquireLargeBlob(size);
            _directBlobFilled = rest.size();
            std::copy(rest.begin(), rest.end(), _directBlob->begin());
            ReleaseLargeBlob(std::move(blob));
            ReadSomeAsync();
            return;
        }
        WriteToRingBuffer(rest);
    }

    ReleaseLargeBlob(std::move(blob));
    DispatchBuffer();
}

//! The doorbell is the most frequent control message and always the same, so it is serialized only once.
static auto GetDoorbellMessage() -> const std::vector<uint8_t>&
{
    static const auto message = [] {
        SharedMemoryControl control;
        control.kind = SharedMemoryControlKind::Doorbell;
        return SerializedMessage{control}.ReleaseStorage();
    }();
    return message;
}

void VAsioPeer::DispatchBlob(SilKit::Util::SharedSpan<uint8_t> blob)
{
    const auto& doorbell = GetDoorbellMessage();
    const auto isDoorbell = blob.size() == doorbell.size()
                            && std::memcmp(blob.AsSpan().data(), doorbell.data(), doorbell.size()) == 0;

    SerializedMessage message{std::move(blob)};
    message.SetProtocolVersion(GetProtocolVersion());

    _peerMetrics->RxBytes(message.GetStorageSize());
    _peerMetrics->RxPacket();

    if (isDoorbell && _sharedMemory != nullptr)
    {
        UseSharedMemory([this] { HandleDoorbell(); });
    }
    else if (message.GetMessageKind() == VAsioMsgKind::SilKitSharedMemoryControl)
    {
        SharedMemoryControl control;
        try
        {
            control = message.Deserialize<SharedMemoryControl>();
        }
        catch (const std::exception&)
        {
            // Stays invalid, which disconnects the other participant.
            control = {};
        }
        HandleSharedMemoryControl(control);
    }
    else if (_receivesFromSharedMemory)
    {
        DeliverInOrder(message);
    }
    else
    {
        _listener->OnSocketData(this, message);
    }

    _currentMsgSize = 0u;
}


// IRawByteStreamListener


void VAsioPeer::OnAsyncReadSomeDone(IRawByteStream& stream, size_t bytesTransferred)
{
    SILKIT_UNUSED_ARG(stream);
    SILKIT_TRACE_METHOD_(_logger, "({}, {})", static_cast<const void*>(&stream), bytesTransferred);

    if (_readAheadBlob != nullptr)
    {
        DispatchReadAhead(bytesTransferred);
        return;
    }

    if (_directBlob != nullptr)
    {
        const auto direct = (std::min)(bytesTransferred, _currentMsgSize - _directBlobFilled);
        _directBlobFilled += direct;
        _msgBuffer.AdvanceWPos(bytesTransferred - direct);

        if (_directBlobFilled < _currentMsgSize)
        {
            ReadSomeAsync();
            return;
        }

        _readAheadSize = _directBlobFilled <= MaxReadAheadSize ? _directBlobFilled : 0;
        _readsWithoutLargeMessage = 0;

        // NB: moved, because the handling of the message may shut down this peer
        auto blob = std::move(_directBlob);
        DispatchBlob(SilKit::Util::SharedSpan<uint8_t>{blob}.Subspan(0, _directBlobFilled));
        ReleaseLargeBlob(std::move(blob));
    }
    else
    {
        _msgBuffer.AdvanceWPos(bytesTransferred);
    }

    DispatchBuffer();
}


void VAsioPeer::OnAsyncWriteSomeDone(IRawByteStream& stream, size_t bytesTransferred)
{
    SILKIT_UNUSED_ARG(stream);
    SILKIT_TRACE_METHOD_(_logger, "({}, {})", static_cast<const void*>(&stream), bytesTransferred);

    // Consume the transferred bytes across the buffer sequence: drop the buffers that were
    // written in full and slice the prefix off a partially written one.
    size_t remaining = bytesTransferred;
    auto it = _currentSendingBuffers.begin();
    while (it != _currentSendingBuffers.end() && remaining > 0)
    {
        if (remaining >= it->GetSize())
        {
            remaining -= it->GetSize();
            ++it;
        }
        else
        {
            it->SliceOff(remaining);
            remaining = 0;
        }
    }
    _currentSendingBuffers.erase(_currentSendingBuffers.begin(), it);

    if (!_currentSendingBuffers.empty())
    {
        WriteSomeAsync();
        return;
    }

    // release the bodies as soon as they have been written
    _currentSendItems.clear();
    _sending = false;
    StartAsyncWrite();
}


void VAsioPeer::OnShutdown(IRawByteStream& stream)
{
    SILKIT_UNUSED_ARG(stream);
    SILKIT_TRACE_METHOD_(_logger, "({})", static_cast<const void*>(&stream));

    ReceiveRemainingFromSharedMemory();

    _listener->OnPeerShutdown(this);
}

void VAsioPeer::OnTimerExpired(ITimer& timer)
{
    SILKIT_UNUSED_ARG(timer);
    SILKIT_TRACE_METHOD_(_logger, "({})", static_cast<const void*>(&timer));

    if (!_aggregatedMessages.empty())
    {
        _logger->MakeMessage(Services::Logging::Level::Warn, TopicOf(*this))
            .SetMessage("VAsioPeer: Automated flush of aggregation buffer has been triggered, since the "
                "maximum allowed time step duration of {}milliseconds has been exceeded. Consider switching off the "
                "message aggregation via the config option 'EnableMessageAggregation'.",
                _flushTimeout.count())
            .Dispatch();
        Flush();
    }
}


// ================================================================================
//  Shared memory
// ================================================================================

template <typename FunctionT>
void VAsioPeer::UseSharedMemory(FunctionT&& function)
{
    try
    {
        function();
    }
    catch (const VSilKit::ShmProtocolError& error)
    {
        _logger->MakeMessage(Services::Logging::Level::Error, TopicOf(*this))
            .SetMessage("Disconnecting from participant '{}', it does not use the shared memory correctly: {}",
                        _info.participantName, error.what())
            .Dispatch();
        _receivesFromSharedMemory = false;
        Shutdown();
    }
}

void VAsioPeer::Post(void (VAsioPeer::*function)())
{
    _ioContext->Post([self = std::weak_ptr<VAsioPeer*>{_self}, function] {
        // NB: the peer is also destroyed on the io thread
        if (const auto peer = self.lock())
        {
            ((*peer)->*function)();
        }
    });
}

auto VAsioPeer::IsPeerOnThisHost() const -> bool
{
    try
    {
        const Uri remote{GetRemoteAddress()};
        return remote.Type() == Uri::UriType::Local || remote.Host() == Uri{GetLocalAddress()}.Host();
    }
    catch (const std::exception&)
    {
        // already disconnected
        return false;
    }
}

void VAsioPeer::OfferSharedMemory()
{
    if (_sharedMemoryOptions.payloadPool == nullptr || _sharedMemory != nullptr || !IsPeerOnThisHost())
    {
        return;
    }

    try
    {
        _sharedMemory = VSilKit::ShmChannel::Create(_sharedMemoryOptions.payloadPool);
    }
    catch (const SilKitError& error)
    {
        _logger->MakeMessage(Services::Logging::Level::Warn, TopicOf(*this))
            .SetMessage("Cannot use shared memory with participant '{}', continuing with the socket: {}",
                        _info.participantName, error.what())
            .Dispatch();
        return;
    }

    SendSharedMemoryControl(SharedMemoryControlKind::Offer);
}

void VAsioPeer::HandleSharedMemoryControl(const SharedMemoryControl& control)
{
    UseSharedMemory([&] {
        const auto isWaitingForReply =
            _sharedMemory != nullptr && !_sendsThroughSharedMemory && !_receivesFromSharedMemory;
        const auto hasAccepted = _sharedMemory != nullptr && _sendsThroughSharedMemory && !_receivesFromSharedMemory;

        switch (control.kind)
        {
        case SharedMemoryControlKind::Offer:
            AcceptSharedMemory(control);
            return;
        case SharedMemoryControlKind::Accept:
            if (!isWaitingForReply)
            {
                break;
            }
            _sharedMemory->Unlink();
            SwitchSendingToSharedMemory(SharedMemoryControlKind::Switch);
            SwitchReceivingToSharedMemory();
            return;
        case SharedMemoryControlKind::Reject:
            if (!isWaitingForReply)
            {
                break;
            }
            _sharedMemory.reset();
            _logger->MakeMessage(Services::Logging::Level::Info, TopicOf(*this))
                .SetMessage("Participant '{}' cannot use shared memory with this participant, continuing with the "
                            "socket",
                            _info.participantName)
                .Dispatch();
            return;
        case SharedMemoryControlKind::Switch:
            if (!hasAccepted)
            {
                break;
            }
            SwitchReceivingToSharedMemory();
            return;
        case SharedMemoryControlKind::Doorbell:
            HandleDoorbell();
            return;
        case SharedMemoryControlKind::Invalid:
            break;
        }
        throw VSilKit::ShmProtocolError{"unexpected control message"};
    });
}

void VAsioPeer::HandleDoorbell()
{
    // NB: may arrive before the other side has switched, if it was sent because of messages from this side
    if (_sendsThroughSharedMemory && HasMessagesForSharedMemory())
    {
        SendThroughSharedMemory();
    }
    ReceiveFromSharedMemory();
}

auto VAsioPeer::HasMessagesForSharedMemory() -> bool
{
    std::unique_lock<std::mutex> lock{_sendingQueueMutex};
    return !_sharedMemorySendingQueue.empty();
}

void VAsioPeer::AcceptSharedMemory(const SharedMemoryControl& offer)
{
    if (_sharedMemoryOptions.payloadPool == nullptr || _sharedMemory != nullptr)
    {
        SendSharedMemoryControl(SharedMemoryControlKind::Reject);
        return;
    }

    try
    {
        _sharedMemory = VSilKit::ShmChannel::Open({offer.layoutVersion, offer.segmentName, offer.nonce},
                                                  _sharedMemoryOptions.payloadPool);
    }
    catch (const SilKitError& error)
    {
        _logger->MakeMessage(Services::Logging::Level::Info, TopicOf(*this))
            .SetMessage("Cannot use shared memory with participant '{}', continuing with the socket: {}",
                        _info.participantName, error.what())
            .Dispatch();
        SendSharedMemoryControl(SharedMemoryControlKind::Reject);
        return;
    }

    SwitchSendingToSharedMemory(SharedMemoryControlKind::Accept);
}

void VAsioPeer::SendSharedMemoryControl(SharedMemoryControlKind kind)
{
    SharedMemoryControl control;
    control.kind = kind;
    if (kind == SharedMemoryControlKind::Offer)
    {
        const auto& offer = _sharedMemory->GetOffer();
        control.layoutVersion = offer.layoutVersion;
        control.segmentName = offer.segmentName;
        control.nonce = offer.nonce;
    }

    SendItem item;
    item.SetMetadata(SerializedMessage{control}.ReleaseStorage());
    QueueForSocket(std::move(item));
}

void VAsioPeer::QueueForSocket(SendItem item)
{
    if (_isShuttingDown)
    {
        return;
    }

    {
        std::unique_lock<std::mutex> lock{_sendingQueueMutex};
        _sendingQueue.emplace_back(std::move(item));
    }
    StartAsyncWrite();
}

void VAsioPeer::SwitchSendingToSharedMemory(SharedMemoryControlKind kind)
{
    if (!_aggregatedMessages.empty())
    {
        Flush();
    }

    SharedMemoryControl control;
    control.kind = kind;
    SendItem item;
    item.SetMetadata(SerializedMessage{control}.ReleaseStorage());

    {
        // NB: no other message may get between the control message and the switch
        std::unique_lock<std::mutex> lock{_sendingQueueMutex};
        _sendingQueue.emplace_back(std::move(item));
        _sendsThroughSharedMemory = true;
    }
    StartAsyncWrite();
}

void VAsioPeer::SwitchReceivingToSharedMemory()
{
    _receivesFromSharedMemory = true;

    _logger->MakeMessage(Services::Logging::Level::Debug, TopicOf(*this))
        .SetMessage("Using shared memory with participant '{}'", _info.participantName)
        .Dispatch();

    ReceiveFromSharedMemory();
}

void VAsioPeer::SendThroughSharedMemory()
{
    UseSharedMemory([this] {
        while (!_isShuttingDown)
        {
            SendItem* item{nullptr};
            {
                std::unique_lock<std::mutex> lock{_sendingQueueMutex};
                if (!_sharedMemorySendingQueue.empty())
                {
                    // NB: stays valid, because items are only removed here, and only appended elsewhere
                    item = &_sharedMemorySendingQueue.front();
                }
            }
            if (item == nullptr)
            {
                _sharedMemory->SendPendingNotices();
                break;
            }

            // If the participants take turns in sending single messages, the message itself wakes up the other side.
            const auto result =
                IsTakingTurns() && _sharedMemory->TrySendDirectly(item->Size())
                    ? VSilKit::ShmChannel::SendResult::UseSocket
                    : _sharedMemory->TrySend({item->Metadata(), item->shared, item->sharedPos, item->sharedIsPayload});
            if (result == VSilKit::ShmChannel::SendResult::Full)
            {
                // continues with a doorbell
                break;
            }
            if (result == VSilKit::ShmChannel::SendResult::UseSocket)
            {
                QueueForSocket(std::move(*item));
            }

            ++_messagesSinceDoorbell;
            ++_messagesSentInThisTurn;
            _hasSentSinceLastReceive = true;

            std::unique_lock<std::mutex> lock{_sendingQueueMutex};
            _sharedMemorySendingQueue.pop_front();
        }
        ScheduleDoorbell();
    });
}

void VAsioPeer::ScheduleDoorbell()
{
    // NB: Not immediately, but when everything has been written that is ready to be sent, also to other peers. Writing
    //     to the socket takes longer than sending many messages through shared memory.
    if (!_doorbellIsScheduled && _sharedMemory->NeedsDoorbell())
    {
        if (_lastDoorbellWasForOneMessage && _messagesSinceDoorbell <= 1)
        {
            // The participants take turns in sending single messages, so there is nothing to wait for.
            RingDoorbell();
            return;
        }
        _doorbellIsScheduled = true;
        Post(&VAsioPeer::RingDoorbell);
    }
}

void VAsioPeer::RingDoorbell()
{
    _doorbellIsScheduled = false;
    if (!_isShuttingDown && _sharedMemory->ConsumeNeedsDoorbell())
    {
        _lastDoorbellWasForOneMessage = _messagesSinceDoorbell <= 1;
        _messagesSinceDoorbell = 0;

        SendItem item;
        item.SetMetadata(SilKit::Util::ToSpan(GetDoorbellMessage()));
        QueueForSocket(std::move(item));
    }
}

void VAsioPeer::ScheduleReceiveFromSharedMemory()
{
    if (!_receiveIsScheduled)
    {
        _receiveIsScheduled = true;
        Post(&VAsioPeer::ReceiveScheduledFromSharedMemory);
    }
}

void VAsioPeer::ReceiveScheduledFromSharedMemory()
{
    _receiveIsScheduled = false;
    ReceiveFromSharedMemory();
}

void VAsioPeer::ReceiveFromSharedMemory()
{
    if (!_receivesFromSharedMemory || _waitsForMessageFromSocket)
    {
        return;
    }

    UseSharedMemory([this] {
        size_t count{0};
        try
        {
            while (count < MaxSharedMemoryMessagesPerTurn && !_isShuttingDown)
            {
                auto message = _sharedMemory->TryReceive(*_receiveBlobPool);
                if (!message.has_value())
                {
                    break;
                }
                if (message->isInSocket)
                {
                    _waitsForMessageFromSocket = true;
                    break;
                }
                ++count;
                DeliverFromSharedMemory(std::move(*message));
            }
        }
        catch (const VSilKit::ShmProtocolError&)
        {
            throw;
        }
        catch (...)
        {
            // An error in the handler of one message must not stop the following ones.
            ScheduleReceiveFromSharedMemory();
            throw;
        }

        if (_isShuttingDown)
        {
            return;
        }

        _sharedMemory->SendPendingNotices();
        ScheduleDoorbell();

        if (_waitsForMessageFromSocket)
        {
            return;
        }
        if (count == MaxSharedMemoryMessagesPerTurn)
        {
            ScheduleReceiveFromSharedMemory();
            return;
        }
        if (_sharedMemoryOptions.spinDuration > 0us)
        {
            const auto now = std::chrono::steady_clock::now();
            if (count > 0)
            {
                _lastReceivedFromSharedMemory = now;
                _bothSidesSend = _hasSentSinceLastReceive;
                _hasSentSinceLastReceive = false;
            }
            if (_bothSidesSend && now - _lastReceivedFromSharedMemory < _sharedMemoryOptions.spinDuration)
            {
                ScheduleReceiveFromSharedMemory();
                return;
            }
        }
        if (!_sharedMemory->PrepareToSleep())
        {
            ScheduleReceiveFromSharedMemory();
        }
    });
}

void VAsioPeer::EndTurn()
{
    if (_messagesSentInThisTurn > 0)
    {
        _hasSentOneMessageInLastTurn = _messagesSentInThisTurn == 1;
        _messagesSentInThisTurn = 0;
    }
}

auto VAsioPeer::IsTakingTurns() const -> bool
{
    return _hasSentOneMessageInLastTurn && _messagesSentInThisTurn == 0;
}

void VAsioPeer::DeliverFromSharedMemory(VSilKit::ShmChannel::IncomingMessage incoming)
{
    EndTurn();

    SerializedMessage message{std::move(incoming.metadata), std::move(incoming.payload), incoming.payloadPos};
    message.SetProtocolVersion(GetProtocolVersion());

    _peerMetrics->RxBytes(message.GetStorageSize());
    _peerMetrics->RxPacket();

    _listener->OnSocketData(this, message);
}

void VAsioPeer::DeliverInOrder(SerializedMessage& messageFromSocket)
{
    UseSharedMemory([&] {
        // Everything in front of the mark of this message comes first. If there is no mark yet, the other side has sent
        // it instead of a doorbell, and nothing in the ring is older.
        auto continuesWithRing = _waitsForMessageFromSocket;
        while (!_waitsForMessageFromSocket)
        {
            auto message = _sharedMemory->TryReceive(*_receiveBlobPool);
            if (!message.has_value())
            {
                break;
            }
            continuesWithRing = true;
            if (message->isInSocket)
            {
                break;
            }
            DeliverFromSharedMemory(std::move(*message));
            if (_isShuttingDown)
            {
                return;
            }
        }
        _waitsForMessageFromSocket = false;
        _sharedMemory->CountMessageFromSocket();

        if (_sharedMemoryOptions.spinDuration > 0us)
        {
            _lastReceivedFromSharedMemory = std::chrono::steady_clock::now();
            _bothSidesSend = _hasSentSinceLastReceive;
            _hasSentSinceLastReceive = false;
            if (_bothSidesSend)
            {
                _sharedMemory->StayAwake();
                continuesWithRing = true;
            }
        }
        if (continuesWithRing)
        {
            // NB: before the message is handled, because the handler may throw
            ScheduleReceiveFromSharedMemory();
        }

        EndTurn();
        _listener->OnSocketData(this, messageFromSocket);
    });
}

void VAsioPeer::ReceiveRemainingFromSharedMemory()
{
    if (!_receivesFromSharedMemory || _isShuttingDown || _waitsForMessageFromSocket)
    {
        return;
    }

    // The other side has written these messages before it disconnected. NB: Limited, because the memory is still shared.
    constexpr size_t maximumCount{100'000};
    for (size_t count = 0; count < maximumCount; ++count)
    {
        try
        {
            auto message = _sharedMemory->TryReceive(*_receiveBlobPool);
            if (!message.has_value() || message->isInSocket)
            {
                break;
            }
            DeliverFromSharedMemory(std::move(*message));
        }
        catch (const VSilKit::ShmProtocolError&)
        {
            break;
        }
        catch (const std::exception& error)
        {
            _logger->MakeMessage(Services::Logging::Level::Error, TopicOf(*this))
                .SetMessage("Error while receiving the last messages of participant '{}': {}", _info.participantName,
                            error.what())
                .Dispatch();
        }
    }
    _receivesFromSharedMemory = false;
}

void VAsioPeer::EnableAggregation()
{
    _useAggregation = true;

    _logger->MakeMessage(Services::Logging::Level::Debug, TopicOf(*this))
        .SetMessage("VAsioPeer: Enable aggregation for peer {}", _info.participantName)
        .Dispatch();
}

void VAsioPeer::InitializeMetrics(VSilKit::IMetricsManager* manager)
{
    _peerMetrics->InitializeMetrics(manager, this);
}

} // namespace Core
} // namespace SilKit


#undef SILKIT_TRACE_METHOD_
