// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "config/ConfigOverlay.hpp"

#include "silkit/participant/exception.hpp"

#include <sstream>
#include <string>
#include <vector>

#include "config/ParticipantConfigurationFromXImpl.hpp"
#include "config/YamlParser.hpp"
#include "config/YamlValidator.hpp"

#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace {

using namespace SilKit::Config;

//! For the tests that do not look at the warnings. It overloads the function of the library by its arguments.
auto ApplyConfigOverlay(const ParticipantConfiguration& base, const std::string& overlayJson)
    -> ParticipantConfiguration
{
    std::vector<std::string> warnings;
    return SilKit::Config::ApplyConfigOverlay(base, overlayJson, warnings);
}

auto MakeBase() -> ParticipantConfiguration
{
    ParticipantConfiguration cfg;
    cfg.schemaVersion = "1";
    cfg.participantName = "P1";
    cfg.middleware.registryUri = "silkit://localhost:8500";

    CanController can1;
    can1.name = "CAN1";
    can1.network = "Net1";
    can1.useTraceSinks = {"Sink1"};
    CanController can2;
    can2.name = "CAN2";
    can2.network = "Net2";
    cfg.canControllers = {can1, can2};

    return cfg;
}

//! MakeBase with the trace sinks Sink1 and Sink2 (CAN1 uses Sink1) and the trace source Source1.
auto MakeBaseWithTracing() -> ParticipantConfiguration
{
    auto cfg = MakeBase();

    TraceSink sink1;
    sink1.name = "Sink1";
    sink1.type = TraceSink::Type::PcapFile;
    sink1.outputPath = "one.pcap";
    TraceSink sink2 = sink1;
    sink2.name = "Sink2";
    sink2.outputPath = "two.pcap";
    cfg.tracing.traceSinks = {sink1, sink2};

    TraceSource source1;
    source1.name = "Source1";
    source1.type = TraceSource::Type::PcapFile;
    source1.inputPath = "in.pcap";
    cfg.tracing.traceSources = {source1};

    return cfg;
}

TEST(Test_ConfigOverlay, an_empty_overlay_keeps_the_configuration)
{
    const auto base = MakeBase();
    EXPECT_EQ(ApplyConfigOverlay(base, "{}"), base);
}

TEST(Test_ConfigOverlay, the_full_configuration_survives_the_round_trip)
{
    for (const auto* file : {"ParticipantConfiguration_Full.json", "ParticipantConfiguration_Full.yaml"})
    {
        auto cfg = ParticipantConfigurationFromFileImpl(file);
        const auto& base = dynamic_cast<const ParticipantConfiguration&>(*cfg);

        const auto merged = ApplyConfigOverlay(base, "{}");

        EXPECT_EQ(merged, base) << file;
        // operator== of the participant configuration does not compare the middleware.
        EXPECT_EQ(merged.middleware, base.middleware) << file;
    }
}

TEST(Test_ConfigOverlay, scalars_replace_the_configured_value)
{
    const auto result = ApplyConfigOverlay(MakeBase(), R"({"ParticipantName": "Renamed"})");

    EXPECT_EQ(result.participantName, "Renamed");
    EXPECT_EQ(result.middleware.registryUri, "silkit://localhost:8500");
}

TEST(Test_ConfigOverlay, objects_merge_key_by_key)
{
    const auto result = ApplyConfigOverlay(MakeBase(), R"({"Middleware": {"ConnectAttempts": 7}})");

    EXPECT_EQ(result.middleware.connectAttempts, 7);
    EXPECT_EQ(result.middleware.registryUri, "silkit://localhost:8500");
}

TEST(Test_ConfigOverlay, named_lists_merge_by_name_and_keep_the_other_fields)
{
    const auto result = ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN1", "Network": "Other"}]})");

    ASSERT_EQ(result.canControllers.size(), 2u);
    EXPECT_EQ(result.canControllers[0].name, "CAN1");
    EXPECT_EQ(result.canControllers[0].network, "Other");
    EXPECT_THAT(result.canControllers[0].useTraceSinks, testing::ElementsAre("Sink1"));
    EXPECT_EQ(result.canControllers[1].name, "CAN2");
    EXPECT_EQ(result.canControllers[1].network, "Net2");
}

