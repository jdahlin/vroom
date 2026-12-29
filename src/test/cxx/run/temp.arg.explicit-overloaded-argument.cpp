//% flags -std=c++11
/* [temp.arg.explicit]/3: a template-id that names one of several function
   templates, as the argument of one that names several too: what the inner
   list is no argument of fails no outer template (libsass' prelexer) */
extern "C" int printf(const char *, ...);

typedef const char *(*Matcher)(const char *);
extern const char word[] = "ab";

template <char c> const char *exactly(const char *text)
{
    return text && *text == c ? text + 1 : nullptr;
}
template <const char *expected> const char *exactly(const char *text)
{
    const char *left = expected;
    while (text && *left && *text == *left)
        text++, left++;
    return *left ? nullptr : text;
}
template <Matcher only> const char *sequence(const char *text)
{
    return only(text);
}
template <Matcher first, Matcher second, Matcher... rest>
const char *sequence(const char *text)
{
    text = first(text);
    return text ? sequence<second, rest...>(text) : nullptr;
}
struct Parser {
    const char *at;
    template <Matcher matcher> bool lex()
    {
        const char *end = matcher(at);
        if (end)
            at = end;
        return end;
    }
};

int main()
{
    printf("%s\n", sequence<exactly<word>, exactly<':'>, exactly<'/'>>("ab:/x"));
    printf("%d\n", sequence<exactly<'a'>, exactly<word>>("abab") == nullptr);
    Parser parser{"-ab+"};
    bool both = parser.lex < sequence < exactly<'-'>, exactly < word >> > ();
    printf("%d %s\n", both, parser.at);
}
