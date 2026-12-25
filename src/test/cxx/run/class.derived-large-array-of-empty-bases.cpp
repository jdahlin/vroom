/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
// (the offsets are the Itanium ABI's)
// [intro.object]/9: two objects of the same type have distinct addresses: an
// array of more than 4096 elements, each with an empty base, in a class with
// an empty member or base of the same type (WebKit's
// std::array<std::pair<uint16_t, char16_t>, 7724>)
struct Empty {};
struct alignas(16) Wide {};
struct Pair : Empty {
    unsigned short first, second;
};
struct WideElement : Wide {
    char c;
};
struct Table {
    Pair elements[7724];
};
struct First : Empty {
    Pair elements[7724];
    int last;
};
struct Nested : Empty {
    Table table;
    Empty after;
};
struct Derived : Table, Empty {
    char c;
};
struct Aligned : Wide {
    WideElement elements[5000];
    Wide last;
};
static_assert(sizeof(Table) == 4 * 7724);
int offset(const void *of, const void *in)
{
    return static_cast<const char *>(of) - static_cast<const char *>(in);
}
Table table;
First first;
Nested nested;
Derived derived;
Aligned aligned;
int main()
{
    table.elements[7723].second = 7;
    if (table.elements[7723].second != 7 || table.elements[7722].second)
        return 1;
    if (offset(first.elements, &first) != 2 ||
        offset(&first.last, &first) != 30900)
        return 2;
    if (offset(&nested.table, &nested) != 2 ||
        offset(&nested.after, &nested) != 30898 || sizeof(Nested) != 30900)
        return 3;
    if (offset(static_cast<Empty *>(&derived), &derived) != 30896 ||
        offset(&derived.c, &derived) != 30896 || sizeof(Derived) != 30898)
        return 4;
    if (offset(aligned.elements, &aligned) != 16 ||
        offset(&aligned.last, &aligned) != 80016 || sizeof(Aligned) != 80032)
        return 5;
    return 0;
}
