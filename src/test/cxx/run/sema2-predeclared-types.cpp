//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
// [impl.clang]: the typedef-names __builtin_va_list, __int128_t and
// __uint128_t, which no declaration introduces.
// The va_list struct is a class the compiler declares (x86-64's in an
// array of one), in a std of its own where it is std::__va_list.
// Windows' is char *.
static_assert(!__is_fundamental(__builtin_va_list));
static_assert(__is_pointer(__builtin_va_list) ||
              __is_class(__builtin_va_list) != __is_array(__builtin_va_list));
static_assert(sizeof(__builtin_va_list) == 8 ||
              sizeof(__builtin_va_list) == 24 ||
              sizeof(__builtin_va_list) == 32);

struct Holder {
    __builtin_va_list list;
    char after;
};
static_assert(sizeof(Holder) == sizeof(__builtin_va_list) + 8);

namespace std
{
}

int format(const char *, __builtin_va_list, __int128_t *, __uint128_t *)
{
    return sizeof(__int128_t);
}

int main()
{
    return sizeof(__int128_t) + sizeof(__uint128_t) - 32;
}
