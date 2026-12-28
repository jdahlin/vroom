#ifndef LEANING_SMALL_H
#define LEANING_SMALL_H
template <typename T> inline constexpr bool is_small = sizeof(T) < 8;
#endif
