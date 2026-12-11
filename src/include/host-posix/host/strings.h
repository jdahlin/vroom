#ifndef VCC_HOST_STRINGS_H
#define VCC_HOST_STRINGS_H
/* Case-insensitive string comparison, POSIX: port/strings.h is the interface. */
#include <strings.h>

namespace port
{

/* < 0, 0, > 0 as strcmp, ASCII case folded */
inline int string_compare_nocase(const char *a, const char *b)
{
    return strcasecmp(a, b);
}
inline int string_compare_nocase_n(const char *a, const char *b, size_t n)
{
    return strncasecmp(a, b, n);
}

} // namespace port
#endif
