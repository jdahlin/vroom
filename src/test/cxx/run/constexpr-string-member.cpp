// [dcl.init.string]: an array member initialized by a string literal, in
// a mem-initializer or a default member initializer, read in constant
// expressions
#include <stdio.h>

struct T {
    char c[6];
    constexpr T() : c{"foo"} {}
};
constexpr T t;
static_assert(t.c[0] == 'f' && t.c[2] == 'o' && t.c[3] == 0 && t.c[5] == 0,
              "");

struct D {
    int before = 1;
    char text[4] = "ab";
    constexpr D() {}
};
constexpr D d;
static_assert(d.text[1] == 'b' && d.text[2] == 0 && d.before == 1, "");

int main()
{
    printf("%s %s %d\n", t.c, d.text, d.before);
    return 0;
}
