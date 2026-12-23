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

void VAsioPeer::DispatchBlob(SilKit::Util::SharedSpan<uint8_t> blob)
{
    SerializedMessage message{std::move(blob)};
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
