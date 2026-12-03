// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <iosfwd>

#include "core/vasio/IRegistryEventListener.hpp"

namespace SilKit {
namespace Core {

/*! Writes every registry event as one JSON object per line (NDJSON) and forwards the event unchanged to an optional
 *  next listener (e.g. the dashboard).
 *
 *  Each line has the fields "source" ("silkit_registry"), "version" (1), "type" and the event specific fields.
 *  Absent generations and empty simulation names are written as null and "" respectively.
 *
 *  The sink and the next listener are borrowed and must outlive the registry. If writing to the sink fails, the
 *  dump is disabled and a single message is printed to stderr; forwarding is not affected.
 */
class RegistryEventDump final : public IRegistryEventListener
{
public:
    RegistryEventDump(std::ostream& out, IRegistryEventListener* next);

    void OnLoggerCreated(Services::Logging::ILoggerInternal* logger) override;
    void OnRegistryUri(const std::string& registryUri) override;
    void OnGenerationCreated(const std::string& simulationName, uint64_t generation) override;
    void OnGenerationStateChanged(const std::string& simulationName, uint64_t generation,
                                  Services::Orchestration::SystemState state) override;
    void OnGenerationRemoved(const std::string& simulationName, uint64_t generation) override;
    void OnParticipantConnected(const std::string& simulationName, const std::string& participantName,
                                std::optional<uint64_t> generation) override;
    void OnParticipantDisconnected(const std::string& simulationName, const std::string& participantName,
                                   std::optional<uint64_t> generation) override;
    void OnRequiredParticipantsUpdate(const std::string& simulationName, const std::string& participantName,
                                      Util::Span<const std::string> requiredParticipantNames,
                                      std::optional<uint64_t> generation) override;
    void OnParticipantStatusUpdate(const std::string& simulationName, const std::string& participantName,
                                   const Services::Orchestration::ParticipantStatus& participantStatus,
                                   std::optional<uint64_t> generation) override;
    void OnServiceDiscoveryEvent(const std::string& simulationName, const std::string& participantName,
                                 const Discovery::ServiceDiscoveryEvent& serviceDiscoveryEvent) override;
    void OnMetricsUpdate(const std::string& simulationName, const std::string& origin,
                         const VSilKit::MetricsUpdate& metricsUpdate) override;

private:
    template <typename Writer>
    void Dump(const char* event, Writer write);

    std::ostream* _out;
    IRegistryEventListener* _next;
    bool _failed{false};
};

} // namespace Core
} // namespace SilKit
