/* vcc-flags: -std=c23 */
/* __VA_OPT__'s ## operators apply before # and an outer ## see its content;
   a placemarker at an end of it leaves the outer ## nothing to paste, and
   keeps the space before it; digit separators stay in spellings (clang). */
#include <stdio.h>
#include <string.h>

#define S(...) #__VA_ARGS__
#define X(...) S(__VA_ARGS__)
#define H4(x, ...) __VA_OPT__(a x##x) ##b
#define H4B(x, ...) a##__VA_OPT__(x##x b)
#define H(a, ...) #__VA_OPT__(A3 __VA_ARGS__ a##__VA_ARGS__##a##c A3)
#define G(a, b) x a##b y

static int check(const char *got, const char *want)
{
    if (!strcmp(got, want))
        return 0;
    printf("got \"%s\", want \"%s\"\n", got, want);
    return 1;
}

int main(void)
{
    int failed = 0;

    failed += check(X(H4(, 1)), "a b");
    failed += check(X(H4B(, 1)), "a b");
    failed += check(H(, A3), "A3 A3 A3c A3");
    failed += check(X(G(, 1)), "x 1 y");
    failed += check(S(1'000), "1'000");
    failed += 1'000 != 1000;
    if (!failed)
        printf("ok\n");
    return failed;
}
