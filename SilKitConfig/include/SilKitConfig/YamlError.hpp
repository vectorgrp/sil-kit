// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <exception>
#include <string>
#include <utility>

namespace SilKitConfig {

//! \brief Exception thrown by SilKitConfig on YAML/JSON parse and serialize errors.
//!
//! SilKitConfig depends on nothing from SIL Kit, so it reports all errors via this type. Projects that
//! wrap it (such as SIL Kit itself) translate it into their own exception type at their boundary.
class YamlError : public std::exception
{
    std::string _what;

public:
    explicit YamlError(std::string message)
        : _what{std::move(message)}
    {
    }

    explicit YamlError(const char* message)
        : _what{message}
    {
    }

    const char* what() const noexcept override
    {
        return _what.c_str();
    }
};

} // namespace SilKitConfig
