//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
// [lex.string]: string-literals of each encoding-prefix, their pieces
// concatenated, as arguments, operands and the values of static pointers;
// [ext:gnu_restrict]: __restrict in types and symbols.
extern "C" int puts(const char *);

const char *greeting = "global\t\"text\"";
const wchar_t *wide = L"wide";
const char16_t *utf16 = u"u16";
const char32_t *utf32 = U"u32";
const char8_t *utf8 = u8"\u00e5";

int first(const char *p)
{
    return p[0];
}
int first(const wchar_t *p)
{
    return p[0];
}
int first(const void *)
{
    return 1;
}
int third(const char (&text)[4])
{
    return text[2];
}
int next()
{
    static const char *text = "static";
    return *text++;
}


int sum(int *__restrict a, const int *__restrict__ b)
{
    return *a + *b;
}
int through(int *__restrict *p, int *__restrict const *q)
{
    return **p + **q;
}
template <class T> int size(T *)
{
    return sizeof(T);
}

int main()
{
    puts("Hello"
         ", world!");
    puts(greeting);
    if (wide[3] != L'e' || utf16[2] != u'6' || utf32[1] != U'3' ||
        utf8[1] != 0xa5)
        return 1;
    if (first("x") != 'x' || first(L"y") != 'y' || first(u"z") != 1)
        return 2;
    if ("abc"[1] != 'b' || *"q" != 'q' || third("abc") != 'c')
        return 3;
    if (sizeof("hello") != 6 || sizeof("a\0b") != 4 || sizeof(U"ab") != 12)
        return 4;
    if (next() != 's' || next() != 't')
        return 5;
    int x = 2;
    int *__restrict y = &x;
    int *z = y;
    if (sum(y, z) != 4 || through(&y, &y) != 4 || size(&y) != 8)
        return 6;
    return "abc"[3];
}
