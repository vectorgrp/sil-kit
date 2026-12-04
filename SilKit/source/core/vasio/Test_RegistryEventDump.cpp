// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/RegistryEventDump.hpp"

#include <chrono>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace {

using SilKit::Core::RegistryEventDump;

class GroupedNumbers : public std::numpunct<char>
{
    auto do_grouping() const -> std::string override
    {
        return "\3";
    }
    auto do_thousands_sep() const -> char override
    {
        return ',';
    }
};

class MockNextListener : public SilKit::Core::IRegistryEventListener
{
public:
    MOCK_METHOD(void, OnLoggerCreated, (SilKit::Services::Logging::ILoggerInternal*), (override));
    MOCK_METHOD(void, OnRegistryUri, (const std::string&), (override));
    MOCK_METHOD(void, OnGenerationCreated, (const std::string&, uint64_t), (override));
    MOCK_METHOD(void, OnGenerationStateChanged,
                (const std::string&, uint64_t, SilKit::Services::Orchestration::SystemState), (override));
    MOCK_METHOD(void, OnGenerationRemoved, (const std::string&, uint64_t), (override));
    MOCK_METHOD(void, OnParticipantConnected, (const std::string&, const std::string&, std::optional<uint64_t>),
                (override));
    MOCK_METHOD(void, OnParticipantDisconnected, (const std::string&, const std::string&, std::optional<uint64_t>),
                (override));
    MOCK_METHOD(void, OnRequiredParticipantsUpdate,
                (const std::string&, const std::string&, SilKit::Util::Span<const std::string>,
                 std::optional<uint64_t>),
                (override));
    MOCK_METHOD(void, OnParticipantStatusUpdate,
                (const std::string&, const std::string&, const SilKit::Services::Orchestration::ParticipantStatus&,
                 std::optional<uint64_t>),
                (override));
    MOCK_METHOD(void, OnServiceDiscoveryEvent,
                (const std::string&, const std::string&, const SilKit::Core::Discovery::ServiceDiscoveryEvent&),
                (override));
    MOCK_METHOD(void, OnMetricsUpdate, (const std::string&, const std::string&, const VSilKit::MetricsUpdate&),
                (override));
};

auto Lines(const std::string& text) -> std::vector<std::string>
{
    std::vector<std::string> lines;
    std::istringstream in{text};
    for (std::string line; std::getline(in, line);)
    {
        lines.push_back(line);
    }
    return lines;
}

// The quote, the backslash, every C0 control character and a non-ASCII character, as JSON
const std::string rawText = [] {
    std::string text = "\"\\";
    for (char ch = 0; ch < 0x20; ++ch)
    {
        text += ch;
    }
    return text + "\xc3\xa9";
}();

const std::string escapedText = [] {
    std::string text = R"(\"\\)";
    constexpr char hex[] = "0123456789abcdef";
    for (int ch = 0; ch < 0x20; ++ch)
    {
        text += std::string{"\\u00"} + hex[ch >> 4] + hex[ch & 0x0f];
    }
    return text + "\xc3\xa9";
}();

