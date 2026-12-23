// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <utility>

#include "core/vasio/SerializedMessage.hpp"
#include "util/SharedSpan.hpp"

namespace SilKit {
namespace Core {

/*! \brief A simulation message serialized once for delivery to any number of peers.
 *
 * Receivers differ only in the remote index of the network header, so each peer sends its own
 * patched copy of the metadata together with the shared bytes. Relies on simulation message serdes
 * being independent of the protocol version, see README-network-compatibility.md.
 */
class SharedSerializedMessage
{
public:
    //! Messages up to this size are not worth sharing, all of their bytes are metadata.
    static constexpr size_t MaxUnsharedSize{128};

    template <typename MessageT>
    SharedSerializedMessage(const MessageT& message, EndpointAddress endpointAddress);

    //! \brief The bytes each peer copies, carrying a placeholder remote index that the sender patches.
    auto Metadata() const -> Util::Span<const uint8_t>;
    //! \brief The bytes shared between all peers, which belong at SharedPos() of the metadata. May be empty.
    auto Shared() const -> const Util::SharedSpan<uint8_t>&;
    auto SharedPos() const -> size_t;
    //! \brief True if the shared bytes are the payload, false if they are everything behind the header.
    auto SharedIsPayload() const -> bool;

    auto RemoteIndexOffset() const -> size_t;
    auto TotalSize() const -> size_t;
    auto GetAggregationKind() const -> MessageAggregationKind;

private:
    std::vector<uint8_t> _metadata;
    Util::SharedSpan<uint8_t> _shared;
    size_t _sharedPos{0};
    bool _sharedIsPayload{false};
    size_t _remoteIndexOffset{0};
    MessageAggregationKind _aggregationKind{MessageAggregationKind::Other};
};

// ================================================================================
//  Inline Implementations
// ================================================================================

template <typename MessageT>
SharedSerializedMessage::SharedSerializedMessage(const MessageT& message, EndpointAddress endpointAddress)
{
    // The remote index is patched per peer, so serialize with a placeholder.
    SerializedMessage serialized{message, endpointAddress, EndpointId{0}};

    const auto headerSize = serialized.GetHeaderSize();
    _remoteIndexOffset = serialized.GetRemoteIndexOffset();
    _aggregationKind = serialized.GetAggregationKind();

    auto parts = serialized.ReleaseParts();

    if (parts.payload.empty() && parts.metadata.size() > MaxUnsharedSize)
    {
        // without an out-of-line payload, share everything after the network header
        _metadata.assign(parts.metadata.begin(), parts.metadata.begin() + static_cast<std::ptrdiff_t>(headerSize));
        const auto bodySize = parts.metadata.size() - headerSize;
        _shared = Util::SharedSpan<uint8_t>{std::move(parts.metadata)}.Subspan(headerSize, bodySize);
        _sharedPos = headerSize;
        return;
    }

    _metadata = std::move(parts.metadata);
    _shared = std::move(parts.payload);
    _sharedPos = parts.payloadPos;
    _sharedIsPayload = !_shared.empty();
}

inline auto SharedSerializedMessage::Metadata() const -> Util::Span<const uint8_t>
{
    return Util::ToSpan(_metadata);
}

inline auto SharedSerializedMessage::Shared() const -> const Util::SharedSpan<uint8_t>&
{
    return _shared;
}

inline auto SharedSerializedMessage::SharedPos() const -> size_t
{
    return _sharedPos;
}

inline auto SharedSerializedMessage::SharedIsPayload() const -> bool
{
    return _sharedIsPayload;
}

inline auto SharedSerializedMessage::RemoteIndexOffset() const -> size_t
{
    return _remoteIndexOffset;
}

inline auto SharedSerializedMessage::TotalSize() const -> size_t
{
    return _metadata.size() + _shared.size();
}

inline auto SharedSerializedMessage::GetAggregationKind() const -> MessageAggregationKind
{
    return _aggregationKind;
}

} // namespace Core
} // namespace SilKit
