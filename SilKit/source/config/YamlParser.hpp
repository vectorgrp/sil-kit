#pragma once
// SPDX-FileCopyrightText: 2025 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include <string>

#include "silkit/participant/exception.hpp"

#include "config/YamlReader.hpp"
#include "config/YamlWriter.hpp"

#include "SilKitConfig/YamlSerdes.hpp"

#include "rapidyaml.hpp"

namespace SilKit {
namespace Config {

//////////////////////////////////////////////////////////////////////
// Configuration Parsing
//
// The SilKitConfig serdes templates with SIL Kit's reader and writer as defaults. Errors from
// SilKitConfig are rethrown as SilKit::ConfigurationError, the exception SIL Kit's API documents.
//////////////////////////////////////////////////////////////////////

template <typename T, typename R = VSilKit::YamlReader>
auto Deserialize(const std::string& input) -> T
{
    try
    {
        return SilKitConfig::Deserialize<T, R>(input);
    }
    catch (const SilKitConfig::YamlError& ex)
    {
        throw SilKit::ConfigurationError{ex.what()};
    }
}

template <typename T, typename W = VSilKit::YamlWriter>
auto Serialize(const T& input) -> std::string
{
    try
    {
        return SilKitConfig::Serialize<T, W>(input);
    }
    catch (const SilKitConfig::YamlError& ex)
    {
        throw SilKit::ConfigurationError{ex.what()};
    }
}

template <typename T, typename W = VSilKit::YamlWriter>
auto SerializeAsJson(const T& input) -> std::string
{
    try
    {
        return SilKitConfig::SerializeAsJson<T, W>(input);
    }
    catch (const SilKitConfig::YamlError& ex)
    {
        throw SilKit::ConfigurationError{ex.what()};
    }
}

} // namespace Config
} // namespace SilKit
