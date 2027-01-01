//% flags -fshort-wchar
// #2251: wchar_t is an unsigned type of 16 bits, and so are wide literals.
static_assert(sizeof(wchar_t) == 2);
static_assert(static_cast<wchar_t>(-1) > 0);
static_assert(sizeof(L"ab") == 6);
static_assert(L'\xffff' == 0xffff);

template <typename T> constexpr unsigned size_of(T) { return sizeof(T); }
static_assert(size_of(L'a') == 2);

int main()
{
    const wchar_t *volatile text = L"a\u00e9\U0001f600";
    const wchar_t *p = text;
    /* (the last one is a surrogate pair) */
    return !(p[0] == 'a' && p[1] == 0xe9 && p[2] == 0xd83d && p[3] == 0xde00 &&
             p[4] == 0);
}
