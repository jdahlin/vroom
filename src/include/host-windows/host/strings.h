#ifndef VCC_HOST_STRINGS_H
#define VCC_HOST_STRINGS_H
/* Case-insensitive string comparison, Windows: port/strings.h is the interface. */
#include <string.h>

namespace port
{

inline int string_compare_nocase(const char *a, const char *b)
{
    return _stricmp(a, b);
}
inline int string_compare_nocase_n(const char *a, const char *b, size_t n)
{
    return _strnicmp(a, b, n);
}

} // namespace port
#endif
