// A volatile array initialized by a string literal ([dcl.init.string]): alone, in braces, with zeros after
// it, in an array of arrays, as a member and of each character type.
extern "C" void abort();

template <class T, unsigned long N> int sum(volatile T (&a)[N])
{
    int total = 0;
    for (unsigned long i = 0; i < N; i++)
        total = total * 3 + static_cast<int>(a[i]);
    return total;
}
struct Named {
    int before;
    char name[6];
    int after;
};
struct Holder {
    volatile char name[4] = "xyz";
};
// (nothing reads these)
void unread()
{
    volatile char a[] = "abc", b[5] = "abc", c[] = {"abc"}, d[2][4] = {"abc", "de"};
    volatile wchar_t w[] = L"abc";
    volatile Named n = {1, "abc", 2};
}

int main()
{
    volatile char a[] = "abc", b[5] = "abc", c[] = {"abc"}, d[2][4] = {"abc", "de"};
    volatile wchar_t w[] = L"abc";
    volatile unsigned char u[4] = u8"abc";
    volatile char16_t s[] = u"abc";
    volatile char32_t l[5] = U"abc";
    volatile Named n = {1, "abc", 2};
    Holder h;
    const int abc = ((97 * 3 + 98) * 3 + 99) * 3;

    unread();
    if (sizeof a != 4 || sizeof c != 4 || sum(a) != abc || sum(b) != abc * 3 || sum(c) != abc)
        abort();
    if (sum(d[0]) != abc || sum(d[1]) != (100 * 3 + 101) * 9)
        abort();
    if (sum(w) != abc || sum(u) != abc || sum(s) != abc || sum(l) != abc * 3)
        abort();
    if (n.before != 1 || sum(n.name) != abc * 9 || n.after != 2)
        abort();
    if (sum(h.name) != ((120 * 3 + 121) * 3 + 122) * 3)
        abort();
}
