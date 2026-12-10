// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>

namespace SilKit {
namespace Services {
namespace Logging {
struct ILoggerInternal;
} // namespace Logging
} // namespace Services
} // namespace SilKit


namespace VSilKit {


//! Converts a filesystem path into a local-domain socket path, as passed to bind and connect.
//!
//! Socket paths are byte strings. On Windows, AF_UNIX interprets them as UTF-8, not in the ANSI code page that
//! std::filesystem::path::string uses. May throw if the path cannot be converted.
auto ToLocalSocketPath(const std::filesystem::path& path) -> std::string;

//! Converts a local-domain socket path, as passed to bind and connect, into a filesystem path. Inverse of
//! ToLocalSocketPath. May throw if the socket path is not valid UTF-8 on Windows.
auto FromLocalSocketPath(const std::string& socketPath) -> std::filesystem::path;

//! Forms the local-domain socket path of fileName in directory. Returns nullopt if the path does not fit into a
//! socket address (about 108 bytes) or cannot be converted. Never throws.
auto MakeLocalSocketPath(const std::filesystem::path& directory, const std::string& fileName) noexcept
    -> std::optional<std::string>;

//! Removes the socket file at socketPath, if any. Never throws.
void RemoveLocalSocketFile(const std::string& socketPath) noexcept;


//! Marks a bound local-domain socket file as owned by a live process.
//!
//! On Windows, the guard keeps a handle on the socket file that does not allow deletion by others. While the owning
//! process lives, deleting the file fails with a sharing violation. Once the process exits, by any means, the OS
//! closes the handle and the file becomes deletable. SweepStaleLocalSockets relies on this to tell stale files from
//! live ones, without probing connections or guessing with timeouts.
//!
//! On other platforms, the guard holds nothing. The temporary directory is cleared on boot there.
class LocalSocketGuard
{
public:
    LocalSocketGuard() = default;
    ~LocalSocketGuard();

    LocalSocketGuard(const LocalSocketGuard&) = delete;
    LocalSocketGuard& operator=(const LocalSocketGuard&) = delete;

    LocalSocketGuard(LocalSocketGuard&& other) noexcept;
    LocalSocketGuard& operator=(LocalSocketGuard&& other) noexcept;

    //! Guard the existing socket file at path. Returns nullopt if the file could not be opened, e.g., because it
    //! was deleted between bind and this call.
    static auto Acquire(const std::string& path) -> std::optional<LocalSocketGuard>;

    //! Drop the guard. Must happen before the owner removes the socket file itself.
    void Release() noexcept;

private:
    void* _handle{nullptr};
};


//! Directory for the default local-domain socket files.
//!
//! On Windows, this is a dedicated SilKit subdirectory of the temporary directory. Only guarded socket files are
//! placed there, so it can be swept safely without touching sockets of older SIL Kit versions. On other platforms,
//! this is the temporary directory itself.
auto DefaultLocalSocketDirectory() -> std::filesystem::path;

//! Delete all unguarded local-domain socket files named '*.silkit' in directory. Regular files are never touched.
//! Returns the number of removed files. Never throws. No-op on non-Windows platforms.
auto SweepStaleLocalSockets(const std::filesystem::path& directory) noexcept -> std::size_t;

//! Sweep DefaultLocalSocketDirectory once per process. The logger may be null.
void SweepStaleLocalSocketsOnce(SilKit::Services::Logging::ILoggerInternal* logger) noexcept;


} // namespace VSilKit
