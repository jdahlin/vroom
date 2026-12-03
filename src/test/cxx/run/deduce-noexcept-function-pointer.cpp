/* [temp.deduct.call]/4.2: a pointer to a noexcept function deduces against
   a parameter of pointer to function without it (LLVM's to_float with
   glibc's strtof, declared noexcept(true)). */
#include <stdio.h>

static float half(const char *, char **) noexcept { return 0.5f; }
static double twice(const char *, char **) noexcept(true) { return 2.0; }

template <typename N> N call(N (*f)(const char *, char **))
{
    return f("x", nullptr);
}

int main()
{
    printf("%g %g\n", static_cast<double>(call(half)), call(twice));
    return 0;
}
