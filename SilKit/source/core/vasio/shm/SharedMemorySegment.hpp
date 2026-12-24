// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace VSilKit {

/*! \brief A named block of memory that several processes of the same user on this computer can map.
 *
 * The memory is freed when the last process has unmapped it. The name is removed by the creator, see Unlink.
 */
class SharedMemorySegment
{
public:
    enum class Access
    {
        ReadOnly,
        ReadWrite,
    };

    //! \brief False on platforms where Create and Open always throw.
    static auto IsSupported() -> bool;

    /*! \brief Create a segment with a new random name. Its bytes are zero.
     *
     * The memory is reserved immediately. This fails if there is not enough of it, instead of crashing on first access.
     *
     * \throw SilKit::SilKitError The segment could not be created.
     */
    static auto Create(size_t size) -> SharedMemorySegment;

    /*! \brief Map a segment that was created by another process.
     *
     * \param size Bytes to map. Fails if the segment is smaller, because accessing the missing part would crash.
     * \throw SilKit::SilKitError There is no such segment, it is too small, or it is not accessible.
     */
    static auto Open(const std::string& name, size_t size, Access access) -> SharedMemorySegment;

    /*! \brief Remove the names of segments whose creator has crashed, to free their memory.
     *
     * Does nothing on platforms that free them automatically (Windows), or that cannot list them (macOS).
     * \return The number of removed segments.
     */
    static auto RemoveStaleSegments() -> size_t;

    SharedMemorySegment() = default;
    SharedMemorySegment(const SharedMemorySegment&) = delete;
    SharedMemorySegment(SharedMemorySegment&& other) noexcept;
    auto operator=(const SharedMemorySegment&) -> SharedMemorySegment& = delete;
    auto operator=(SharedMemorySegment&& other) noexcept -> SharedMemorySegment&;
    ~SharedMemorySegment();

    /*! \brief Remove the name, so that the segment cannot be opened anymore. Existing mappings stay valid.
     *
     * Only the creator may call it. Implied by the destructor of the creator.
     */
    void Unlink() noexcept;

    auto Name() const -> const std::string&
    {
        return _name;
    }

    //! \brief Must not be written to if the segment was opened as ReadOnly.
    auto Data() const -> uint8_t*
    {
        return _data;
    }

    auto Size() const -> size_t
    {
        return _size;
    }

private:
    void Reset() noexcept;
    void Swap(SharedMemorySegment& other) noexcept;

    std::string _name;
    uint8_t* _data{nullptr};
    size_t _size{0};
    //! The name, and on Linux the lock that tells others that the creator is alive, exist until this is closed.
    intptr_t _handle{InvalidHandle};

    static constexpr intptr_t InvalidHandle{-1};
};

} // namespace VSilKit
