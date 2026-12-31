/*
 * frontend/cplusplus/c/os-log.h: the buffer __builtin_os_log_format fills (Apple's
 * os/trace_base.h; clang's OSLog.cpp, byte for byte), by its format; the one
 * reader of the format of both front ends.
 *
 * The buffer: a summary (1: a private item, 2: an item that is no scalar),
 * the items' number, and of each item a descriptor (kind << 4 | flags), its
 * data's size and its data.  Kinds: 0 scalar, 1 count, 2 string, 3 pointer
 * (%P), 4 object (%@), 6 errno (%m, no data), 7 mask (%{mask.X}: X's bytes,
 * 8 wide).  Flags, of %{...}: private 1, public 2, sensitive 5.
 */
#ifndef VCC_FRONTEND_C_OS_LOG_H
#define VCC_FRONTEND_C_OS_LOG_H

#include <array>
#include <stdint.h>
#include <string_view>

namespace cc
{

struct OsLogItem {
    uint8_t descriptor;
    /* of its data; of an argument, its promoted type's size: the caller's */
    uint8_t size;
    /* the argument after the format, or -1: the data is `value` */
    int argument;
    uint64_t value;
};

struct OsLogLayout {
    std::array<OsLogItem, 64> items;
    uint32_t count;
    /* what is wrong with the format, or null */
    const char *error;

    /* once the items' sizes are known */
    uint32_t bytes() const
    {
        uint32_t sum = 2;
        for (uint32_t i = 0; i < count; i++)
            sum += 2U + items[i].size;
        return sum;
    }
    uint8_t summary() const
    {
        unsigned all = 0;
        for (uint32_t i = 0; i < count; i++) {
            all |= items[i].descriptor & 1U;
            if (items[i].descriptor >> 4)
                all |= 2;
        }
        return static_cast<uint8_t>(all);
    }
};

/* the items of `format` given so many arguments after it: a conversion
   without an argument has none, and an argument without a conversion is in
   none */
OsLogLayout os_log_layout(std::string_view format, uint32_t arguments);

} // namespace cc

#endif
