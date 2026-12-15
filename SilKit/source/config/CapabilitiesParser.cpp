// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "config/CapabilitiesParser.hpp"

#include "silkit/participant/exception.hpp"

#include "SilKitConfig/BasicYamlReader.hpp"
#include "SilKitConfig/YamlSerdes.hpp"

namespace VSilKit {

using ValueT = std::vector<std::map<std::string, std::string>>;

namespace {
struct CapabilityReader : SilKitConfig::BasicYamlReader<CapabilityReader>
{
    using BasicYamlReader::BasicYamlReader;
    void Read(ValueT& value)
    {
        if (!IsSequence())
        {
            throw SilKitConfig::YamlError{"First element in Capabilities string is not a sequence"};
        }

        if (_node.has_children())
        {
            for (auto&& i : _node.cchildren())
            {
                auto&& parser = MakeImpl(i);
                if (!parser.IsMap())
                {
                    throw SilKitConfig::YamlError{"Capabilities should be a sequence of map objects."};
                }
                std::map<std::string, std::string> element;
                static_cast<SilKitConfig::BasicYamlReader<CapabilityReader>&>(parser).Read(element);
                value.emplace_back(std::move(element));
            }
        }
    }
};

} // end namespace
auto ParseCapabilities(const std::string& input) -> std::vector<std::map<std::string, std::string>>
{
    try
    {
        return SilKitConfig::Deserialize<ValueT, CapabilityReader>(input);
    }
    catch (const SilKitConfig::YamlError& ex)
    {
        throw SilKit::ConfigurationError{ex.what()};
    }
}

} // namespace VSilKit
