// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/io/impl/AsioLocalSocketGuard.hpp"

#include "services/logging/ILoggerInternal.hpp"
#include "services/logging/LoggerMessage.hpp"

#include "asio.hpp"

#include <memory>
#include <mutex>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#ifndef IO_REPARSE_TAG_AF_UNIX
#define IO_REPARSE_TAG_AF_UNIX (0x80000023L)
#endif
#endif


namespace fs = std::filesystem;


namespace VSilKit {


auto ToLocalSocketPath(const fs::path& path) -> std::string
{
#if defined(_WIN32)
    return path.u8string();
#else
    return path.string();
#endif
}

auto FromLocalSocketPath(const std::string& socketPath) -> fs::path
{
#if defined(_WIN32)
    return fs::u8path(socketPath);
#else
    return fs::path{socketPath};
#endif
}

auto MakeLocalSocketPath(const fs::path& directory, const std::string& fileName) noexcept -> std::optional<std::string>
{
    try
    {
        auto socketPath = ToLocalSocketPath(directory / fileName);

        // throws name_too_long if the path does not fit into sockaddr_un
        asio::local::stream_protocol::endpoint endpoint;
        endpoint.path(socketPath);

        return socketPath;
    }
    catch (...)
    {
        return std::nullopt;
    }
}

void RemoveLocalSocketFile(const std::string& socketPath) noexcept
{
    try
    {
        std::error_code errorCode;
        fs::remove(FromLocalSocketPath(socketPath), errorCode);
    }
    catch (...)
    {
        // best effort
    }
}


LocalSocketGuard::~LocalSocketGuard()
{
    Release();
}

LocalSocketGuard::LocalSocketGuard(LocalSocketGuard&& other) noexcept
    : _handle{std::exchange(other._handle, nullptr)}
{
}

LocalSocketGuard& LocalSocketGuard::operator=(LocalSocketGuard&& other) noexcept
{
    if (this != &other)
    {
        Release();
        _handle = std::exchange(other._handle, nullptr);
    }
    return *this;
}


#if defined(_WIN32)

auto LocalSocketGuard::Acquire(const std::string& path) -> std::optional<LocalSocketGuard>
{
    // GENERIC_READ is required: the share mode only restricts other openers if this open requests read, write, or
    // delete access. Omitting FILE_SHARE_DELETE makes DeleteFile by anyone else fail with ERROR_SHARING_VIOLATION.
    // Connecting to the socket is not affected.
    //
    // The socket path is UTF-8, like it was passed to bind, so it must not go through CreateFileA (ANSI code page).
    fs::path filePath;
    try
    {
        filePath = FromLocalSocketPath(path);
    }
    catch (...)
    {
        return std::nullopt;
    }

    const auto handle =
        ::CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                      FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);

    if (handle == INVALID_HANDLE_VALUE)
    {
        return std::nullopt;
    }

    LocalSocketGuard guard;
    guard._handle = handle;
    return guard;
}

void LocalSocketGuard::Release() noexcept
{
    if (_handle != nullptr)
    {
        ::CloseHandle(static_cast<HANDLE>(_handle));
        _handle = nullptr;
    }
}

auto DefaultLocalSocketDirectory() -> fs::path
{
    auto directory = fs::temp_directory_path() / "SilKit";

    std::error_code errorCode;
    fs::create_directories(directory, errorCode);

    return directory;
}

auto SweepStaleLocalSockets(const fs::path& directory) noexcept -> std::size_t
{
    static constexpr std::wstring_view extension{L".silkit"};

    std::size_t removed{0};

    try
    {
        const auto pattern = (directory / L"*.silkit").wstring();

        WIN32_FIND_DATAW findData{};
        const auto findHandle =
            ::FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &findData, FindExSearchNameMatch, nullptr, 0);
        if (findHandle == INVALID_HANDLE_VALUE)
        {
            return 0;
        }

        struct FindCloser
        {
            void operator()(HANDLE handle) const noexcept
            {
                ::FindClose(handle);
            }
        };
        const std::unique_ptr<void, FindCloser> findHandleCloser{findHandle};

        do
        {
            const std::wstring_view name{findData.cFileName};

            // FindFirstFile patterns are fuzzy (8.3 names), so check the extension exactly.
            const bool hasExtension = name.size() > extension.size()
                                      && name.compare(name.size() - extension.size(), extension.size(), extension) == 0;

            // Only consider actual AF_UNIX socket files, never regular files that happen to be named '*.silkit'.
            const bool isSocket = (findData.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0
                                  && findData.dwReserved0 == static_cast<DWORD>(IO_REPARSE_TAG_AF_UNIX);

            if (hasExtension && isSocket)
            {
                // Fails with ERROR_SHARING_VIOLATION if the owner is alive and holds its LocalSocketGuard.
                if (::DeleteFileW((directory / findData.cFileName).c_str()))
                {
                    ++removed;
                }
            }
        } while (::FindNextFileW(findHandle, &findData));
    }
    catch (...)
    {
        // best effort
    }

    return removed;
}

#else

auto LocalSocketGuard::Acquire(const std::string&) -> std::optional<LocalSocketGuard>
{
    return LocalSocketGuard{};
}

void LocalSocketGuard::Release() noexcept
{
    _handle = nullptr;
}

auto DefaultLocalSocketDirectory() -> fs::path
{
    return fs::temp_directory_path();
}

auto SweepStaleLocalSockets(const fs::path&) noexcept -> std::size_t
{
    return 0;
}

#endif


void SweepStaleLocalSocketsOnce(SilKit::Services::Logging::ILoggerInternal* logger) noexcept
{
#if defined(_WIN32)
    static std::once_flag onceFlag;

    try
    {
        std::call_once(onceFlag, [logger] {
            const auto directory = DefaultLocalSocketDirectory();
            const auto removed = SweepStaleLocalSockets(directory);

            if (logger != nullptr)
            {
                logger->MakeMessage(SilKit::Services::Logging::Level::Debug, SilKit::Services::Logging::Topic::Asio)
                    .SetMessage("Removed {} stale local-domain socket file(s) from {}", removed, directory.u8string())
                    .Dispatch();
            }
        });
    }
    catch (...)
    {
        // best effort
    }
#else
    (void)logger;
#endif
}


} // namespace VSilKit
