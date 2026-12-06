// [dcl.init.string] with GCC's and clang's extension: a string literal in
// parentheses, in braces or not, initializes a character array as the
// literal does
#include <stdio.h>

constexpr unsigned char a[] = ("foo"), b[] = {("foo")}, c[6] = {("foo")};
static_assert(sizeof(a) == 4 && sizeof(b) == 4 && c[5] == 0, "");
static_assert(a[0] == 'f' && b[1] == 'o' && c[2] == 'o', "");
char global[] = (("bar"));

int main()
{
    char local[8] = ("local");
    const char wide[] = {("xy")};
    printf("%s %s %s %s %s %zu\n", a, b, c, global, local, sizeof wide);
    return 0;
}
