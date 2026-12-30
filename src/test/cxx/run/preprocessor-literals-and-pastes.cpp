/* [cpp.cond]/12, [lex.ccon]: character literals of char8_t, char16_t and
   char32_t are unsigned in #if; [cpp.concat]: ## makes <=>, .* and ->*
   (GCC's ext/char8_t-char-literal-2.C, clang's Lexer/cxx2a-spaceship.cpp);
   [lex.ppnumber]: e after a digit separator takes no sign
   (cpp1y/digit-sep-pp-number.C); [cpp.line]: the number is decimal
   (cpp1y/digit-sep-line.C) */
#if u8'\0' - 1 < 0
#error char8_t is unsigned
#endif
#if u'\0' - 1 < 0
#error char16_t is unsigned
#endif
#if U'\0' - 1 < 0
#error char32_t is unsigned
#endif
#if '\0' - 1 > 0
#error char is signed here
#endif
#if u8'a' != 97
#error u8 is one literal
#endif

#define PASTE(a, b) a##b
struct S {
    int m;
    int operator<=>(S other) const
    {
        return m - other.m;
    }
};
static_assert(0x0'e-0xe == 0);
#line 0'10'0
static_assert(__LINE__ == 100);
int main()
{
    S s{3};
    int S::*p = &S::m;
    if (s PASTE(., *) p != 3 || (&s)PASTE(->, *) p != 3)
        return 1;
    return (s PASTE(<=, >) S{1}) != 2;
}
