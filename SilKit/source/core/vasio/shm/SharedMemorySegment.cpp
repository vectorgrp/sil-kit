// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/shm/SharedMemorySegment.hpp"

#include <array>
#include <random>
#include <utility>

#include "fmt/format.h"

#include "silkit/participant/exception.hpp"

#if defined(_WIN32)
#define SILKIT_SHM_WINDOWS 1
#define SILKIT_SHM_POSIX 0
#elif (defined(__linux__) && !defined(__ANDROID__)) || defined(__APPLE__)
#define SILKIT_SHM_WINDOWS 0
#define SILKIT_SHM_POSIX 1
#else
#define SILKIT_SHM_WINDOWS 0
#define SILKIT_SHM_POSIX 0
#endif

#if SILKIT_SHM_WINDOWS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif SILKIT_SHM_POSIX
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__linux__)
#include <dirent.h>
#endif
#endif

namespace VSilKit {

namespace {

const std::string NamePrefix{"silkit_"};
constexpr size_t RandomNameDigits = 20;

[[maybe_unused]] auto MakeRandomName() -> std::string
{
    // NB: at most 31 characters on macOS, including the slash that is added below
    std::random_device randomDevice;
    std::uniform_int_distribution<uint32_t> digit{0, 15};

    auto name = NamePrefix;
    for (size_t i = 0; i < RandomNameDigits; ++i)
    {
        name += "0123456789abcdef"[digit(randomDevice)];
    }
    return name;
}

//! \brief Names come from another process, and must not refer to anything else.
[[maybe_unused]] void ValidateName(const std::string& name)
{
    const auto isValid = name.size() == NamePrefix.size() + RandomNameDigits
                         && name.compare(0, NamePrefix.size(), NamePrefix) == 0
                         && name.find_first_not_of("0123456789abcdef", NamePrefix.size()) == std::string::npos;
    if (!isValid)
    {
        throw SilKit::SilKitError{"Invalid name of a shared memory segment"};
    }
}

} // namespace


// ================================================================================
//  Platform specific functions
// ================================================================================

#if SILKIT_SHM_WINDOWS

namespace {

auto ToWindowsName(const std::string& name) -> std::string
{
    // Visible in this session only. Services and users run in different sessions, and cannot share memory.
    return "Local\\" + name;
}

[[noreturn]] void ThrowLastError(const char* what)
{
    throw SilKit::SilKitError{fmt::format("{} failed with error {}", what, GetLastError())};
}

} // namespace

auto SharedMemorySegment::IsSupported() -> bool
{
    return true;
}

auto SharedMemorySegment::Create(size_t size) -> SharedMemorySegment
{
    SharedMemorySegment segment;
    segment._name = MakeRandomName();
    segment._size = size;

    const auto handle = CreateFileMappingA(
        INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, static_cast<DWORD>(static_cast<uint64_t>(size) >> 32),
        static_cast<DWORD>(size & 0xffffffffu), ToWindowsName(segment._name).c_str());
    if (handle == nullptr)
    {
        ThrowLastError("CreateFileMapping");
    }
    const auto alreadyExists = GetLastError() == ERROR_ALREADY_EXISTS;
    segment._handle = reinterpret_cast<intptr_t>(handle);
    if (alreadyExists)
    {
        throw SilKit::SilKitError{"The name of the shared memory segment is already in use"};
    }

    segment._data = static_cast<uint8_t*>(MapViewOfFile(handle, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, size));
    if (segment._data == nullptr)
    {
        ThrowLastError("MapViewOfFile");
    }
    return segment;
}

auto SharedMemorySegment::Open(const std::string& name, size_t size, Access access) -> SharedMemorySegment
{
    ValidateName(name);

    SharedMemorySegment segment;
    segment._name = name;
    segment._size = size;

    const DWORD rights = access == Access::ReadOnly ? FILE_MAP_READ : (FILE_MAP_READ | FILE_MAP_WRITE);
    const auto handle = OpenFileMappingA(rights, FALSE, ToWindowsName(name).c_str());
    if (handle == nullptr)
    {
        ThrowLastError("OpenFileMapping");
    }

    // NB: fails if the segment is smaller than size
    segment._data = static_cast<uint8_t*>(MapViewOfFile(handle, rights, 0, 0, size));
    const auto error = GetLastError();
    CloseHandle(handle);
    if (segment._data == nullptr)
    {
        SetLastError(error);
        ThrowLastError("MapViewOfFile");
    }
    return segment;
}

auto SharedMemorySegment::RemoveStaleSegments() -> size_t
{
    return 0;
}

void SharedMemorySegment::Unlink() noexcept
{
    // the name exists for as long as there is an open handle
    if (_handle != InvalidHandle)
    {
        CloseHandle(reinterpret_cast<HANDLE>(_handle));
        _handle = InvalidHandle;
    }
}

void SharedMemorySegment::Reset() noexcept
{
    Unlink();
    if (_data != nullptr)
    {
        UnmapViewOfFile(_data);
        _data = nullptr;
    }
}

#elif SILKIT_SHM_POSIX

namespace {

auto ToPosixName(const std::string& name) -> std::string
{
    return "/" + name;
}

[[noreturn]] void ThrowError(const char* what, int error)
{
    throw SilKit::SilKitError{fmt::format("{} failed: {}", what, std::strerror(error))};
}

//! \brief Reserve the memory, so that a full /dev/shm is an error here, and not a SIGBUS later.
void Reserve(int fd, size_t size)
{
#if defined(__APPLE__)
    if (ftruncate(fd, static_cast<off_t>(size)) != 0)
    {
        ThrowError("ftruncate", errno);
    }
#else
    int error{0};
    do
    {
        error = posix_fallocate(fd, 0, static_cast<off_t>(size));
    } while (error == EINTR);

    if (error != 0)
    {
        ThrowError("posix_fallocate", error);
    }
#endif
}

/*! \brief Mark the segment as used by a living process, until the file descriptor is closed.
 *
 * \return False if RemoveStaleSegments of another process has removed the segment, because it was not marked yet.
 */
auto LockAsAlive([[maybe_unused]] int fd) -> bool
{
#if defined(__linux__)
    struct stat status
    {
    };
    return flock(fd, LOCK_SH | LOCK_NB) == 0 && fstat(fd, &status) == 0 && status.st_nlink > 0;
#else
    return true;
#endif
}

auto Map(int fd, size_t size, int protection) -> uint8_t*
{
    auto* data = mmap(nullptr, size, protection, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED)
    {
        ThrowError("mmap", errno);
    }
    return static_cast<uint8_t*>(data);
}

} // namespace

auto SharedMemorySegment::IsSupported() -> bool
{
    return true;
}

auto SharedMemorySegment::Create(size_t size) -> SharedMemorySegment
{
    if (size == 0)
    {
        throw SilKit::SilKitError{"A shared memory segment must not be empty"};
    }

    constexpr int maximumAttempts = 10;
    for (int attempt = 0; attempt < maximumAttempts; ++attempt)
    {
        const auto name = MakeRandomName();
        const auto fd = shm_open(ToPosixName(name).c_str(), O_CREAT | O_EXCL | O_RDWR, S_IRUSR | S_IWUSR);
        if (fd < 0)
        {
            ThrowError("shm_open", errno);
        }

        // From here on, the destructor cleans up.
        SharedMemorySegment segment;
        segment._name = name;
        segment._size = size;
        segment._handle = fd;

        if (!LockAsAlive(fd))
        {
            continue;
        }
        Reserve(fd, size);
        segment._data = Map(fd, size, PROT_READ | PROT_WRITE);
        return segment;
    }
    throw SilKit::SilKitError{"The shared memory segment was removed by another process"};
}

auto SharedMemorySegment::Open(const std::string& name, size_t size, Access access) -> SharedMemorySegment
{
    ValidateName(name);

    const auto isReadOnly = access == Access::ReadOnly;
    const auto fd = shm_open(ToPosixName(name).c_str(), isReadOnly ? O_RDONLY : O_RDWR, 0);
    if (fd < 0)
    {
        ThrowError("shm_open", errno);
    }

    // The mapping stays valid without the file descriptor. It is not kept, only the creator holds the lock.
    struct FdCloser
    {
        int fd;
        ~FdCloser()
        {
            close(fd);
        }
    } closer{fd};

    struct stat status
    {
    };
    if (fstat(fd, &status) != 0)
    {
        ThrowError("fstat", errno);
    }
    if (size == 0 || status.st_size < 0 || static_cast<uint64_t>(status.st_size) < size)
    {
        throw SilKit::SilKitError{"The shared memory segment is smaller than expected"};
    }

    SharedMemorySegment segment;
    segment._name = name;
    segment._size = size;
    segment._data = Map(fd, size, isReadOnly ? PROT_READ : (PROT_READ | PROT_WRITE));
    return segment;
}

auto SharedMemorySegment::RemoveStaleSegments() -> size_t
{
    size_t count{0};
#if defined(__linux__)
    // POSIX has no function to list segments, but on Linux they are files in this directory.
    auto* directory = opendir("/dev/shm");
    if (directory == nullptr)
    {
        return 0;
    }

    while (const auto* entry = readdir(directory))
    {
        const std::string name{entry->d_name};
        if (name.compare(0, NamePrefix.size(), NamePrefix) != 0)
        {
            continue;
        }

        // NB: fails for segments of other users
        const auto fd = shm_open(ToPosixName(name).c_str(), O_RDWR, 0);
        if (fd < 0)
        {
            continue;
        }

        // The lock of a process ends with the process, no matter how. NB: The creator notices if this happens before it
        // has got its lock, see LockAsAlive.
        if (flock(fd, LOCK_EX | LOCK_NB) == 0 && shm_unlink(ToPosixName(name).c_str()) == 0)
        {
            ++count;
        }
        close(fd);
    }
    closedir(directory);
#endif
    return count;
}

void SharedMemorySegment::Unlink() noexcept
{
    if (_handle != InvalidHandle)
    {
        // NB: before the lock is released, otherwise RemoveStaleSegments might remove it as well
        shm_unlink(("/" + _name).c_str());
        close(static_cast<int>(_handle));
        _handle = InvalidHandle;
    }
}

void SharedMemorySegment::Reset() noexcept
{
    Unlink();
    if (_data != nullptr)
    {
        munmap(_data, _size);
        _data = nullptr;
    }
}

#else

auto SharedMemorySegment::IsSupported() -> bool
{
    return false;
}

auto SharedMemorySegment::Create(size_t) -> SharedMemorySegment
{
    throw SilKit::SilKitError{"Shared memory is not supported on this platform"};
}

auto SharedMemorySegment::Open(const std::string&, size_t, Access) -> SharedMemorySegment
{
    throw SilKit::SilKitError{"Shared memory is not supported on this platform"};
}

auto SharedMemorySegment::RemoveStaleSegments() -> size_t
{
    return 0;
}

void SharedMemorySegment::Unlink() noexcept {}

void SharedMemorySegment::Reset() noexcept {}

#endif


// ================================================================================
//  Common functions
// ================================================================================

SharedMemorySegment::SharedMemorySegment(SharedMemorySegment&& other) noexcept
{
    Swap(other);
}

auto SharedMemorySegment::operator=(SharedMemorySegment&& other) noexcept -> SharedMemorySegment&
{
    // NB: other gets the old segment only for a moment, it must not live as long as other
    SharedMemorySegment moved{std::move(other)};
    Swap(moved);
    return *this;
}

SharedMemorySegment::~SharedMemorySegment()
{
    Reset();
}

void SharedMemorySegment::Swap(SharedMemorySegment& other) noexcept
{
    using std::swap;
    swap(_name, other._name);
    swap(_data, other._data);
    swap(_size, other._size);
    swap(_handle, other._handle);
}

} // namespace VSilKit