TEST(Test_ConfigOverlay, named_lists_append_entries_with_a_new_name)
{
    const auto result = ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN3", "Network": "Net3"}]})");

    ASSERT_EQ(result.canControllers.size(), 3u);
    EXPECT_EQ(result.canControllers[2].name, "CAN3");
    EXPECT_EQ(result.canControllers[2].network, "Net3");
}

TEST(Test_ConfigOverlay, lists_that_are_not_merged_by_name_are_replaced)
{
    auto base = MakeBase();
    base.middleware.acceptorUris = {"tcp://a:1", "tcp://b:2"};

    const auto result = ApplyConfigOverlay(base, R"({"Middleware": {"AcceptorUris": ["tcp://c:3"]}})");

    EXPECT_THAT(result.middleware.acceptorUris, testing::ElementsAre("tcp://c:3"));
}

TEST(Test_ConfigOverlay, unknown_keys_are_errors)
{
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"NoSuchSection": 1})"), SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN1", "Netwrok": "X"}]})"),
                 SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"Middleware": {"NoSuchSetting": 1}})"), SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, unknown_keys_in_a_new_subtree_are_errors)
{
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN3", "Netwrok": "X"}]})"),
                 SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, unknown_keys_with_a_null_value_are_errors)
{
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"NoSuchSection": null})"), SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN1", "Netwrok": null}]})"),
                 SilKit::ConfigurationError);
    // in a new subtree, where the null would be dropped by the merge
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN3", "Netwrok": null}]})"),
                 SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, a_known_key_at_the_wrong_place_is_an_error)
{
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"Middleware": {"ParticipantName": "X"}})"),
                 SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, the_diagnostic_of_an_unknown_key_names_the_key)
{
    try
    {
        ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN1", "Netwrok": "X"}]})");
        FAIL() << "expected a ConfigurationError";
    }
    catch (const SilKit::ConfigurationError& error)
    {
        EXPECT_THAT(error.what(), testing::HasSubstr("Netwrok"));
    }
}

TEST(Test_ConfigOverlay, a_partial_overlay_without_schema_version_is_valid)
{
    EXPECT_NO_THROW(ApplyConfigOverlay(MakeBase(), R"({"Middleware": {"ConnectAttempts": 2}})"));
}

TEST(Test_ConfigOverlay, null_deletes_a_key_and_the_reader_default_applies)
{
    auto base = MakeBase();
    base.middleware.connectAttempts = 7;

    const auto result = ApplyConfigOverlay(base, R"({"Middleware": {"ConnectAttempts": null}})");

    EXPECT_EQ(result.middleware.connectAttempts, Middleware{}.connectAttempts);
    EXPECT_EQ(result.middleware.registryUri, "silkit://localhost:8500");
}

TEST(Test_ConfigOverlay, null_deletes_a_key_of_a_named_list_entry)
{
    auto base = MakeBase();
    base.canControllers[0].replay.useTraceSource = "Source1";

    const auto result = ApplyConfigOverlay(base, R"({"CanControllers": [{"Name": "CAN1", "Replay": null}]})");

    ASSERT_EQ(result.canControllers.size(), 2u);
    EXPECT_EQ(result.canControllers[0].name, "CAN1");
    EXPECT_EQ(result.canControllers[0].network, "Net1");
    EXPECT_EQ(result.canControllers[0].replay.useTraceSource, "");
}

TEST(Test_ConfigOverlay, null_for_a_key_that_is_absent_is_no_change)
{
    const auto base = MakeBase();
    EXPECT_EQ(ApplyConfigOverlay(base, R"({"Middleware": {"AcceptorUris": null}})"), base);
}

TEST(Test_ConfigOverlay, nulls_in_a_new_subtree_are_dropped)
{
    const auto result = ApplyConfigOverlay(
        MakeBase(), R"({"CanControllers": [{"Name": "CAN3", "Network": "Net3", "Replay": null}]})");

    ASSERT_EQ(result.canControllers.size(), 3u);
    EXPECT_EQ(result.canControllers[2].name, "CAN3");
    EXPECT_EQ(result.canControllers[2].network, "Net3");
}

TEST(Test_ConfigOverlay, the_string_null_is_a_value)
{
    const auto result = ApplyConfigOverlay(MakeBase(), R"({"ParticipantName": "null"})");

    EXPECT_EQ(result.participantName, "null");
}

