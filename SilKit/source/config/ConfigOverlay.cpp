// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "config/ConfigOverlay.hpp"

#include <algorithm>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "silkit/participant/exception.hpp"

#include "config/YamlParser.hpp"
#include "config/YamlValidator.hpp"

#include "fmt/format.h"

namespace SilKit {
namespace Config {

namespace {

constexpr auto kNameKey = "Name";

//! The directive key of an entry of a named list. The only directive is `"$patch": "delete"`, which removes the entry
//! of the configuration that has the same name (R13). `$` cannot start a key of the configuration schema.
constexpr auto kPatchKey = "$patch";
constexpr auto kPatchDelete = "delete";

auto ToString(ryml::csubstr text) -> std::string
{
    return std::string(text.str, text.len);
}

auto ParseJson(const std::string& text, const char* description) -> ryml::Tree
{
    try
    {
        ryml::EventHandlerTree eventHandler{SilKitConfig::GetRapidyamlCallbacks()};
        auto parser = ryml::Parser(&eventHandler, ryml::ParserOptions{});
        auto tree = ryml::parse_in_arena(&parser, ryml::to_csubstr(text));
        tree.callbacks(SilKitConfig::GetRapidyamlCallbacks());
        return tree;
    }
    catch (const std::exception& error)
    {
        throw ConfigurationError{fmt::format("The {} is not valid JSON: {}", description, error.what())};
    }
}

//! The value of the "Name" key of a map node, or an empty view.
auto NameOf(const ryml::Tree& tree, ryml::id_type node) -> ryml::csubstr
{
    if (!tree.is_map(node))
    {
        return {};
    }
    const auto name = tree.find_child(node, kNameKey);
    if (name == ryml::NONE || !tree.has_val(name))
    {
        return {};
    }
    return tree.val(name);
}

//! The lists that are merged by name (R7): the controllers, publishers, subscribers, RPC clients and servers, and the
//! trace sinks and sources. The reader requires a `Name` for each entry of them. Every other list is replaced as a
//! whole (R6), also `Experimental.Metrics.Sinks`, whose `Name` is optional, so that a list of named and unnamed entries
//! would have no consistent meaning. The paths are those of the overlay, without list indices.
constexpr const char* kNamedListPaths[] = {
    "/CanControllers",  "/LinControllers", "/EthernetControllers", "/FlexrayControllers", "/FlexRayControllers",
    "/DataPublishers",  "/DataSubscribers", "/RpcServers",         "/RpcClients",         "/Tracing/TraceSinks",
    "/Tracing/TraceSources",
};

auto IsNamedListPath(const std::string& path) -> bool
{
    return std::find(std::begin(kNamedListPaths), std::end(kNamedListPaths), path) != std::end(kNamedListPaths);
}

//! An entry of a list in the patch that carries the `$patch` directive.
auto IsDeleteMarker(const ryml::Tree& tree, ryml::id_type node) -> bool
{
    return tree.is_map(node) && tree.find_child(node, kPatchKey) != ryml::NONE;
}

auto DeletesUnknownEntryWarning(ryml::csubstr name) -> std::string
{
    return fmt::format("The configuration overlay deletes the entry \"{}\", which does not exist", ToString(name));
}

//! Checks where the `$patch` directive is used in the patch (R13), and returns whether it is used at all.
//!
//! It may only mark an entry of a list that is merged by name, and the entry may hold nothing but `Name` and
//! `"$patch": "delete"`. In a list that is replaced as a whole, it would do nothing.
auto CheckPatchDirectives(const ryml::Tree& tree, ryml::id_type node, const std::string& path) -> bool
{
    auto found = false;

    if (tree.is_seq(node))
    {
        const auto named = IsNamedListPath(path);
        auto index = 0;
        for (auto child = tree.first_child(node); child != ryml::NONE; child = tree.next_sibling(child), ++index)
        {
            const auto entryPath = fmt::format("{}[{}]", path, index);
            if (!IsDeleteMarker(tree, child))
            {
                found |= CheckPatchDirectives(tree, child, entryPath);
                continue;
            }

            found = true;
            if (!named)
            {
                throw ConfigurationError{fmt::format(
                    "The configuration overlay is invalid: {} uses \"{}\", but the list {} is not merged by name. "
                    "Entries can only be deleted from the lists of controllers, data publishers and subscribers, RPC "
                    "clients and servers, and from the trace sinks and sources.",
                    entryPath, kPatchKey, path)};
            }

            const auto directive = tree.find_child(child, kPatchKey);
            if (!tree.has_val(directive) || tree.val(directive) != ryml::to_csubstr(kPatchDelete))
            {
                throw ConfigurationError{fmt::format(
                    "The configuration overlay is invalid: the value of \"{}\" in {} must be the string \"{}\"",
                    kPatchKey, entryPath, kPatchDelete)};
            }
            if (NameOf(tree, child).empty())
            {
                throw ConfigurationError{fmt::format(
                    "The configuration overlay is invalid: the entry {} uses \"{}\" and needs a \"{}\" that names the "
                    "entry to delete",
                    entryPath, kPatchKey, kNameKey)};
            }
            if (tree.num_children(child) != 2)
            {
                throw ConfigurationError{fmt::format(
                    "The configuration overlay is invalid: the entry {} that deletes \"{}\" must have no other key "
                    "than \"{}\" and \"{}\"",
                    entryPath, ToString(NameOf(tree, child)), kNameKey, kPatchKey)};
            }
        }
    }
    else if (tree.is_map(node))
    {
        for (auto child = tree.first_child(node); child != ryml::NONE; child = tree.next_sibling(child))
        {
            const auto key = ToString(tree.key(child));
            if (key == kPatchKey)
            {
                throw ConfigurationError{fmt::format(
                    "The configuration overlay is invalid: \"{}\" at {}/{} is not an entry of a named list. It "
                    "can only delete an entry of such a list: {{\"{}\": \"<entry name>\", \"{}\": \"{}\"}}",
                    kPatchKey, path, key, kNameKey, kPatchKey, kPatchDelete)};
            }
            found |= CheckPatchDirectives(tree, child, path + "/" + key);
        }
    }

    return found;
}

//! Removes the `$patch` members, which the schema does not know. What remains of a delete entry is its `Name`.
void StripPatchDirectives(ryml::Tree& tree, ryml::id_type node)
{
    for (auto child = tree.first_child(node); child != ryml::NONE;)
    {
        const auto next = tree.next_sibling(child);
        if (tree.has_key(child) && tree.key(child) == ryml::to_csubstr(kPatchKey))
        {
            tree.remove(child);
        }
        else
        {
            StripPatchDirectives(tree, child);
        }
        child = next;
    }
}

//! A `null` map member of the patch: it deletes the key (R3), or is dropped from a new subtree (R4).
auto IsNullMember(const ryml::Tree& tree, ryml::id_type node) -> bool
{
    return tree.has_key(node) && tree.has_val(node) && tree.val_is_null(node);
}

//! Removes the `null` members of all maps below (and including) the node. `null` means "unset", so a subtree that is
//! copied into the target must not carry it (R4). Elements of lists are not touched.
void DropNullMembers(ryml::Tree& tree, ryml::id_type node)
{
    for (auto child = tree.first_child(node); child != ryml::NONE;)
    {
        const auto next = tree.next_sibling(child);
        if (IsNullMember(tree, child))
        {
            tree.remove(child);
        }
        else
        {
            DropNullMembers(tree, child);
        }
        child = next;
    }
}

//! Removes the delete entries from the lists below (and including) the node. A copied subtree has no entries to
//! delete, so each of them is reported as a deletion of an unknown entry.
void DropDeleteMarkers(ryml::Tree& tree, ryml::id_type node, std::vector<std::string>& warnings)
{
    for (auto child = tree.first_child(node); child != ryml::NONE;)
    {
        const auto next = tree.next_sibling(child);
        if (IsDeleteMarker(tree, child))
        {
            warnings.push_back(DeletesUnknownEntryWarning(NameOf(tree, child)));
            tree.remove(child);
        }
        else
        {
            DropDeleteMarkers(tree, child, warnings);
        }
        child = next;
    }
}

//! Copies a patch node into the destination tree below the parent, after the given sibling, without its null members
//! and delete entries.
void Copy(ryml::Tree& dst, ryml::id_type parent, ryml::id_type after, const ryml::Tree& src, ryml::id_type srcNode,
          std::vector<std::string>& warnings)
{
    const auto copy = dst.duplicate(&src, srcNode, parent, after);
    DropNullMembers(dst, copy);
    DropDeleteMarkers(dst, copy, warnings);
}

//! Replaces the destination node by a copy of the source node, keeping its key and position.
void Replace(ryml::Tree& dst, ryml::id_type dstNode, const ryml::Tree& src, ryml::id_type srcNode,
             std::vector<std::string>& warnings)
{
    const auto parent = dst.parent(dstNode);
    const auto before = dst.prev_sibling(dstNode);
    dst.remove(dstNode);
    Copy(dst, parent, before, src, srcNode, warnings);
}

//! The copies refer to the memory of the source tree, so it must outlive the destination tree's use. The path is the
//! one of the nodes in the overlay, such as "/Tracing/TraceSinks", and decides which lists are merged by name.
void Merge(ryml::Tree& dst, ryml::id_type dstNode, const ryml::Tree& src, ryml::id_type srcNode,
           const std::string& path, std::vector<std::string>& warnings)
{
    if (src.is_map(srcNode) && dst.is_map(dstNode))
    {
        for (auto child = src.first_child(srcNode); child != ryml::NONE; child = src.next_sibling(child))
        {
            const auto dstChild = dst.find_child(dstNode, src.key(child));
            if (IsNullMember(src, child))
            {
                if (dstChild != ryml::NONE)
                {
                    dst.remove(dstChild);
                }
            }
            else if (dstChild == ryml::NONE)
            {
                Copy(dst, dstNode, dst.last_child(dstNode), src, child, warnings);
            }
            else
            {
                Merge(dst, dstChild, src, child, path + "/" + ToString(src.key(child)), warnings);
            }
        }
    }
    else if (src.is_seq(srcNode) && dst.is_seq(dstNode) && src.has_children(srcNode) && IsNamedListPath(path))
    {
        // The entries apply in order, so that a delete entry followed by an entry of the same name replaces the
        // configured entry (R8).
        for (auto child = src.first_child(srcNode); child != ryml::NONE; child = src.next_sibling(child))
        {
            const auto name = NameOf(src, child);

            auto dstChild = dst.first_child(dstNode);
            while (dstChild != ryml::NONE && NameOf(dst, dstChild) != name)
            {
                dstChild = dst.next_sibling(dstChild);
            }

            if (IsDeleteMarker(src, child))
            {
                if (dstChild == ryml::NONE)
                {
                    warnings.push_back(DeletesUnknownEntryWarning(name));
                }
                else
                {
                    dst.remove(dstChild);
                }
            }
            else if (dstChild == ryml::NONE)
            {
                Copy(dst, dstNode, dst.last_child(dstNode), src, child, warnings);
            }
            else
            {
                Merge(dst, dstChild, src, child, path + "[]", warnings);
            }
        }
    }
    else
    {
        Replace(dst, dstNode, src, srcNode, warnings);
    }
}

} // namespace

auto ApplyConfigOverlay(const ParticipantConfiguration& base, const std::string& overlayJson,
                        std::vector<std::string>& warnings) -> ParticipantConfiguration
{
    auto overlay = ParseJson(overlayJson, "configuration overlay");
    if (!overlay.rootref().is_map())
    {
        throw ConfigurationError{"The configuration overlay must be a JSON object"};
    }

    // The `$patch` directive is no key of the schema. It is checked here and left out of the text that is validated
    // below. The merge reads it from the overlay tree.
    auto validatedText = overlayJson;
    if (CheckPatchDirectives(overlay, overlay.root_id(), ""))
    {
        auto stripped = ParseJson(overlayJson, "configuration overlay");
        StripPatchDirectives(stripped, stripped.root_id());
        validatedText = ryml::emitrs_json<std::string>(stripped);
    }

    // Unlike when reading a configuration, any diagnostic is an error, unknown keys included: they would be silently
    // ignored otherwise. The overlay is validated by itself, before the merge, because the merge drops `null` members
    // (R3, R4), so that a misspelled key with a `null` value would not show in the merged result.
    {
        std::stringstream diagnostics;
        if (!ValidateWithSchema(validatedText, diagnostics) || !diagnostics.str().empty())
        {
            throw ConfigurationError{fmt::format("The configuration overlay is invalid. It may use keys that this "
                                                 "SIL Kit version does not know (version mismatch):\n{}",
                                                 diagnostics.str())};
        }
    }

    auto merged = ParseJson(SerializeAsJson(base), "serialized participant configuration");
    Merge(merged, merged.root_id(), overlay, overlay.root_id(), "", warnings);

    const auto mergedJson = ryml::emitrs_json<std::string>(merged);

    // The base is serialized from the typed configuration and cannot hold unknown keys, and the overlay passed the
    // check above. A diagnostic here means that the serializer emitted something the validator rejects.
    {
        std::stringstream diagnostics;
        if (!ValidateWithSchema(mergedJson, diagnostics) || !diagnostics.str().empty())
        {
            throw ConfigurationError{fmt::format(
                "Internal error: the merged configuration is invalid, although the configuration overlay is "
                "valid:\n{}",
                diagnostics.str())};
        }
    }

    auto result = Deserialize<ParticipantConfiguration>(mergedJson);
    if (result.schemaVersion.empty())
    {
        result.schemaVersion = base.schemaVersion;
    }
    return result;
}

} // namespace Config
} // namespace SilKit
