// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <vector>
#include <array>
#include <cstdint>
#include <string>

#include "core/vasio/VAsioPeerInfo.hpp"
#include "core/internal/ProtocolVersion.hpp" // for current ProtocolVersion in RegistryMsgHeader

namespace SilKit {
namespace Core {

// 'V' = 0x56, 'I' = 0x49, 'B' = 0x42, '-' = 0x2d
static constexpr uint32_t REGISTRY_MESSAGE_HEADER_PREAMBLE_VALUE = 0x2d424956;
static constexpr std::array<uint8_t, 4> REGISTRY_MESSAGE_HEADER_PREAMBLE_BYTES = {'V', 'I', 'B', '-'};

struct RegistryMsgHeader
{
    uint32_t preamble{REGISTRY_MESSAGE_HEADER_PREAMBLE_VALUE};
    // If versionHigh/Low changes here, update SIL Kit version range .
    // Also, ensure backwards compatibility in the Ser/Des code path.
    // See VAsioProtcolVersion.hpp
    uint16_t versionHigh;
    uint16_t versionLow;
    RegistryMsgHeader()
        : versionHigh{CurrentProtocolVersion().major}
        , versionLow{CurrentProtocolVersion().minor}
    {
    }
};

struct VAsioMsgSubscriber
{
    EndpointId receiverIdx;
    std::string networkName;
    std::string msgTypeName;
    uint32_t version{0};
};

struct SubscriptionAcknowledge
{
    enum class Status : uint8_t
    {
        Failed = 0,
        Success = 1
    };
    Status status;
    VAsioMsgSubscriber subscriber;
};

struct ParticipantAnnouncement
{
    RegistryMsgHeader messageHeader;
    SilKit::Core::VAsioPeerInfo peerInfo;
    std::string simulationName;
};

struct ParticipantAnnouncementReply
{
    RegistryMsgHeader remoteHeader;
    enum class Status : uint8_t
    {
        Failed = 0,
        Success = 1
    };
    Status status{Status::Failed}; //default for failure to deserialize
    std::vector<VAsioMsgSubscriber> subscribers;

    /// Diagnostic message (for Status::Failed). Added in 4.0.8.
    std::string diagnostic;
};

struct KnownParticipants
{
    RegistryMsgHeader messageHeader;
    std::vector<SilKit::Core::VAsioPeerInfo> peerInfos;
};

struct RemoteParticipantConnectRequest
{
    enum Status : uint8_t
    {
        INVALID = 0,
        REQUEST = 1,
        CONNECTING = 2,
        FAILED_TO_CONNECT = 3,
        ANNOUNCEMENT = 4,
    };

    RegistryMsgHeader messageHeader;

    //! Peer that initially attempted to connect directly, but failed.
    SilKit::Core::VAsioPeerInfo requestOrigin;
    //! The peer that could not be connected to directly. This peer is instructed to initiate the remote connection.
    SilKit::Core::VAsioPeerInfo requestTarget;
    Status status{INVALID};
};

enum class RegistryMessageKind : uint8_t
{
    Invalid = 0,
    // !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
    // !! DO NOT CHANGE THE VALUE OF ParticipantAnnouncement !!
    // !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
    // The ParticipantAnnouncement is the first message transmitted over a new
    // connection and carries the protocol version. Thus, changing the enum
    // value of ParticipantAnnouncement will break protocol break detections
    // with older participants.
    ParticipantAnnouncement = 1,
    ParticipantAnnouncementReply = 2,
    KnownParticipants = 3,
    RemoteParticipantConnectRequest = 4,
};

struct ProxyMessageHeader
{
    uint8_t version;
};

struct ProxyMessage
{
    ProxyMessageHeader header{0};
    std::string source;
    std::string destination;
    std::vector<uint8_t> payload;
};

enum class SharedMemoryControlKind : uint8_t
{
    Invalid = 0,
    //! The connecting side has created shared memory.
    Offer = 1,
    //! The accepting side has mapped it. All further messages from this side are sent through shared memory.
    Accept = 2,
    //! The accepting side cannot use it, both sides stay on the socket.
    Reject = 3,
    //! All further messages from the connecting side are sent through shared memory.
    Switch = 4,
    //! There is something to do in shared memory: messages to read, or space to write.
    Doorbell = 5,
};

//! Controls the use of shared memory for the connection on which it is sent.
struct SharedMemoryControl
{
    SharedMemoryControlKind kind{SharedMemoryControlKind::Invalid};

    // Only for SharedMemoryControlKind::Offer, see VSilKit::ShmChannelOffer
    uint32_t layoutVersion{0};
    std::string segmentName;
    std::array<uint8_t, 16> nonce{};
};

enum class MessageAggregationKind : uint8_t
{
    UserDataMessage = 0,
    FlushAggregationMessage = 1,
    Other = 2,
};

// ================================================================================
//  Inline Implementations
// ================================================================================
inline bool operator!=(const RegistryMsgHeader& lhs, const RegistryMsgHeader& rhs)
{
    return lhs.preamble != rhs.preamble || lhs.versionHigh != rhs.versionHigh || lhs.versionLow != rhs.versionLow;
}

inline bool operator==(const RegistryMsgHeader& lhs, const RegistryMsgHeader& rhs)
{
    return lhs.preamble == rhs.preamble && lhs.versionHigh == rhs.versionHigh && lhs.versionLow == rhs.versionLow;
}

inline bool operator==(const VAsioMsgSubscriber& lhs, const VAsioMsgSubscriber& rhs)
{
    return lhs.receiverIdx == rhs.receiverIdx && lhs.networkName == rhs.networkName
           && lhs.msgTypeName == rhs.msgTypeName;
}

} // namespace Core
} // namespace SilKit
