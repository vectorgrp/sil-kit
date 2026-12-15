// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>

#include "rapidyaml.hpp"

#include "SilKitConfig/YamlError.hpp"

namespace SilKitConfig {

inline auto MakeError(ryml::Location location, const std::string_view message) -> YamlError
{
    std::ostringstream s;

    s << "error parsing configuration";
    if (location.name.empty())
    {
        s << " string: ";
    }
    else
    {
        s << " file " << location.name << ": ";
    }

    s << "line " << (location.line + 1) << " column " << location.col << ": " << message;

    return YamlError{s.str()};
}

namespace detail {

inline auto RapidyamlAllocate(const size_t length, void* /*hint*/, void* /*userData*/) -> void*
{
    return std::malloc(length);
}

inline void RapidyamlFree(void* ptr, size_t /*length*/, void* /*userData*/)
{
    std::free(ptr);
}

inline void RapidyamlError(const char* message, const size_t length, ryml::Location location, void* /*userData*/)
{
    const std::string_view rapidyamlMessage{message, length};
    throw SilKitConfig::MakeError(location, rapidyamlMessage);
}

} // namespace detail

//! Callbacks for a ryml::Tree or ryml::Parser whose error callback formats the location and throws a
//! SilKitConfig::YamlError. Needs RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS=1, which the rapidyaml target sets.
inline auto GetRapidyamlCallbacks() -> ryml::Callbacks
{
    return ryml::Callbacks{nullptr, detail::RapidyamlAllocate, detail::RapidyamlFree, detail::RapidyamlError};
}

//! Throws unless the configuration is a single YAML document.
inline void EnsureSingleDocument(ryml::ConstNodeRef root)
{
    if (root.is_stream() && root.num_children() > 1)
    {
        throw YamlError{"configuration must contain exactly one YAML document, but multiple "
                        "\"---\"-separated documents were found"};
    }
}

} // namespace SilKitConfig
