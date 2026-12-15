// SPDX-FileCopyrightText: 2025 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <string>

#include "rapidyaml.hpp"

#include "SilKitConfig/YamlError.hpp"
#include "SilKitConfig/YamlParserUtils.hpp"

namespace SilKitConfig {

//////////////////////////////////////////////////////////////////////
// Generic YAML/JSON (de)serialization
//
// R must derive from SilKitConfig::BasicYamlReader<R> and provide a
//   void Read(T&) overload for the target type T.
// W must derive from SilKitConfig::BasicYamlWriter<W> and provide a
//   void Write(const T&) overload for the source type T.
//
// All errors are reported as SilKitConfig::YamlError.
//////////////////////////////////////////////////////////////////////

template <typename T, typename R>
auto Deserialize(const std::string& input) -> T
{
    if (input.empty())
    {
        return {};
    }

    const auto rapidyamlCallbacks = SilKitConfig::GetRapidyamlCallbacks();

    ryml::ParserOptions options{};
    options.locations(true);

    // The parser takes its callbacks from the event handler: a syntax error throws a YamlError with
    // its position, instead of going through rapidyaml's default handler.
    ryml::EventHandlerTree eventHandler{SilKitConfig::GetRapidyamlParserCallbacks()};
    auto parser = ryml::Parser(&eventHandler, options);
    parser.reserve_locations(100u);
    auto&& cinput = ryml::to_csubstr(input);
    try
    {
        auto tree = ryml::parse_in_arena(&parser, cinput);

        // Install the error-handling callbacks. This will nicely format errors and throw an exception.
        tree.callbacks(rapidyamlCallbacks);

        // Extract a reference to the root node of the document tree.
        auto root = tree.crootref();

        SilKitConfig::EnsureSingleDocument(root);

        R reader{parser, root};
        T result{};
        reader.Read(result);
        return result;
    }
    catch (const std::exception& ex)
    {
        throw YamlError{ex.what()};
    }
}

template <typename T, typename W>
auto Serialize(const T& input) -> std::string
{
    try
    {
        ryml::Tree t{SilKitConfig::GetRapidyamlCallbacks()};
        W writer{t.rootref()};
        writer.Write(input);
        return ryml::emitrs_yaml<std::string>(t);
    }
    catch (const std::exception& ex)
    {
        throw YamlError{ex.what()};
    }
}

template <typename T, typename W>
auto SerializeAsJson(const T& input) -> std::string
{
    try
    {
        ryml::Tree t{SilKitConfig::GetRapidyamlCallbacks()};
        W writer{t.rootref()};
        writer.Write(input);
        return ryml::emitrs_json<std::string>(t);
    }
    catch (const std::exception& ex)
    {
        throw YamlError{ex.what()};
    }
}

} // namespace SilKitConfig
