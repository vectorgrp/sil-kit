// SPDX-FileCopyrightText: 2025 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#include "rapidyaml.hpp"

#include "SilKitConfig/YamlError.hpp"
#include "SilKitConfig/YamlParserUtils.hpp"

namespace SilKitConfig {

template <typename Impl>
class BasicYamlReader
{
protected:
    ryml::Parser& _parser;
    ryml::ConstNodeRef _node;

public:
    BasicYamlReader(ryml::Parser& parser_, ryml::ConstNodeRef node_)
        : _parser(parser_)
        , _node(node_)
    {
    }

public:
    template <typename T, typename std::enable_if_t<!std::is_integral_v<T>, bool> = true>
    void OptionalRead(T& val, const std::string& name)
    {
        auto&& child = GetChildSafe(name);
        if (child.IsValid())
        {
            child.Read(val);
        }
    }

    void OptionalRead(bool& val, const std::string& name)
    {
        auto&& child = GetChildSafe(name);
        if (child.IsValid())
        {
            child.Read(val);
        }
    }

    template <typename T>
    void OptionalRead(std::optional<T>& val, const std::string& name)
    {
        auto&& child = GetChildSafe(name);
        if (child.IsValid())
        {
            T tmp{};
            child.Read(tmp);
            val = std::move(tmp); // needs a proper setter to set "has_value"
        }
    }


    template <typename T, typename std::enable_if_t<std::is_integral_v<T>, bool> = true>
    void OptionalRead(T& val, const std::string& name)
    {
        auto tmp = ryml::fmt::overflow_checked(val);
        (void)_node.get_if(ryml::to_csubstr(name), &tmp);
    }

    template <typename ConfigT>
    void OptionalRead_deprecated_alternative(ConfigT& value, const std::string& fieldName,
                                             std::initializer_list<std::string> deprecatedFieldNames)
    {
        if (!(IsMap() || IsSequence()))
        {
            return;
        }

        auto hasChild = [this](auto&& name) {
            auto&& c = GetChildSafe(name);
            return c.IsValid();
        };

        std::vector<std::string> presentDeprecatedFieldNames;
        std::copy_if(deprecatedFieldNames.begin(), deprecatedFieldNames.end(),
                     std::back_inserter(presentDeprecatedFieldNames), hasChild);

        if (HasKey(fieldName) && presentDeprecatedFieldNames.size() >= 1)
        {
            std::stringstream ss;
            ss << "The key \"" << fieldName << "\" and the deprecated alternatives";
            for (const auto& deprecatedFieldName : presentDeprecatedFieldNames)
            {
                ss << " \"" << deprecatedFieldName << "\"";
            }
            ss << " are present.";
            throw YamlError{ss.str()};
        }

        if (presentDeprecatedFieldNames.size() >= 2)
        {
            std::stringstream ss;
            ss << "The deprecated keys";
            for (const auto& deprecatedFieldName : presentDeprecatedFieldNames)
            {
                ss << " \"" << deprecatedFieldName << "\"";
            }
            ss << " are present.";
            throw YamlError{ss.str()};
        }

        OptionalRead(value, fieldName);
        for (const auto& deprecatedFieldName : deprecatedFieldNames)
        {
            OptionalRead(value, deprecatedFieldName);
        }
    }

public:
    template <typename T>
    void ReadKeyValue(T& value, const std::string& name)
    {
        auto&& child = GetChildSafe(name);

        if (!child.IsValid())
        {
            std::ostringstream s;
            s << "missing key: " << name;
            throw MakeError(s.str());
        }

        child.Read(value);
    }

public:
    template <typename T>
    void Read(T& value)
    {
        _node >> value;
    }

    template <typename Rep, typename Period>
    void Read(std::chrono::duration<Rep, Period>& obj)
    {
        Rep value{};
        auto tmp = ryml::fmt::overflow_checked(value);
        Read(tmp);
        obj = std::chrono::milliseconds{value};
    }

    template <typename T>
    void Read(std::vector<T>& val)
    {
        if (!IsSequence())
        {
            throw MakeError("Expected a sequence.");
        }

        for (auto&& i : _node.cchildren())
        {
            T element{};
            MakeImpl(i).Read(element);
            val.emplace_back(std::move(element));
        }
    }

protected:
    bool IsValid() const
    {
        return !_node.invalid();
    }

    bool IsMap() const
    {
        return _node.is_map();
    }

    bool IsScalar() const
    {
        return _node.is_val() || _node.is_keyval();
    }

    bool IsSequence() const
    {
        return _node.is_seq();
    }

    bool IsExistingString(const char* str) const
    {
        if (!_node.is_val())
        {
            return false;
        }
        return _node.val() == ryml::to_csubstr(str);
    }

    bool IsEmpty() const
    {
        return _node.empty();
    }

    bool IsString(const char* string) const
    {
        return IsScalar() && (_node.val() == ryml::to_csubstr(string));
    }

    bool HasKey(const std::string& name) const
    {
        return HasKey(_node, name);
    }

    static bool HasKey(ryml::ConstNodeRef node, const std::string& name)
    {
        return node.is_map() && !node.find_child(ryml::to_csubstr(name)).invalid();
    }

    auto MakeError(const std::string_view message) const -> YamlError
    {
        const auto location = _parser.location(_node);
        return SilKitConfig::MakeError(location, message);
    }

    auto GetChildSafe(const std::string& name) const -> Impl
    {
        if (IsMap())
        {
            return MakeImpl(_node.find_child(ryml::to_csubstr(name)));
        }

        if (_node.is_stream())
        {
            // Single-document stream (leading "---"): descend into the document. A
            // document that is a bare sequence is the same mistype rejected below.
            for (const auto& doc : _node.cchildren())
            {
                if (doc.is_seq())
                {
                    ThrowExpectedMapping(name);
                }
                if (doc.is_map())
                {
                    auto&& found = doc.find_child(ryml::to_csubstr(name));
                    if (!found.invalid())
                    {
                        return MakeImpl(found);
                    }
                }
            }
            return MakeImpl({});
        }

        if (IsSequence())
        {
            ThrowExpectedMapping(name);
        }

        // Absent, null or empty node: treat the key as not present.
        return MakeImpl({});
    }

    [[noreturn]] void ThrowExpectedMapping(const std::string& name) const
    {
        std::ostringstream s;
        s << "expected a mapping with key \"" << name << "\", but got a sequence";
        throw MakeError(s.str());
    }

    auto MakeImpl(ryml::ConstNodeRef node_) const -> Impl
    {
        return Impl{_parser, node_};
    }

private:
    auto AsImpl() -> Impl&
    {
        return static_cast<Impl&>(*this);
    }

    auto AsImpl() const -> const Impl&
    {
        return static_cast<const Impl&>(*this);
    }
};

} // namespace SilKitConfig
