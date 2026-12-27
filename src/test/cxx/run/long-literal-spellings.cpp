//% flags -std=c++20
/* literals and names whose spellings are longer than any fixed buffer: a raw
   string with a ud-suffix (nlohmann/json's tests), a number with one, a
   static_assert message, and a suffix ([lex.ext], [dcl.pre]) */
typedef decltype(sizeof 0) size_t;

constexpr size_t operator""_length(const char *, size_t n) { return n; }
constexpr size_t operator""_digits(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}
constexpr int operator""_ssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssss(unsigned long long v)
{
    return static_cast<int>(v);
}

constexpr size_t document = R"(line 00 of the document
line 01 of the document
line 02 of the document
line 03 of the document
line 04 of the document
line 05 of the document
line 06 of the document
line 07 of the document
line 08 of the document
line 09 of the document
line 10 of the document
line 11 of the document
line 12 of the document
line 13 of the document
line 14 of the document
line 15 of the document
line 16 of the document
line 17 of the document
line 18 of the document
line 19 of the document
line 20 of the document
line 21 of the document
line 22 of the document
line 23 of the document
line 24 of the document
line 25 of the document
line 26 of the document
line 27 of the document
line 28 of the document
line 29 of the document
line 30 of the document
line 31 of the document
line 32 of the document
line 33 of the document
line 34 of the document
line 35 of the document
line 36 of the document
line 37 of the document
line 38 of the document
line 39 of the document)"_length;
static_assert(document == 959, "message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message message ");

int main()
{
    if (1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111_digits != 400)
        return 1;
    if (7_ssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssss != 7)
        return 2;
    return R"(line 00 of the document
line 01 of the document
line 02 of the document
line 03 of the document
line 04 of the document
line 05 of the document
line 06 of the document
line 07 of the document
line 08 of the document
line 09 of the document
line 10 of the document
line 11 of the document
line 12 of the document
line 13 of the document
line 14 of the document
line 15 of the document
line 16 of the document
line 17 of the document
line 18 of the document
line 19 of the document
line 20 of the document
line 21 of the document
line 22 of the document
line 23 of the document
line 24 of the document
line 25 of the document
line 26 of the document
line 27 of the document
line 28 of the document
line 29 of the document
line 30 of the document
line 31 of the document
line 32 of the document
line 33 of the document
line 34 of the document
line 35 of the document
line 36 of the document
line 37 of the document
line 38 of the document
line 39 of the document)"_length != document;
}
