#ifndef LEANING_SMALL_BY_H
#define LEANING_SMALL_BY_H
#include "leaning-small.h"
constexpr bool small_int = is_small<int>;
template <> inline constexpr bool is_small<char> = false;
#endif