TEST(Test_ConfigOverlay, an_empty_list_replaces_the_configured_list)
{
    auto base = MakeBase();
    base.middleware.acceptorUris = {"tcp://a:1"};

    const auto result =
        ApplyConfigOverlay(base, R"({"Middleware": {"AcceptorUris": []}, "CanControllers": [{"Name": "CAN2"}]})");

    EXPECT_TRUE(result.middleware.acceptorUris.empty());
    EXPECT_EQ(result.canControllers.size(), 2u);

    const auto cleared = ApplyConfigOverlay(base, R"({"CanControllers": []})");
    EXPECT_TRUE(cleared.canControllers.empty());
}

TEST(Test_ConfigOverlay, a_delete_entry_removes_the_entry_with_that_name)
{
    const auto result =
        ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN2", "$patch": "delete"}]})");

    ASSERT_EQ(result.canControllers.size(), 1u);
    EXPECT_EQ(result.canControllers[0].name, "CAN1");
    EXPECT_EQ(result.canControllers[0].network, "Net1");
    EXPECT_THAT(result.canControllers[0].useTraceSinks, testing::ElementsAre("Sink1"));
}

TEST(Test_ConfigOverlay, deleting_the_first_entry_keeps_the_order_of_the_others)
{
    auto base = MakeBase();
    CanController can3;
    can3.name = "CAN3";
    base.canControllers.push_back(can3);

    const auto result = ApplyConfigOverlay(base, R"({"CanControllers": [{"Name": "CAN1", "$patch": "delete"}]})");

    ASSERT_EQ(result.canControllers.size(), 2u);
    EXPECT_EQ(result.canControllers[0].name, "CAN2");
    EXPECT_EQ(result.canControllers[1].name, "CAN3");
}

TEST(Test_ConfigOverlay, entries_apply_in_order_so_the_later_entry_of_a_name_wins)
{
    // deleted, then added again: the entry is new, so its other fields are gone, and it comes last
    const auto readded = ApplyConfigOverlay(
        MakeBase(),
        R"({"CanControllers": [{"Name": "CAN1", "$patch": "delete"}, {"Name": "CAN1", "Network": "New"}]})");

    ASSERT_EQ(readded.canControllers.size(), 2u);
    EXPECT_EQ(readded.canControllers[0].name, "CAN2");
    EXPECT_EQ(readded.canControllers[1].name, "CAN1");
    EXPECT_EQ(readded.canControllers[1].network, "New");
    EXPECT_TRUE(readded.canControllers[1].useTraceSinks.empty());

    // merged, then deleted
    const auto deleted = ApplyConfigOverlay(
        MakeBase(),
        R"({"CanControllers": [{"Name": "CAN1", "Network": "X"}, {"Name": "CAN1", "$patch": "delete"}]})");

    ASSERT_EQ(deleted.canControllers.size(), 1u);
    EXPECT_EQ(deleted.canControllers[0].name, "CAN2");
}

TEST(Test_ConfigOverlay, deleting_an_entry_that_does_not_exist_is_no_change_and_a_warning)
{
    const auto base = MakeBase();
    std::vector<std::string> warnings;

    const auto result =
        ApplyConfigOverlay(base, R"({"CanControllers": [{"Name": "CAN9", "$patch": "delete"}]})", warnings);

    EXPECT_EQ(result, base);
    ASSERT_EQ(warnings.size(), 1u);
    EXPECT_THAT(warnings[0], testing::HasSubstr("CAN9"));
}

TEST(Test_ConfigOverlay, deleting_from_a_list_that_the_configuration_does_not_have_is_a_warning)
{
    const auto base = MakeBase();
    std::vector<std::string> warnings;

    const auto result = ApplyConfigOverlay(
        base, R"({"LinControllers": [{"Name": "LIN1", "$patch": "delete"}, {"Name": "LIN2", "Network": "L"}]})",
        warnings);

    // the entry that is not a delete entry is added, and the other one is not
    ASSERT_EQ(result.linControllers.size(), 1u);
    EXPECT_EQ(result.linControllers[0].name, "LIN2");
    ASSERT_EQ(warnings.size(), 1u);
    EXPECT_THAT(warnings[0], testing::HasSubstr("LIN1"));
}

