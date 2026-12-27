/* cxx-run-flags: -std=c++20 -DDEFINED=5'000 */
// [lex.icon], [lex.name] ([impl.clang]: U+2202, U+2207 and U+221E): a file with
// both a digit separator and an identifier of these characters is read in one
// way, the main file, an included one and a -D option's text.
#include "lex.name.mathematical-with-digit-separators.h"

extern "C" int printf(const char *, ...);

#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)

int ∂x = 1'000;
int y = 2'000;

int main()
{
    int x∞ = 3'0'0;
    printf("%d %d %d %d %d\n", ∂x, y, x∞, ∇included, DEFINED);
    printf("%s %s\n", TEXT(∂x), TEXT(1'000));
}
