// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "silkit/util/Span.hpp"

#include <algorithm>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace SilKit {
namespace Util {

/*! \brief A Span<const T> together with shared ownership of the memory it views.
 *
 * Either owns a copy of a caller's payload, or views part of a larger buffer kept alive by a
 * shared_ptr, e.g. a deserialized payload aliasing the received message blob.
 *
 * Invariant: the viewed elements are immutable for as long as a SharedSpan referring to them
 * exists. Fill a buffer first, then wrap it.
 */
template <typename T>
class SharedSpan
{
    static_assert(!std::is_const<T>::value, "T must not be const");
    static_assert(!std::is_reference<T>::value, "T must not be a reference");

public:
    SharedSpan() = default;
    SharedSpan(const SharedSpan&) = default;
    // NB: moving resets the source's view, which would otherwise outlive its (moved) owner.
    SharedSpan(SharedSpan&& other) noexcept;

    auto operator=(const SharedSpan&) -> SharedSpan& = default;
    auto operator=(SharedSpan&& other) noexcept -> SharedSpan&;

    // NB: implicit, so that SharedSpan is a drop-in for a payload field assigned from a Span or a
    //     vector. These always allocate. A vector passed as an rvalue is moved, everything else is
    //     copied.
    SharedSpan(std::vector<T> vector);
    SharedSpan(std::initializer_list<T> initializerList);
    SharedSpan(Span<const T> span, size_t minimumSize = 0, T padValue = T{});

    //! \brief Views all of a vector, sharing its ownership instead of copying, e.g. a pooled receive blob.
    explicit SharedSpan(std::shared_ptr<const std::vector<T>> owner);

    //! \brief Views memory that stays valid for as long as the owner is referenced.
    SharedSpan(std::shared_ptr<const void> owner, Span<const T> view);

    // NB: & -qualified so that a span cannot be taken from a temporary SharedSpan, which would
    //     drop the last reference to the owner and leave the span dangling.
    auto AsSpan() const& -> Span<const T>;

    auto size() const -> size_t;
    auto empty() const -> bool;

    //! \brief A view of count elements starting at offset, retaining the same owner.
    auto Subspan(size_t offset, size_t count) const -> SharedSpan;

private:
    std::shared_ptr<const void> _owner;
    Span<const T> _view;
};

template <typename T>
bool ItemsAreEqual(const SharedSpan<T>& lhs, const SharedSpan<T>& rhs);

// ================================================================================
//  Inline Implementations
// ================================================================================

template <typename T>
SharedSpan<T>::SharedSpan(SharedSpan&& other) noexcept
    : _owner{std::move(other._owner)}
    , _view{std::exchange(other._view, {})}
{
}

template <typename T>
auto SharedSpan<T>::operator=(SharedSpan&& other) noexcept -> SharedSpan&
{
    _owner = std::move(other._owner);
    _view = std::exchange(other._view, {});
    return *this;
}

template <typename T>
SharedSpan<T>::SharedSpan(std::vector<T> vector)
{
    auto owner = std::make_shared<std::vector<T>>(std::move(vector));
    _view = Span<const T>{owner->data(), owner->size()};
    _owner = std::move(owner);
}

template <typename T>
SharedSpan<T>::SharedSpan(std::initializer_list<T> initializerList)
    : SharedSpan(std::vector<T>{initializerList})
{
}

template <typename T>
SharedSpan<T>::SharedSpan(const Span<const T> span, const size_t minimumSize, const T padValue)
{
    auto owner = std::make_shared<std::vector<T>>(span.begin(), span.end());
    owner->resize((std::max)(owner->size(), minimumSize), padValue);
    _view = Span<const T>{owner->data(), owner->size()};
    _owner = std::move(owner);
}

template <typename T>
SharedSpan<T>::SharedSpan(std::shared_ptr<const std::vector<T>> owner)
{
    if (owner != nullptr)
    {
        _view = Span<const T>{owner->data(), owner->size()};
        _owner = std::move(owner);
    }
}

template <typename T>
SharedSpan<T>::SharedSpan(std::shared_ptr<const void> owner, Span<const T> view)
    : _owner{std::move(owner)}
    , _view{view}
{
}

template <typename T>
auto SharedSpan<T>::AsSpan() const& -> Span<const T>
{
    return _view;
}

template <typename T>
auto SharedSpan<T>::size() const -> size_t
{
    return _view.size();
}

template <typename T>
auto SharedSpan<T>::empty() const -> bool
{
    return _view.empty();
}

template <typename T>
auto SharedSpan<T>::Subspan(size_t offset, size_t count) const -> SharedSpan
{
    if (offset > _view.size() || count > _view.size() - offset)
    {
        throw OutOfRangeError("invalid SharedSpan<T>::Subspan range");
    }

    SharedSpan result;
    result._owner = _owner;
    result._view = Span<const T>{_view.data() + offset, count};
    return result;
}

template <typename T>
bool ItemsAreEqual(const SharedSpan<T>& lhs, const SharedSpan<T>& rhs)
{
    return ItemsAreEqual(lhs.AsSpan(), rhs.AsSpan());
}

} // namespace Util
} // namespace SilKit
