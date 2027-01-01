// What the containers and the strings share: errors, and the editions.
#pragma once
#include <__v/utility.h>

// constexpr from C++20 on, where the standard says so for the containers
#if __cplusplus >= 202002L
#define _VXX_CONSTEXPR20 constexpr
#else
#define _VXX_CONSTEXPR20
#endif

namespace std
{
inline namespace __v1
{

// (in libv++.a, so that no caller has the code of a throw)
[[noreturn]] void __throw_length_error(const char *);
[[noreturn]] void __throw_out_of_range(const char *);
[[noreturn]] void __throw_invalid_argument(const char *);
[[noreturn]] void __throw_overflow_error(const char *);
[[noreturn]] void __throw_runtime_error(const char *);
[[noreturn]] void __throw_bad_alloc();
[[noreturn]] void __throw_bad_array_new_length();
[[noreturn]] void __throw_bad_function_call();
[[noreturn]] void __throw_bad_optional_access();
[[noreturn]] void __throw_bad_variant_access();
[[noreturn]] void __throw_bad_weak_ptr();

// the next size of a container of `size` objects that needs `more`: twice as many, or what it needs
constexpr size_t __grown(size_t __count, size_t __more, size_t __most)
{
    if (__most - __count < __more)
        __v1::__throw_length_error("a container of too many elements");
    const size_t __n = __count + (__count > __more ? __count : __more);
    return __n > __most ? __most : __n;
}

} // namespace __v1
} // namespace std
