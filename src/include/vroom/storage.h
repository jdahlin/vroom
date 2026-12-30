/*
 * storage.h: the memory behind the strings and arrays of a value that the
 * library returns or takes (Invocation, Plan, Diagnostics, ...).
 *
 * Purpose: such a value is kept alive as one thing, and its string_views and
 * spans stay valid as long as it does, also after it was moved.
 * Boundary: no general allocator; a job's working memory is the job's own
 * (vroom/job-context.h) and is never seen outside the library.
 * Threads: one thread at a time adds; any number may read what was added.
 */
#ifndef VCC_VROOM_STORAGE_H
#define VCC_VROOM_STORAGE_H

#include <algorithm>
#include <initializer_list>
#include <string.h>
#include <string_view>
#include <type_traits>

#include "common/allocator.h"
#include "common/block-arena.h"
#include "common/span.h"
#include "common/vector.h"

namespace vroom
{

/* an array that grows and frees its memory: what working lists are */
template <class T> using List = common::Owned<common::vector<T>>;

class Storage
{
  public:
    /* a copy of `text`, with a NUL after it that is not counted */
    std::string_view text_copy(std::string_view text)
    {
        if (text.empty())
            return "";
        char *copy = static_cast<char *>(memory.allocate(text.size() + 1));
        memcpy(copy, text.data(), text.size());
        copy[text.size()] = 0;
        return {copy, text.size()};
    }

    /* the parts, one behind the other, as one text */
    std::string_view text_join(std::initializer_list<std::string_view> parts)
    {
        size_t size = 0;
        for (const std::string_view part : parts)
            size += part.size();
        char *joined = static_cast<char *>(memory.allocate(size + 1));
        char *end = joined;
        for (const std::string_view part : parts)
            end = std::copy(part.begin(), part.end(), end);
        *end = 0;
        return {joined, size};
    }

    /* a copy of the elements; what they point to is not copied */
    template <class T>
    common::VspanRange<const T> array_copy(common::VspanRange<const T> from)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        if (from.empty())
            return {};
        T *copy = static_cast<T *>(memory.allocate(from.size() * sizeof(T)));
        memcpy(copy, from.begin(), from.size() * sizeof(T));
        return {copy, copy + from.size()};
    }

  private:
    common::Owned<common::BlockArena<4096>> memory;
};

} // namespace vroom
#endif
