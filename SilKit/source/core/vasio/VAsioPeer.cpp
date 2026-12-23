// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/VAsioPeer.hpp"

#include <array>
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
    : _listener{listener}
    , _ioContext{ioContext}
    , _socket{std::move(stream)}
    , _logger{logger}
    , _msgBuffer{4096}
    , _receiveBlobPool{receiveBlobPool}
    , _peerMetrics{std::move(peerMetrics)}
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

    // NB: same encoding as MessageBuffer uses for an EndpointId.
    std::memcpy(item.MutableMetadata() + msg.RemoteIndexOffset(), &remoteIdx, sizeof(remoteIdx));

    DispatchSendItem(std::move(item), msg.GetAggregationKind());
}

void VAsioPeer::DispatchSendItem(SendItem item, MessageAggregationKind aggregationKind)
{
    if (_useAggregation && aggregationKind == MessageAggregationKind::UserDataMessage)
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

auto VAsioPeer::SendItem::Segments() const -> std::array<SilKit::Util::Span<const uint8_t>, 3>
{
    using ByteSpan = SilKit::Util::Span<const uint8_t>;

    const auto metadata = ownedMetadata.empty() ? ByteSpan{inlineMetadata.data(), inlineSize}
                                                : ByteSpan{ownedMetadata.data(), ownedMetadata.size()};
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
        if (_currentMsgSize == 0 || _currentMsgSize > 1024 * 1024 * 1024)
        {
            _logger->MakeMessage(Services::Logging::Level::Error, TopicOf(*this))
                .SetMessage("Received invalid Message Size: {}", _currentMsgSize.load())
                .Dispatch();
            Shutdown();
            break;
        }


        if (_msgBuffer.Size() < _currentMsgSize)
        {
            if (_msgBuffer.Capacity() < _currentMsgSize)
            {
                // Continue in the blob of the message, which saves copying the rest of it out of the ring buffer.
                _directBlob = _receiveBlobPool->Acquire(_currentMsgSize);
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
            DispatchBlob(std::move(currentMsg), blobSize);
        }
    }
}

void VAsioPeer::DispatchBlob(std::shared_ptr<std::vector<uint8_t>> blob, size_t size)
{
    SerializedMessage message{SilKit::Util::SharedSpan<uint8_t>{std::move(blob)}.Subspan(0, size)};
    message.SetProtocolVersion(GetProtocolVersion());

    _peerMetrics->RxBytes(message.GetStorageSize());
    _peerMetrics->RxPacket();

    _listener->OnSocketData(this, message);

    _currentMsgSize = 0u;
}


// IRawByteStreamListener


void VAsioPeer::OnAsyncReadSomeDone(IRawByteStream& stream, size_t bytesTransferred)
{
    SILKIT_UNUSED_ARG(stream);
    SILKIT_TRACE_METHOD_(_logger, "({}, {})", static_cast<const void*>(&stream), bytesTransferred);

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

        // NB: moved, so that the blob returns to the pool once the message has been handled.
        DispatchBlob(std::move(_directBlob), _directBlobFilled);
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
