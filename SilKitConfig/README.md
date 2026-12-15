<!--
SPDX-FileCopyrightText: 2026 Vector Informatik GmbH

SPDX-License-Identifier: MIT
-->

# SilKitConfig

`SilKitConfig` is a small, header-only C++17 library for reading and writing
YAML and JSON with [rapidyaml](https://github.com/biojppm/rapidyaml). It
provides CRTP reader and writer base classes and `Deserialize`/`Serialize`
helpers, so you can parse and emit your own formats against your own types.

SIL Kit uses it for its configuration files. It doesn't depend on SIL Kit:

- Namespace `SilKitConfig`. Errors are reported as `SilKitConfig::YamlError`.
- rapidyaml is bundled in `ThirdParty/rapidyaml`. Its license is at the top of
  `rapidyaml.hpp`.
- The `SilKit-Source` folder of a SIL Kit release package contains it. The
  binary package installs none of its headers and exports no target for it,
  and its symbols don't leak out of the SIL Kit library.

## CMake usage

Copy this folder into your project, from a SIL Kit checkout or from the
`SilKit-Source` folder of a release package, then:

```cmake
add_subdirectory(SilKitConfig)
target_link_libraries(my_target PRIVATE SilKitConfig::SilKitConfig)
```

The folder always builds its bundled rapidyaml, as the targets `rapidyaml-static`
and `rapidyaml`. If a `SilKitConfig` target already exists, for example because
the SIL Kit source tree was added as well, the folder adds nothing and the
existing target is used. The two folders must have the same content: SIL Kit
builds against whichever copy was added first, so a different copy stops the
configure step with a message naming both. Update the copy in your project when
you update SIL Kit.

## Code

```cpp
#include "SilKitConfig/BasicYamlReader.hpp"
#include "SilKitConfig/BasicYamlWriter.hpp"
#include "SilKitConfig/YamlSerdes.hpp"

struct MyConfig
{
    std::string name;
    int count{};
};

struct MyReader : SilKitConfig::BasicYamlReader<MyReader>
{
    using BasicYamlReader::BasicYamlReader;
    using BasicYamlReader::Read;

    void Read(MyConfig& c)
    {
        ReadKeyValue(c.name, "Name");
        OptionalRead(c.count, "Count");
    }
};

struct MyWriter : SilKitConfig::BasicYamlWriter<MyWriter>
{
    using BasicYamlWriter::BasicYamlWriter;
    using BasicYamlWriter::Write;

    void Write(const MyConfig& c)
    {
        MakeMap();
        WriteKeyValue("Name", c.name);
        WriteKeyValue("Count", c.count);
    }
};

auto cfg = SilKitConfig::Deserialize<MyConfig, MyReader>("Name: foo\nCount: 7\n");
auto yaml = SilKitConfig::Serialize<MyConfig, MyWriter>(cfg);
auto json = SilKitConfig::SerializeAsJson<MyConfig, MyWriter>(cfg);
```