TEST(Test_ConfigOverlay, trace_sinks_and_sources_merge_by_name)
{
    auto base = MakeBaseWithTracing();

    const auto result = ApplyConfigOverlay(base, R"({"Tracing": {
        "TraceSinks": [{"Name": "Sink2", "OutputPath": "changed.pcap"},
                       {"Name": "Sink3", "Type": "PcapFile", "OutputPath": "three.pcap"}],
        "TraceSources": [{"Name": "Source2", "Type": "PcapFile", "InputPath": "two.pcap"}]}})");

    ASSERT_EQ(result.tracing.traceSinks.size(), 3u);
    EXPECT_EQ(result.tracing.traceSinks[0], base.tracing.traceSinks[0]);
    EXPECT_EQ(result.tracing.traceSinks[1].name, "Sink2");
    EXPECT_EQ(result.tracing.traceSinks[1].outputPath, "changed.pcap");
    EXPECT_EQ(result.tracing.traceSinks[1].type, TraceSink::Type::PcapFile);
    EXPECT_EQ(result.tracing.traceSinks[2].name, "Sink3");
    ASSERT_EQ(result.tracing.traceSources.size(), 2u);
    EXPECT_EQ(result.tracing.traceSources[0], base.tracing.traceSources[0]);
    EXPECT_EQ(result.tracing.traceSources[1].name, "Source2");
}

TEST(Test_ConfigOverlay, a_trace_sink_can_be_deleted)
{
    const auto result = ApplyConfigOverlay(
        MakeBaseWithTracing(), R"({"Tracing": {"TraceSinks": [{"Name": "Sink1", "$patch": "delete"}]}})");

    ASSERT_EQ(result.tracing.traceSinks.size(), 1u);
    EXPECT_EQ(result.tracing.traceSinks[0].name, "Sink2");
}

TEST(Test_ConfigOverlay, a_deleted_trace_sink_may_still_be_referenced)
{
    // CAN1 refers to Sink1. Nothing rejects that, as for a configuration that is read from a file: the participant
    // logs a warning when it creates the controller. Whether an overlay should check it is open (merge-strategy.md).
    const auto dangling = ApplyConfigOverlay(
        MakeBaseWithTracing(), R"({"Tracing": {"TraceSinks": [{"Name": "Sink1", "$patch": "delete"}]}})");

    ASSERT_EQ(dangling.tracing.traceSinks.size(), 1u);
    EXPECT_THAT(dangling.canControllers[0].useTraceSinks, testing::ElementsAre("Sink1"));

    // the reference can be removed in the same overlay
    const auto clean = ApplyConfigOverlay(MakeBaseWithTracing(),
                                          R"({"Tracing": {"TraceSinks": [{"Name": "Sink1", "$patch": "delete"}]},
                                              "CanControllers": [{"Name": "CAN1", "UseTraceSinks": []}]})");

    ASSERT_EQ(clean.tracing.traceSinks.size(), 1u);
    EXPECT_EQ(clean.tracing.traceSinks[0].name, "Sink2");
    EXPECT_TRUE(clean.canControllers[0].useTraceSinks.empty());
}

TEST(Test_ConfigOverlay, metrics_sinks_are_replaced_as_a_whole_with_or_without_names)
{
    // The name of a metrics sink is optional, so the list is not merged by name (R6).
    auto base = MakeBase();
    MetricsSink unnamed;
    unnamed.type = MetricsSink::Type::JsonFile;
    MetricsSink named;
    named.type = MetricsSink::Type::Remote;
    named.name = "S1";
    base.experimental.metrics.sinks = {unnamed, named};

    // named entries only: S1 is not merged into, the list is the one of the overlay
    const auto onlyNamed = ApplyConfigOverlay(
        base, R"({"Experimental": {"Metrics": {"Sinks": [{"Name": "S2", "Type": "Remote"}]}}})");
    ASSERT_EQ(onlyNamed.experimental.metrics.sinks.size(), 1u);
    EXPECT_EQ(onlyNamed.experimental.metrics.sinks[0].name, "S2");

    // named and unnamed entries: the same rule, so that no entry changes the meaning of the others
    const auto mixed = ApplyConfigOverlay(
        base, R"({"Experimental": {"Metrics": {"Sinks": [{"Name": "S1", "Type": "JsonFile"}, {"Type": "Remote"}]}}})");
    ASSERT_EQ(mixed.experimental.metrics.sinks.size(), 2u);
    EXPECT_EQ(mixed.experimental.metrics.sinks[0].name, "S1");
    EXPECT_EQ(mixed.experimental.metrics.sinks[0].type, MetricsSink::Type::JsonFile);
    EXPECT_EQ(mixed.experimental.metrics.sinks[1].name, "");

    const auto cleared = ApplyConfigOverlay(base, R"({"Experimental": {"Metrics": {"Sinks": []}}})");
    EXPECT_TRUE(cleared.experimental.metrics.sinks.empty());
}

