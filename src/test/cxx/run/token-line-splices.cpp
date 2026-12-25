/* [lex.phases]/1.2: "Each instance of a backslash character immediately
   followed by a new-line character is deleted, splicing physical source
   lines": in the tokens whose spelling is not the source's, among ones
   whose spelling is; [lex.phases]/1.5: not in a raw string's */
#define TEXT(x) #x
#define JOIN(a, b) a##b

static int long_na\
me = 1\
2;

static const char *joined = "ab\
cd" "e" "f\
g";
static const char *raw = R"x(p\
q)x" "z";
static const char16_t *wide = u"a\
b" "c";
static int JOIN(sp\
lit, _name) = 0x\
1f;
static const char *text = TEXT(on\
e + tw\
o);

static bool same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

int main()
{
    int a_much_longer_name_than_the_ones_before = long_name;
    re\
turn a_much_longer_name_than_the_ones_before != 12 ||
        !same(joined, "abcdefg") || !same(raw, "p\\\nqz") ||
        wide[1] != u'b' || wide[2] != u'c' || wide[3] ||
        split_name +\
+ != 31 || split_name != 32 || !same(text, "one + two") ||
        'x\
' != 'x';
}
