// [lex.string]/1, [cpp.concat]: an encoding prefix pasted onto a raw string
// literal makes one token (libc++'s _LIBCPP_STATICALLY_WIDEN does it)
#define WIDE(s) L##s
#define U16(s) u##s
#define U8(s) u8##s
const wchar_t *a = WIDE(R"(\')");
const char16_t *b = U16(R"(a\b)");
const auto *c = U8(R"x()")x");
int main()
{
    if (a[0] != L'\\' || a[1] != L'\'' || a[2] != 0)
        return 1;
    if (b[0] != u'a' || b[1] != u'\\' || b[2] != u'b' || b[3] != 0)
        return 2;
    if (c[0] != static_cast<decltype(c[0])>(0x29) || c[1] != static_cast<decltype(c[1])>(0x22) || c[2] != 0)
        return 3;
    return 0;
}