TEST(Test_ConfigOverlay, a_delete_entry_must_hold_nothing_but_the_name_and_the_directive)
{
    EXPECT_THROW(ApplyConfigOverlay(
                     MakeBase(), R"({"CanControllers": [{"Name": "CAN1", "Network": "X", "$patch": "delete"}]})"),
                 SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"$patch": "delete"}]})"),
                 SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, the_only_directive_is_delete)
{
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN1", "$patch": "replace"}]})"),
                 SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN1", "$patch": true}]})"),
                 SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Name": "CAN1", "$patch": null}]})"),
                 SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, the_directive_is_an_error_outside_the_lists_that_are_merged_by_name)
{
    // as a member of an object
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"$patch": "delete"})"), SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"Middleware": {"$patch": "delete"}})"), SilKit::ConfigurationError);
    // in lists that are replaced as a whole: with a name, as the metrics sinks have, and without
    EXPECT_THROW(ApplyConfigOverlay(
                     MakeBase(), R"({"Experimental": {"Metrics": {"Sinks": [{"Name": "S", "$patch": "delete"}]}}})"),
                 SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"Logging": {"Sinks": [{"Type": "Stdout", "$patch": "delete"}]}})"),
                 SilKit::ConfigurationError);
    // in a list of strings
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"Middleware": {"AcceptorUris": [{"$patch": "delete"}]}})"),
                 SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, the_diagnostic_of_a_misplaced_directive_names_the_entry)
{
    try
    {
        ApplyConfigOverlay(MakeBase(),
                           R"({"CanControllers": [{"Name": "CAN1", "Network": "X"}, {"Name": "CAN2", "$patch": "remove"}]})");
        FAIL() << "expected a ConfigurationError";
    }
    catch (const SilKit::ConfigurationError& error)
    {
        EXPECT_THAT(error.what(), testing::HasSubstr("/CanControllers[1]"));
        EXPECT_THAT(error.what(), testing::HasSubstr("$patch"));
    }
}

TEST(Test_ConfigOverlay, unknown_keys_next_to_a_delete_entry_are_still_errors)
{
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(),
                                    R"({"CanControllers": [{"Name": "CAN2", "$patch": "delete"}], "NoSuchSection": 1})"),
                 SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, an_entry_without_a_name_in_a_list_that_is_merged_by_name_is_an_error)
{
    // The overlay passes the validation against the schema, which checks key paths and no required keys. The entry is
    // then added to the list, and the reader refuses it.
    std::stringstream diagnostics;
    EXPECT_TRUE(ValidateWithSchema(R"({"CanControllers": [{"Network": "X"}]})", diagnostics));
    EXPECT_EQ(diagnostics.str(), "");

    try
    {
        ApplyConfigOverlay(MakeBase(), R"({"CanControllers": [{"Network": "X"}]})");
        FAIL() << "expected a ConfigurationError";
    }
    catch (const SilKit::ConfigurationError& error)
    {
        EXPECT_THAT(error.what(), testing::HasSubstr("Name"));
    }
}

TEST(Test_ConfigOverlay, wrongly_typed_values_are_errors)
{
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), R"({"Middleware": {"ConnectAttempts": "many"}})"),
                 SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, an_overlay_that_is_not_a_json_object_is_an_error)
{
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), ""), SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), "[]"), SilKit::ConfigurationError);
    EXPECT_THROW(ApplyConfigOverlay(MakeBase(), "{"), SilKit::ConfigurationError);
}

TEST(Test_ConfigOverlay, the_base_is_not_modified)
{
    const auto base = MakeBase();
    ApplyConfigOverlay(base, R"({"ParticipantName": "Renamed"})");

    EXPECT_EQ(base, MakeBase());
}

} // namespace
