// SPDX-License-Identifier: MIT

#include "core/vasio/ConfigOverride.hpp"

#include <exception>

#include "silkit/participant/exception.hpp"

#include "config/YamlParser.hpp"
#include "util/FileHelpers.hpp"

#include "fmt/format.h"

namespace SilKit {
namespace Core {

auto ParseConfigOverrides(const std::string& json) -> ConfigOverrides
{
    ryml::Tree tree;
    try
    {
        ryml::EventHandlerTree eventHandler{SilKitConfig::GetRapidyamlCallbacks()};
        auto parser = ryml::Parser(&eventHandler, ryml::ParserOptions{});
        tree = ryml::parse_in_arena(&parser, ryml::to_csubstr(json));
        tree.callbacks(SilKitConfig::GetRapidyamlCallbacks());
    }
    catch (const std::exception& error)
    {
        throw SilKit::ConfigurationError{
            fmt::format("The configuration override is not valid JSON: {}", error.what())};
    }

    const auto root = tree.root_id();
    if (!tree.is_map(root))
    {
        throw SilKit::ConfigurationError{
            "The configuration override must be a JSON object that maps simulation names to objects that map "
            "participant names to overlays"};
    }

    ConfigOverrides overrides;
    for (auto simulation = tree.first_child(root); simulation != ryml::NONE; simulation = tree.next_sibling(simulation))
    {
        const auto simulationKey = tree.key(simulation);
        const std::string simulationName(simulationKey.str, simulationKey.len);
        if (!tree.is_map(simulation))
        {
            throw SilKit::ConfigurationError{
                fmt::format("The configuration override of simulation '{}' must be a JSON object", simulationName)};
        }

        for (auto child = tree.first_child(simulation); child != ryml::NONE; child = tree.next_sibling(child))
        {
            const auto key = tree.key(child);
            const std::string participantName(key.str, key.len);
            if (!tree.is_map(child))
            {
                throw SilKit::ConfigurationError{
                    fmt::format("The configuration override of participant '{}' in simulation '{}' must be a JSON "
                                "object",
                                participantName, simulationName)};
            }

            // Emitting the child node itself would include its key, so the overlay is copied into a tree of its own.
            ryml::Tree overlay{SilKitConfig::GetRapidyamlCallbacks()};
            overlay.duplicate_contents(&tree, child, overlay.root_id());
            overrides[{participantName, simulationName}] = ryml::emitrs_json<std::string>(overlay);
        }
    }
    return overrides;
}

auto LoadConfigOverrides(const std::string& path) -> ConfigOverrides
{
    const auto text = Util::ReadTextFile(path);
    try
    {
        return ParseConfigOverrides(text);
    }
    catch (const SilKit::ConfigurationError& error)
    {
        throw SilKit::ConfigurationError{fmt::format("Cannot use the configuration override file '{}': {}", path,
                                                     error.what())};
    }
}

auto MakeConfigOverrideReply(const ConfigOverrides& overrides, const ConfigOverrideRequest& request)
    -> ConfigOverrideReply
{
    ConfigOverrideReply reply;
    reply.status = ConfigOverrideReply::Status::Success;

    const auto it = overrides.find({request.participantName, request.simulationName});
    if (it != overrides.end())
    {
        reply.overlay = it->second;
    }
    return reply;
}

} // namespace Core
} // namespace SilKit
