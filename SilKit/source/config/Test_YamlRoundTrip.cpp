// SPDX-License-Identifier: MIT

#include "config/YamlParser.hpp"

#include "config/ParticipantConfiguration.hpp"
#include "config/YamlTestData.hpp"

#include "gtest/gtest.h"

namespace {

class Test_YamlRoundTrip : public testing::Test
{
};

using namespace SilKit::Config;
using SilKit::Config::YamlTestData::completeConfiguration;

// These tests write a configuration and read it back with the YamlReader. They guard against the writer losing
// what the reader understands. Because the reader is on both sides of the comparison, a bug in the reader can hide
// a bug in the writer: a field that the reader never populates is not exercised, and a writer and a reader that
// agree on a wrong key or default pass. They say nothing about the format of the written text.

TEST_F(Test_YamlRoundTrip, complete_configuration_survives_yaml_write_and_read)
{
    const auto config = Deserialize<ParticipantConfiguration>(completeConfiguration);

    const auto reread = Deserialize<ParticipantConfiguration>(Serialize(config));

    EXPECT_EQ(reread, config);
    // The comparison of configurations does not include the middleware.
    EXPECT_EQ(reread.middleware, config.middleware);
}

TEST_F(Test_YamlRoundTrip, complete_configuration_survives_json_write_and_read)
{
    const auto config = Deserialize<ParticipantConfiguration>(completeConfiguration);

    const auto reread = Deserialize<ParticipantConfiguration>(SerializeAsJson(config));

    EXPECT_EQ(reread, config);
    EXPECT_EQ(reread.middleware, config.middleware);
}

} // namespace
