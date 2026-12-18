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
            "The configuration override must be a JSON object that maps participant names to overlays"};
    }

    ConfigOverrides overrides;
    for (auto child = tree.first_child(root); child != ryml::NONE; child = tree.next_sibling(child))
    {
        const auto key = tree.key(child);
        const std::string name(key.str, key.len);
        if (!tree.is_map(child))
        {
            throw SilKit::ConfigurationError{
                fmt::format("The configuration override of participant '{}' must be a JSON object", name)};
        }

        // Emitting the child node itself would include its key, so the overlay is copied into a tree of its own.
        ryml::Tree overlay{SilKitConfig::GetRapidyamlCallbacks()};
        overlay.duplicate_contents(&tree, child, overlay.root_id());
        overrides[name] = ryml::emitrs_json<std::string>(overlay);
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

    const auto it = overrides.find(request.participantName);
    if (it != overrides.end())
    {
        reply.overlay = it->second;
    }
    return reply;
}

} // namespace Core
} // namespace SilKit
