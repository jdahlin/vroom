/*
 * iterator.h: what makes a model range's iterator a standard one, so that
 * std::views (zip, enumerate, reverse, ...) take the model's ranges.  An
 * iterator derives from ForwardIterator or BidirectionalIterator and defines
 * a default constructor, operator*, prefix ++ (and --) and ==; the base
 * gives the types std::iterator_traits reads and the postfix forms (hidden
 * friends: a member would be hidden by the derived prefix one).  operator*
 * returns a handle by value: the C++20 iterator concepts allow a prvalue
 * reference.  The checks: model/ranges.cpp.
 */
#pragma once

#include <cstddef>

namespace cplusplus::sema2
{

template <typename Derived, typename Value> struct ForwardIterator {
    // NOLINTBEGIN(readability-identifier-naming): std::iterator_traits's names
    using value_type = Value;
    using difference_type = std::ptrdiff_t;
    // NOLINTEND(readability-identifier-naming)
    friend Derived operator++(Derived &self, int)
    {
        Derived old = self;
        ++self;
        return old;
    }
};

template <typename Derived, typename Value>
struct BidirectionalIterator : ForwardIterator<Derived, Value> {
    friend Derived operator--(Derived &self, int)
    {
        Derived old = self;
        --self;
        return old;
    }
};

} // namespace cplusplus::sema2
