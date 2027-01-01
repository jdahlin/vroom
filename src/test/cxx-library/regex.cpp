// <regex> [re]: the grammars, the algorithms, the iterators
#include <assert.h>
#include <list>
#include <regex>
#include <sstream>
#include <string>

using std::cmatch;
using std::regex;
using std::smatch;
using std::string;
namespace rc = std::regex_constants;

// what the expression finds in the text: its marked expressions, each in < >, and - for one that took no part
static string found(const char *expression, const char *text,
                    rc::syntax_option_type f = rc::ECMAScript,
                    rc::match_flag_type g = rc::match_default)
{
    const regex e(expression, f);
    cmatch m;
    if (!std::regex_search(text, m, e, g))
        return "none";
    string s;
    for (const auto &x : m)
        s += x.matched ? "<" + x.str() + ">" : string("-");
    return s;
}
static int error_of(const char *expression,
                    rc::syntax_option_type f = rc::ECMAScript)
{
    try {
        const regex e(expression, f);
    } catch (const std::regex_error &e) {
        assert(*e.what());
        return e.code();
    }
    return 0;
}

static void ecmascript()
{
    assert(found("b", "abc") == "<b>");
    assert(found("a|ab", "abc") == "<a>");
    assert(found("((a)|(ab))((c)|(bc))", "abc") == "<abc><a><a>-<bc>-<bc>");
    assert(found("a[a-z]{2,4}", "abcdefghi") == "<abcde>");
    assert(found("a[a-z]{2,4}?", "abcdefghi") == "<abc>");
    assert(found("(aa|aabaac|ba|b|c)*", "aabaac") == "<aaba><ba>");
    assert(found("(z)((a+)?(b+)?(c))*", "zaacbbbcac") ==
           "<zaacbbbcac><z><ac><a>-<c>");
    assert(found("(a*)*", "b") == "<>-");
    assert(found("(?=(a+))", "baaabac") == "<><aaa>");
    assert(found("(?=(a+))a*b\\1", "baaabac") == "<aba><a>");
    assert(found("(.*?)a(?!(a+)b\\2c)\\2(.*)", "baaabaac") ==
           "<baaabaac><ba>-<abaac>");
    assert(found("(?:ab)+", "xababy") == "<abab>");
    assert(found("(a*)b\\1+", "baaaac") == "<b><>");
    assert(found("\\bfoo\\b", "a foo b") == "<foo>");
    assert(found("\\bfoo\\b", "afoo b") == "none");
    assert(found("\\Boo", "foo") == "<oo>");
    assert(found("\\d+\\.\\D", "x12.y") == "<12.y>");
    assert(found("[\\w-]+", "  a_b-c d") == "<a_b-c>");
    assert(found("[^\\s]+", "  abc d") == "<abc>");
    assert(found("[[:alpha:]_]+", "12ab_3") == "<ab_>");
    assert(found("[[.hyphen.]a]+", "b-a-") == "<-a->");
    assert(found("[[=a=]]+", "xaAb", rc::icase) == "<aA>");
    assert(found("[]a", "a") == "none");
    assert(found("[^]", "a") == "<a>");
    assert(found("\\x41\\u0042\\cJ\\0?", "AB\n") == "<AB\n>");
    assert(found("HeL+o", "say hello", rc::icase) == "<hello>");
    assert(found("[A-C]+", "xabcd", rc::icase) == "<abc>");
    assert(found("^b", "a\nb") == "none");
    assert(found("^b$", "a\nb\nc", rc::ECMAScript | rc::multiline) == "<b>");
    assert(found("a.c", "a\nc abc") == "<abc>");
    assert(found("(a)(b)", "ab", rc::ECMAScript | rc::nosubs) == "<ab>");
    assert(found("(a|b)*?c", "abac") == "<abac><a>");
    assert(found("(?:a?)*?b", "aab") == "<aab>");
    assert(found("(a?){3}b", "ab") == "<ab><>");
    assert(found("()*x", "x") == "<x>-");
    assert(found("", "abc") == "<>");

    assert(error_of("(") == rc::error_paren);
    assert(error_of(")") == rc::error_paren);
    assert(error_of("[a") == rc::error_brack);
    assert(error_of("a{2") == rc::error_brace);
    assert(error_of("a{2,1}") == rc::error_badbrace);
    assert(error_of("a{x}") == rc::error_badbrace);
    assert(error_of("*a") == rc::error_badrepeat);
    assert(error_of("a**") == rc::error_badrepeat);
    assert(error_of("[b-a]") == rc::error_range);
    assert(error_of("[[:nix:]]") == rc::error_ctype);
    assert(error_of("[[.nix.]]") == rc::error_collate);
    assert(error_of("(a)\\2") == rc::error_backref);
    assert(error_of("\\") == rc::error_escape);
    assert(error_of("\\u1234") == rc::error_escape);
}

