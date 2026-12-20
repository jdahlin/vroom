/*
 * microsoft-long-double.h: which C library function a long double builtin calls on a Microsoft target, where long
 * double is double.  Both front ends ask it (frontend/c/library-function.cpp, cplusplus/vir-build/call.cpp).
 *
 * clang calls the `l` function (csqrtl, cabsl, cbrtl, sinl, ...) except where it lowers the builtin as an
 * intrinsic of the double operation (ceil, floor, trunc, round, roundeven, rint, nearbyint, fma, frexp, modf).
 * The UCRT exports every C99 `l` function, but not the C89 ones (sinl, powl, sqrtl, ... and hypotl): <math.h>
 * defines those inline over the double function, so a call of sinl does not link.  So the `l` name stays except for
 * the C89 functions and clang's intrinsics, which call the double function: what clang calls wherever its call links.
 */
#ifndef VCC_FRONTEND_MICROSOFT_LONG_DOUBLE_H
#define VCC_FRONTEND_MICROSOFT_LONG_DOUBLE_H
#include <array>
#include <string.h>

namespace frontend
{

/* does the long double function NAME (ending in l) call the double function, NAME without its l, on a Microsoft
   target? */
inline bool microsoft_calls_double_function(const char *name)
{
    static constexpr auto double_named = std::to_array<const char *>(
        {/* C89: no l function in the UCRT */
         "acosl", "asinl", "atanl", "atan2l", "ceill", "cosl", "coshl", "expl",
         "fabsl", "floorl", "fmodl", "frexpl", "ldexpl", "logl", "log10l",
         "modfl", "powl", "sinl", "sinhl", "sqrtl", "tanl", "tanhl", "hypotl",
         /* clang's intrinsics of the double operation */
         "truncl", "roundl", "roundevenl", "rintl", "nearbyintl", "fmal"});
    bool found = false;
    for (const char *n : double_named)
        if (!strcmp(n, name))
            found = true;
    return found;
}

} // namespace frontend

#endif
