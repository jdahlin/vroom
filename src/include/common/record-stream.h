/*
 * record-stream.h: records as bytes and back, by one description of each.
 *
 * What a record holds is said once, as a function template over the stream, which RecordWriter and RecordReader
 * run alike:
 *
 *     template <class Stream> void record(Stream &stream, Thing &t)
 *     {
 *         auto &[size, name] = t;     (a field added to Thing no longer compiles here)
 *         stream(size, name);
 *     }
 *
 * Bytes are as they lie in memory, so only what has none that mean nothing (padding) goes as a whole: the output is
 * a function of the values.  The reader never reads outside its bytes; once something does not fit, `ok` is false
 * and what is read is zero.  It does not judge what the values say.
 */
#ifndef VCC_COMMON_RECORD_STREAM_H
#define VCC_COMMON_RECORD_STREAM_H

#include <bit>
#include <stdint.h>
#include <string.h>
#include <type_traits>

#include "common/buffer.h"
#include "common/vector.h"

namespace common
{

static_assert(std::endian::native == std::endian::little,
              "records are written as they lie in memory");

template <class T>
concept PlainRecord =
    std::has_unique_object_representations_v<T> && !std::is_pointer_v<T>;

struct RecordWriter {
    static constexpr bool is_reading = false;
    common::Buffer *out = nullptr;
    bool ok = true;

    template <PlainRecord... T> void operator()(T &...values)
    {
        (common::buffer_value_append(out, values), ...);
    }
    /* n elements at p, of which the reader is told n */
    template <PlainRecord T> void array(const T *p, uint32_t &n)
    {
        (*this)(n);
        common::buffer_append(out, p, size_t{n} * sizeof(T));
    }
    template <PlainRecord T> void elements(const common::vector<T> &v)
    {
        uint32_t n = v.size();
        array(v.data(), n);
    }
};

struct RecordReader {
    static constexpr bool is_reading = true;
    const char *at = nullptr;
    size_t left = 0;
    bool ok = true;

    /* the next n bytes; null: there are not so many */
    const char *take(size_t n)
    {
        if (!ok || n > left) {
            ok = false;
            return nullptr;
        }
        const char *taken = at;
        at += n;
        left -= n;
        return taken;
    }
    template <PlainRecord... T> void operator()(T &...values)
    {
        (value(values), ...);
    }
    /* a count of things that take at least `size` bytes each */
    uint32_t count(size_t size)
    {
        uint32_t n = 0;
        value(n);
        if (n > left / size)
            ok = false;
        if (!ok)
            return 0;
        return n;
    }
    template <PlainRecord T> void elements(common::vector<T> &v)
    {
        v.clear();
        const uint32_t n = count(sizeof(T));
        if (n)
            memcpy(static_cast<void *>(v.extend(n)),
                   take(size_t{n} * sizeof(T)), size_t{n} * sizeof(T));
    }

  private:
    template <class T> void value(T &v)
    {
        if (const char *bytes = take(sizeof(T)))
            memcpy(static_cast<void *>(&v), bytes, sizeof(T));
        else
            v = T{};
    }
};

} // namespace common
#endif