static void posix()
{
    // the longest of all
    assert(found("a|ab", "abc", rc::extended) == "<ab>");
    assert(found("(a|ab)(c|bcd)(d*)", "abcd", rc::extended).substr(0, 6) ==
           "<abcd>");
    assert(found("a+b?", "aab", rc::extended) == "<aab>");
    assert(found("[]a]+", "b]a", rc::extended) == "<]a>");
    assert(found("[\\]+", "a\\\\", rc::extended) == "<\\\\>");
    assert(found("a\\{2\\}", "aaa", rc::basic) == "<aa>");
    assert(found("\\(a*\\)b\\1", "aabaac", rc::basic) == "<aabaa><aa>");
    assert(found("a+(b)", "a+(b)", rc::basic) == "<a+(b)>");
    assert(found("*a", "b*a", rc::basic) == "<*a>");
    assert(found("a$b^", "a$b^", rc::basic) == "<a$b^>");
    assert(found("^\\(ab*\\)*$", "abbab", rc::basic) == "<abbab><ab>");
    assert(found("foo\nbar", "a bar", rc::grep) == "<bar>");
    assert(found("fo+\nb|c", "xfoo", rc::egrep) == "<foo>");
    assert(found("\\101\\/[\\n]", "A/\n", rc::awk) == "<A/\n>");
    assert(error_of("a{1", rc::extended) == rc::error_brace);
    assert(error_of("a|*", rc::extended) == rc::error_badrepeat);
    assert(error_of("\\(a", rc::basic) == rc::error_paren);
    assert(error_of("\\1", rc::basic) == rc::error_backref);
}

static void flags()
{
    assert(found("^a", "a", rc::ECMAScript, rc::match_not_bol) == "none");
    assert(found("a$", "a", rc::ECMAScript, rc::match_not_eol) == "none");
    assert(found("\\ba", "a", rc::ECMAScript, rc::match_not_bow) == "none");
    assert(found("a\\b", "a", rc::ECMAScript, rc::match_not_eow) == "none");
    assert(found("a*", "ba", rc::ECMAScript, rc::match_not_null) == "<a>");
    assert(found("a", "ba", rc::ECMAScript, rc::match_continuous) == "none");
    const char *const text = "ab";
    const regex b("\\bb"), c("^b");
    assert(std::regex_search(text + 1, b));
    assert(!std::regex_search(text + 1, b, rc::match_prev_avail));
    assert(!std::regex_search(text + 1, c, rc::match_prev_avail));
}

