#ifndef ADDED_FIRST_H
#define ADDED_FIRST_H
#include "added-each.h"
// (as glibc's __pid_t_defined: the first header declares it)
#ifndef added_id_defined
typedef int added_id;
#define added_id_defined
#endif
// (as libc++'s __CORRECT_ISO_CPP_WCHAR_H_PROTO: this one if no other)
#if !defined(ADDED_PROTO)
#define ADDED_PROTO
#endif
inline int first_part()
{
    return added_part;
}
// (as glibc's off64_t)
#if defined __cplusplus && !defined added_wide_defined
typedef long added_wide;
#define added_wide_defined
#endif
#endif