TEST(Test_RegistryEventDump, writes_one_json_line_per_event_and_escapes_strings)
{
    // the dump must not depend on the global locale
    const auto previousLocale = std::locale::global(std::locale{std::locale::classic(), new GroupedNumbers});

    std::ostringstream out;
    RegistryEventDump dump{out, nullptr};
    constexpr auto max = std::numeric_limits<uint64_t>::max();

    dump.OnLoggerCreated(nullptr);
    dump.OnRegistryUri(rawText);
    dump.OnGenerationCreated(rawText, max);
    dump.OnGenerationStateChanged(rawText, 1234567, SilKit::Services::Orchestration::SystemState::Running);
    dump.OnGenerationRemoved("", 1);
    dump.OnParticipantConnected("sim", "A", 1);
    dump.OnParticipantDisconnected("sim", "A", std::nullopt);
    const std::vector<std::string> required{rawText, "", "123"};
    dump.OnRequiredParticipantsUpdate("sim", "A", required, 2);
    dump.OnRequiredParticipantsUpdate("", "", {}, std::nullopt);

    SilKit::Services::Orchestration::ParticipantStatus status;
    status.state = SilKit::Services::Orchestration::ParticipantState::Running;
    status.enterReason = rawText;
    status.enterTime = std::chrono::system_clock::time_point{std::chrono::milliseconds{-123}};
    status.refreshTime = std::chrono::system_clock::time_point{std::chrono::milliseconds{456}};
    dump.OnParticipantStatusUpdate("sim", "A", status, 1);

    SilKit::Core::Discovery::ServiceDiscoveryEvent service;
    service.type = SilKit::Core::Discovery::ServiceDiscoveryEvent::Type::ServiceCreated;
    service.serviceDescriptor.SetParticipantNameAndComputeId("P");
    service.serviceDescriptor.SetServiceId(max);
    service.serviceDescriptor.SetServiceName("S");
    service.serviceDescriptor.SetNetworkName("N");
    service.serviceDescriptor.SetSupplementalData({{"k", "v"}});
    dump.OnServiceDiscoveryEvent("sim", "A", service);

    dump.OnMetricsUpdate("sim", "A",
                         {{{1, "attr", VSilKit::MetricKind::ATTRIBUTE, "x"},
                           {2, "counter", VSilKit::MetricKind::COUNTER, "18446744073709551615"},
                           {3, "list", VSilKit::MetricKind::STRING_LIST, "[\"123\"]"}}});
    dump.OnMetricsUpdate("", "", {});

    std::locale::global(previousLocale);

    const std::string p = R"({"source":"silkit_registry","version":1,"type":)";
    const auto esc = escapedText;
    const auto lines = Lines(out.str());
    ASSERT_EQ(lines.size(), 13u);
    EXPECT_EQ(lines[0], p + R"("logger_created"})");
    EXPECT_EQ(lines[1], p + R"("registry_uri","uri":")" + esc + R"("})");
    EXPECT_EQ(lines[2], p + R"("generation_created","simulation":")" + esc + R"(","generation":18446744073709551615})");
    EXPECT_EQ(lines[3], p + R"("generation_state_changed","simulation":")" + esc
                            + R"(","generation":1234567,"state":"Running"})");
    EXPECT_EQ(lines[4], p + R"("generation_removed","simulation":"","generation":1})");
    EXPECT_EQ(lines[5], p + R"("participant_connected","simulation":"sim","name":"A","generation":1})");
    EXPECT_EQ(lines[6], p + R"("participant_disconnected","simulation":"sim","name":"A","generation":null})");
    EXPECT_EQ(lines[7], p + R"("required_participants","simulation":"sim","name":"A","generation":2,"required":[")"
                            + esc + R"(","","123"]})");
    EXPECT_EQ(lines[8], p + R"("required_participants","simulation":"","name":"","generation":null,"required":[]})");
    EXPECT_EQ(lines[9], p + R"("participant_status","simulation":"sim","name":"A","generation":1,"state":"Running",)"
                            + R"("enter_reason":")" + esc
                            + R"(","enter_time_ns":-123000000,"refresh_time_ns":456000000})");
    EXPECT_THAT(lines[10],
                testing::StartsWith(p + R"("service_discovery","simulation":"sim","name":"A","event":1,)"
                                    + R"("service":{"id":18446744073709551615,"name":"S","participant_name":"P",)"));
    EXPECT_THAT(lines[10], testing::HasSubstr(R"("network_name":"N",)"));
    EXPECT_THAT(lines[10], testing::EndsWith(R"("supplemental":{"k":"v"}}})"));
    const auto expectedMetrics = p + R"("metrics","simulation":"sim","origin":"A","metrics":[)"
                                 + R"({"timestamp_ns":1,"name":"attr","kind":3,"value":"x"},)"
                                 + R"({"timestamp_ns":2,"name":"counter","kind":0,"value":"18446744073709551615"},)"
                                 + R"({"timestamp_ns":3,"name":"list","kind":2,"value":"[\"123\"]"}]})";
    EXPECT_EQ(lines[11], expectedMetrics);
    EXPECT_EQ(lines[12], p + R"("metrics","simulation":"","origin":"","metrics":[]})");
}

TEST(Test_RegistryEventDump, forwards_every_event_to_the_next_listener)
{
    std::ostringstream out;
    testing::StrictMock<MockNextListener> next;
    RegistryEventDump dump{out, &next};

    EXPECT_CALL(next, OnLoggerCreated(nullptr));
    EXPECT_CALL(next, OnRegistryUri("uri"));
    EXPECT_CALL(next, OnGenerationCreated("sim", 1));
    EXPECT_CALL(next, OnGenerationStateChanged("sim", 1, SilKit::Services::Orchestration::SystemState::Running));
    EXPECT_CALL(next, OnGenerationRemoved("sim", 1));
    EXPECT_CALL(next, OnParticipantConnected("sim", "A", std::optional<uint64_t>{1}));
    EXPECT_CALL(next, OnParticipantDisconnected("sim", "A", std::optional<uint64_t>{}));
    EXPECT_CALL(next, OnRequiredParticipantsUpdate("sim", "A", testing::_, std::optional<uint64_t>{1}));
    EXPECT_CALL(next, OnParticipantStatusUpdate("sim", "A", testing::_, std::optional<uint64_t>{1}));
    EXPECT_CALL(next, OnServiceDiscoveryEvent("sim", "A", testing::_));
    EXPECT_CALL(next, OnMetricsUpdate("sim", "A", testing::_));

    dump.OnLoggerCreated(nullptr);
    dump.OnRegistryUri("uri");
    dump.OnGenerationCreated("sim", 1);
    dump.OnGenerationStateChanged("sim", 1, SilKit::Services::Orchestration::SystemState::Running);
    dump.OnGenerationRemoved("sim", 1);
    dump.OnParticipantConnected("sim", "A", 1);
    dump.OnParticipantDisconnected("sim", "A", std::nullopt);
    dump.OnRequiredParticipantsUpdate("sim", "A", {}, 1);
    dump.OnParticipantStatusUpdate("sim", "A", {}, 1);
    dump.OnServiceDiscoveryEvent("sim", "A", {});
    dump.OnMetricsUpdate("sim", "A", {});

    EXPECT_EQ(Lines(out.str()).size(), 11u);
}

TEST(Test_RegistryEventDump, a_failing_sink_disables_the_dump_but_not_the_forwarding)
{
    std::ostringstream out;
    out.setstate(std::ios_base::badbit);
    testing::StrictMock<MockNextListener> next;
    RegistryEventDump dump{out, &next};

    EXPECT_CALL(next, OnGenerationCreated("sim", 1)).Times(2);
    testing::internal::CaptureStderr();
    dump.OnGenerationCreated("sim", 1);
    dump.OnGenerationCreated("sim", 1);
    const auto err = testing::internal::GetCapturedStderr();

    // the failure is reported exactly once
    EXPECT_EQ(err.find("cannot write"), err.rfind("cannot write"));
    EXPECT_NE(err.find("cannot write"), std::string::npos);
}

} // namespace