static void algorithms()
{
    const regex get("Get|GetValue");
    cmatch m;
    assert(std::regex_search("GetValue", m, get) && m[0] == "Get");
    assert(std::regex_match("GetValue", m, get) && m[0] == "GetValue");
    assert(std::regex_search("GetValues", m, get) && m[0] == "Get");
    assert(!std::regex_match("GetValues", m, get) && m.empty() && m.ready());

    const string s = "key = value;";
    smatch n;
    assert(std::regex_search(s, n, regex("(\\w+) = (\\w+)(x)?")));
    assert(n.size() == 4 && n[1] == "key" && n[2].str() == string("value"));
    assert(!n[3].matched && n[3].first == s.end() && n.length(3) == 0);
    assert(n.position(2) == 6 && n.length(2) == 5 && n.str(1) == "key");
    assert(n.prefix().str().empty() && n.suffix() == ";" && !n[7].matched);
    assert(n.format("$2=$1 [$&] $$ $' $02") ==
           "value=key [key = value] $ ; value");
    assert(n.format("\\2-&-\\&", rc::format_sed) == "value-key = value-&");
    assert(n[1] < n[2] && n[1] != n[2] && n[1] < string("kez") && "a" < n[1]);
    smatch k = n;
    assert(k == n);
    smatch l;
    l.swap(k);
    assert(l == n && k != n && !k.ready());
    std::ostringstream o;
    o << n[2];
    assert(o.str() == "value");

    // iterators that are no pointers
    const std::list<char> list(s.begin(), s.end());
    std::match_results<std::list<char>::const_iterator> q;
    assert(std::regex_search(list.begin(), list.end(), q, regex("v.l")));
    assert(q.str() == "val" && q.position() == 6);

    const regex vowel("[aeiou]");
    assert(std::regex_replace("hello world", vowel, "<$&>") ==
           "h<e>ll<o> w<o>rld");
    assert(std::regex_replace(string("hello"), vowel, string("")) == "hll");
    assert(std::regex_replace("hello", vowel, "*", rc::format_first_only) ==
           "h*llo");
    assert(std::regex_replace("hello", vowel, "*", rc::format_no_copy) == "**");
    assert(std::regex_replace("abc", regex("x*"), "-") == "-a-b-c-");
    assert(std::regex_replace("abc", regex("z"), "-") == "abc");
}

static void iterators()
{
    const string s = "one two  three";
    const regex word("(\\w)\\w*");
    string all;
    for (std::sregex_iterator i(s.begin(), s.end(), word), e; i != e; ++i)
        all += std::to_string(i->position()) + i->str(1) + i->prefix().str() +
               ",";
    assert(all == "0o,4t ,9t  ,");

    const regex space(" ");
    string fields;
    for (std::sregex_token_iterator i(s.begin(), s.end(), space, -1), e; i != e;
         i++)
        fields += i->str() + ",";
    assert(fields == "one,two,,three,");
    fields.clear();
    const int both[] = {1, 0};
    for (std::sregex_token_iterator i(s.begin(), s.end(), word, both), e;
         i != e; ++i)
        fields += i->str() + ",";
    assert(fields == "o,one,t,two,t,three,");
    const regex none("x");
    std::sregex_token_iterator i(s.begin(), s.end(), none, {-1, 0}), e;
    assert(i != e && *i == s && ++i == e);
    const regex blank("");
    int n = 0;
    for (std::cregex_iterator j("ab", "ab" + 2, blank), z; j != z && n < 9; ++j)
        ++n;
    assert(n == 3 || n == 9); // (two literals may have two places)
}

struct Upper : std::regex_traits<char> {
    char translate_nocase(char c) const
    {
        return c == '0' ? 'O' : c;
    }
};

static void expressions()
{
    regex a("a(b)"), b = a, c(std::move(a));
    assert(b.mark_count() == 1 && std::regex_match("ab", c) &&
           b.flags() == rc::ECMAScript);
    b = "x+";
    assert(std::regex_match("xxx", b) && b.mark_count() == 0);
    swap(b, c);
    assert(std::regex_match("ab", b) && std::regex_match("x", c));
    try {
        b.assign("(");
        assert(false);
    } catch (const std::regex_error &) {
    }
    assert(!std::regex_search("a", regex()));
    const string e = "a.c";
    assert(std::regex_match("abc", regex(e.begin(), e.end())));
    const std::basic_regex<char, Upper> zero("O+", rc::icase);
    assert(std::regex_match("0O0", zero));

    const std::wregex w(L"(\u00e5|\\w)+\\s");
    std::wcmatch m;
    assert(std::regex_search(L"- \u00e5b c", m, w) && m[0] == L"\u00e5b ");

    // a long text does not end the program's stack
    const string many(200000, 'a');
    assert(std::regex_match(many, regex("(a|b)*")));
    assert(std::regex_match(many, regex("(?:a*)*")));
}

int main()
{
    ecmascript();
    posix();
    flags();
    algorithms();
    iterators();
    expressions();
}
