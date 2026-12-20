/*
 * The C library function a long double builtin calls on Windows x64, where long double is double; both front ends
 * ask it.  The UCRT exports every C99 `l` function (csqrtl, cbrtl, ...), as clang calls them, but none of the C89
 * ones (sinl: <math.h> defines them inline), and clang calls the double function for its intrinsics (ceil, fma, ...).
 */
#ifndef VCC_FRONTEND_MICROSOFT_LONG_DOUBLE_H
#define VCC_FRONTEND_MICROSOFT_LONG_DOUBLE_H
#include <array>
#include <string.h>

namespace frontend
{

/* NAME, or the double function it calls on Windows x64 (NAME without its l) */
inline const char *microsoft_library_function(const char *name)
{
    static constexpr auto doubles = std::to_array<const char *>(
        {/* C89 */
         "acos", "asin", "atan", "atan2", "ceil", "cos", "cosh", "exp", "fabs",
         "floor", "fmod", "frexp", "ldexp", "log", "log10", "modf", "pow",
         "sin", "sinh", "sqrt", "tan", "tanh", "hypot",
         /* clang's intrinsics */
         "trunc", "round", "roundeven", "rint", "nearbyint", "fma"});
    const char *called = name;
    for (const char *plain : doubles) {
        size_t n = strlen(plain);
        if (!strncmp(plain, name, n) && !strcmp(name + n, "l"))
            called = plain;
    }
    return called;
}

} // namespace frontend

#endif
