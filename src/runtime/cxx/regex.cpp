// <regex>: expressions become programs of a machine that tries one way after the other.
//
// The machine keeps its own stack, in memory from the heap, so a long text does not end the program's.
#include <locale>
#include <memory>
#include <regex>

namespace std
{
inline namespace __v1
{

using namespace regex_constants;

static const char *text_of(error_type c)
{
    switch (c) {
    case error_collate:
        return "regex: no such collating element";
    case error_ctype:
        return "regex: no such class of characters";
    case error_escape:
        return "regex: a wrong escape";
    case error_backref:
        return "regex: a back reference to an expression that is not there";
    case error_brack:
        return "regex: [ and ] do not match";
    case error_paren:
        return "regex: ( and ) do not match";
    case error_brace:
        return "regex: { and } do not match";
    case error_badbrace:
        return "regex: a wrong count in { }";
    case error_range:
        return "regex: a range of characters that ends before it begins";
    case error_badrepeat:
        return "regex: nothing in front of a repetition";
    case error_space:
        return "regex: too large an expression";
    case error_complexity:
        return "regex: the match takes too long";
    case error_stack:
        return "regex: the match takes too much memory";
    }
    return "regex: an error";
}
regex_error::regex_error(error_type c) : runtime_error(text_of(c)), __c(c)
{
}
regex_error::~regex_error() noexcept = default;

// ---- regex_traits ----

static constexpr unsigned underscore = 1u << 16;

template <class Ch> Ch regex_traits<Ch>::translate_nocase(Ch c) const
{
    return use_facet<ctype<Ch>>(__l).tolower(c);
}
template <class Ch>
bool regex_traits<Ch>::isctype(Ch c, char_class_type f) const
{
    return use_facet<ctype<Ch>>(__l).is(static_cast<ctype_base::mask>(f), c) ||
           (f & underscore && c == Ch('_'));
}
template <class Ch> int regex_traits<Ch>::value(Ch c, int radix) const
{
    int v = -1;
    if (c >= Ch('0') && c <= Ch('9'))
        v = static_cast<int>(c - Ch('0'));
    else if (c >= Ch('a') && c <= Ch('f'))
        v = static_cast<int>(c - Ch('a')) + 10;
    else if (c >= Ch('A') && c <= Ch('F'))
        v = static_cast<int>(c - Ch('A')) + 10;
    return v < radix ? v : -1;
}
template <class Ch> locale regex_traits<Ch>::imbue(locale l)
{
    const locale old = __l;
    __l = l;
    return old;
}
template <class Ch>
basic_string<Ch> regex_traits<Ch>::__transformed(const string_type &s) const
{
    return use_facet<std::collate<Ch>>(__l).transform(s.data(),
                                                      s.data() + s.size());
}
// (the first weight of a key is the letter without its case, as far as we know it)
template <class Ch>
basic_string<Ch> regex_traits<Ch>::__primary(const string_type &s) const
{
    string_type lower = s;
    use_facet<ctype<Ch>>(__l).tolower(lower.data(),
                                      lower.data() + lower.size());
    return __transformed(lower);
}
// the names of the POSIX locale's characters, from NUL on
static const char *const names[] = {"NUL",
                                    "SOH",
                                    "STX",
                                    "ETX",
                                    "EOT",
                                    "ENQ",
                                    "ACK",
                                    "alert",
                                    "backspace",
                                    "tab",
                                    "newline",
                                    "vertical-tab",
                                    "form-feed",
                                    "carriage-return",
                                    "SO",
                                    "SI",
                                    "DLE",
                                    "DC1",
                                    "DC2",
                                    "DC3",
                                    "DC4",
                                    "NAK",
                                    "SYN",
                                    "ETB",
                                    "CAN",
                                    "EM",
                                    "SUB",
                                    "ESC",
                                    "IS4",
                                    "IS3",
                                    "IS2",
                                    "IS1",
                                    "space",
                                    "exclamation-mark",
                                    "quotation-mark",
                                    "number-sign",
                                    "dollar-sign",
                                    "percent-sign",
                                    "ampersand",
                                    "apostrophe",
                                    "left-parenthesis",
                                    "right-parenthesis",
                                    "asterisk",
                                    "plus-sign",
                                    "comma",
                                    "hyphen",
                                    "period",
                                    "slash",
                                    "zero",
                                    "one",
                                    "two",
                                    "three",
                                    "four",
                                    "five",
                                    "six",
                                    "seven",
                                    "eight",
                                    "nine",
                                    "colon",
                                    "semicolon",
                                    "less-than-sign",
                                    "equals-sign",
                                    "greater-than-sign",
                                    "question-mark",
                                    "commercial-at"};
static const struct {
    const char *name;
    char value;
} more_names[] = {{"left-square-bracket", '['},
                  {"backslash", '\\'},
                  {"reverse-solidus", '\\'},
                  {"right-square-bracket", ']'},
                  {"circumflex", '^'},
                  {"circumflex-accent", '^'},
                  {"underscore", '_'},
                  {"low-line", '_'},
                  {"grave-accent", '`'},
                  {"left-brace", '{'},
                  {"left-curly-bracket", '{'},
                  {"vertical-line", '|'},
                  {"right-brace", '}'},
                  {"right-curly-bracket", '}'},
                  {"tilde", '~'},
                  {"DEL", '\177'},
                  {"hyphen-minus", '-'},
                  {"full-stop", '.'},
                  {"solidus", '/'}};
template <class Ch>
static bool is_named(const basic_string<Ch> &s, const char *name)
{
    size_t i = 0;
    for (; i != s.size() && name[i]; ++i)
        if (s[i] != Ch(name[i]))
            return false;
    return i == s.size() && !name[i];
}
template <class Ch>
basic_string<Ch>
regex_traits<Ch>::__collating_element(const string_type &s) const
{
    if (s.size() == 1)
        return s;
    for (size_t i = 0; i != size(names); ++i)
        if (is_named(s, names[i]))
            return string_type(1, Ch(i));
    for (const auto &m : more_names)
        if (is_named(s, m.name))
            return string_type(1, Ch(m.value));
    return string_type();
}
static const struct {
    const char *name;
    unsigned mask;
} classes[] = {
    {"alnum", ctype_base::alnum},  {"alpha", ctype_base::alpha},
    {"blank", ctype_base::blank},  {"cntrl", ctype_base::cntrl},
    {"d", ctype_base::digit},      {"digit", ctype_base::digit},
    {"graph", ctype_base::graph},  {"lower", ctype_base::lower},
    {"print", ctype_base::print},  {"punct", ctype_base::punct},
    {"s", ctype_base::space},      {"space", ctype_base::space},
    {"upper", ctype_base::upper},  {"w", ctype_base::alnum | underscore},
    {"xdigit", ctype_base::xdigit}};
template <class Ch>
unsigned regex_traits<Ch>::__class_named(string_type s, bool icase) const
{
    use_facet<ctype<Ch>>(__l).tolower(s.data(), s.data() + s.size());
    for (const auto &c : classes)
        if (is_named(s, c.name))
            return icase && (c.mask == ctype_base::lower ||
                             c.mask == ctype_base::upper)
                       ? static_cast<unsigned>(ctype_base::alpha)
                       : c.mask;
    return 0;
}
template struct regex_traits<char>;
template struct regex_traits<wchar_t>;

__regex_rules<char> *__make_rules(const char *, const regex_traits<char> &t)
{
    return new __rules_of<char, regex_traits<char>>(t);
}
__regex_rules<wchar_t> *__make_rules(const wchar_t *,
                                     const regex_traits<wchar_t> &t)
{
    return new __rules_of<wchar_t, regex_traits<wchar_t>>(t);
}

// ---- programs ----

namespace
{
enum class Op : unsigned char {
    One,    // the character x
    Any,    // all but the end of a line
    Set,    // one of set x
    Back,   // what expression x matched
    Begin,  // of a line
    End,    // of a line
    Word,   // a boundary of words; x: none
    Open,   // expression x begins here
    Close,  // ... and ends
    Split,  // goes on at once, and at +x if that fails
    Jump,   // to +x
    Look,   // what follows up to +x matches from here; y: does not
    Repeat, // the one-character instruction behind it, as loop x says
    Enter,  // loop x begins, and its test follows
    Test,  // of loop x: the next round begins behind it, or the loop ends at +y
    Round, // of loop x is over; the test is at +y
    Found
};
struct Instruction {
    Op op;
    int x = 0;
    int y = 0;
};
constexpr int endless = -1;
struct Loop {
    int least;
    int most;
    bool is_greedy;
    unsigned
        first_mark; // those in the loop forget what they matched with each round
    unsigned last_mark;
    unsigned at; // its two registers: rounds begun, and where this one did
};
template <class Ch> struct Range {
    Ch first, last;
    basic_string<Ch> first_key, last_key; // with `collate`
};
template <class Ch> struct Set {
    vector<Range<Ch>> ranges; // and single characters
    vector<unsigned> classes;
    vector<unsigned> others; // all that is not in this class
    vector<basic_string<Ch>> equals;
    bool is_negated = false;
    unsigned bits[8] = {}; // of char: the whole answer
};
} // namespace

template <class Ch> struct __regex_program {
    unsigned owners = 1;
    unsigned marks = 0;
    unsigned registers = 0;
    syntax_option_type flags;
    unique_ptr<__regex_rules<Ch>> rules;
    locale place;
    const ctype<Ch> *letters;
    unsigned word = 0;
    vector<Instruction> code;
    vector<Set<Ch>> sets;
    vector<Loop> loops;
    bool takes_longest = false;
    Ch folded[sizeof(Ch) == 1 ? 256 : 1];

    bool is(unsigned f) const
    {
        return flags & f;
    }
    Ch same(Ch c) const
    {
        if (!is(icase | regex_constants::collate))
            return c;
        if constexpr (sizeof(Ch) == 1)
            return folded[static_cast<unsigned char>(c)];
        else
            return rules->__same(c, is(icase));
    }
    bool is_word(Ch c) const
    {
        return rules->__is(c, word);
    }
    // whether the character is one of the set's, by all its rules
    bool is_member(const Set<Ch> &s, Ch c) const
    {
        for (const auto &r : s.ranges) {
            if (is(regex_constants::collate)) {
                const basic_string<Ch> k =
                    rules->__key(basic_string<Ch>(1, same(c)));
                if (!(k < r.first_key) && !(r.last_key < k))
                    return true;
                continue;
            }
            if (!(c < r.first) && !(r.last < c))
                return true;
            if (is(icase)) {
                const Ch l = letters->tolower(c), u = letters->toupper(c);
                if ((!(l < r.first) && !(r.last < l)) ||
                    (!(u < r.first) && !(r.last < u)))
                    return true;
            }
        }
        for (const unsigned k : s.classes)
            if (rules->__is(c, k))
                return true;
        for (const unsigned k : s.others)
            if (!rules->__is(c, k))
                return true;
        for (const auto &e : s.equals)
            if (rules->__primary(basic_string<Ch>(1, same(c))) == e)
                return true;
        return false;
    }
    bool is_in(const Set<Ch> &s, Ch c) const
    {
        if constexpr (sizeof(Ch) == 1) {
            const auto u = static_cast<unsigned char>(c);
            return s.bits[u / 32] >> u % 32 & 1;
        } else {
            return is_member(s, c) != s.is_negated;
        }
    }
};

static bool ends_line(char c)
{
    return c == '\n' || c == '\r';
}
static bool ends_line(wchar_t c)
{
    return c == L'\n' || c == L'\r' || c == 0x2028 || c == 0x2029;
}

// ---- from an expression to its program ----

namespace
{
template <class Ch> class Parser
{
    using Str = basic_string<Ch>;
    __regex_program<Ch> &p;
    const Ch *at;
    const Ch *end;
    unsigned marks = 0;
    int depth = 0; // of parentheses that are open
    int nested = 0;
    vector<bool> is_closed{true}; // of the marked expressions
    vector<unsigned>
        references; // ECMAScript's, which may be to a later expression

    bool is_ecma() const
    {
        return !p.is(basic | extended | awk | grep | egrep);
    }
    bool is_basic() const
    {
        return p.is(basic | grep);
    }
    bool has_lines() const
    {
        return p.is(grep | egrep);
    }
    [[noreturn]] static void fail(error_type c)
    {
        throw regex_error(c);
    }
    bool sees(char c) const
    {
        return at != end && *at == Ch(c);
    }
    bool sees(char c, char d) const
    {
        return end - at >= 2 && at[0] == Ch(c) && at[1] == Ch(d);
    }
    bool takes(char c)
    {
        if (!sees(c))
            return false;
        ++at;
        return true;
    }
    bool takes(char c, char d)
    {
        if (!sees(c, d))
            return false;
        at += 2;
        return true;
    }
    int size() const
    {
        return static_cast<int>(p.code.size());
    }
    void add(Op op, int x = 0, int y = 0)
    {
        if (p.code.size() > 10000000)
            fail(error_space);
        p.code.push_back({op, x, y});
    }
    // in front of what begins there: the jumps within that are from place to place
    void insert(int where, Instruction i)
    {
        p.code.insert(p.code.begin() + where, i);
    }
    void add_character(Ch c)
    {
        add(Op::One, static_cast<int>(p.same(c)));
    }

    // ---- sets ----

    void add_range(Set<Ch> &s, Ch a, Ch b)
    {
        Range<Ch> r = {a, b, {}, {}};
        if (p.is(regex_constants::collate)) {
            r.first_key = p.rules->__key(Str(1, p.same(a)));
            r.last_key = p.rules->__key(Str(1, p.same(b)));
            if (r.last_key < r.first_key)
                fail(error_range);
        } else if (b < a) {
            fail(error_range);
        }
        s.ranges.push_back(static_cast<Range<Ch> &&>(r));
    }
    unsigned class_of(const Str &name)
    {
        const unsigned c = p.rules->__class(name, p.is(icase));
        if (!c)
            fail(error_ctype);
        return c;
    }
    void add_set(Set<Ch> &&s)
    {
        if constexpr (sizeof(Ch) == 1)
            for (unsigned c = 0; c != 256; ++c)
                if (p.is_member(s, static_cast<Ch>(c)) != s.is_negated)
                    s.bits[c / 32] |= 1u << c % 32;
        p.sets.push_back(static_cast<Set<Ch> &&>(s));
        add(Op::Set, static_cast<int>(p.sets.size()) - 1);
    }
    // \d and its like, whose upper case is the contrary
    bool takes_class_escape(Set<Ch> &s)
    {
        if (at == end)
            return false;
        for (const char c : {'d', 's', 'w'})
            if (*at == Ch(c) || *at == Ch(c - 'a' + 'A')) {
                (*at == Ch(c) ? s.classes : s.others)
                    .push_back(class_of(Str(1, Ch(c))));
                ++at;
                return true;
            }
        return false;
    }
    // behind "[:", "[=" or "[."
    Str name_until(char c)
    {
        const Ch *const from = at;
        while (!sees(c, ']')) {
            if (at == end)
                fail(error_brack);
            ++at;
        }
        const Str name(from, at);
        at += 2;
        return name;
    }
    // one element of a set that is a character; false: it was more than that, and is in the set
    bool element(Set<Ch> &s, Ch &c)
    {
        if (at == end)
            fail(error_brack);
        if (takes('[', ':')) {
            s.classes.push_back(class_of(name_until(':')));
            return false;
        }
        if (takes('[', '=')) {
            const Str e = p.rules->__element(name_until('='));
            if (e.empty())
                fail(error_collate);
            const Str k =
                p.rules->__primary(e.size() == 1 ? Str(1, p.same(e[0])) : e);
            if (k.empty())
                add_range(s, e[0], e[0]);
            else
                s.equals.push_back(k);
            return false;
        }
        if (takes('[', '.')) {
            const Str e = p.rules->__element(name_until('.'));
            if (e.size() != 1)
                fail(error_collate);
            c = e[0];
            return true;
        }
        if (*at == Ch('\\') && (is_ecma() || p.is(awk))) {
            ++at;
            if (is_ecma()) {
                if (takes_class_escape(s))
                    return false;
                if (takes('b')) {
                    c = Ch('\b');
                    return true;
                }
                if (takes('-')) {
                    c = Ch('-');
                    return true;
                }
            }
            c = escaped_character();
            return true;
        }
        c = *at++;
        return true;
    }
    void set()
    {
        Set<Ch> s;
        s.is_negated = takes('^');
        // (POSIX: a ] in front is one of the characters)
        bool is_first = !is_ecma();
        for (;; is_first = false) {
            if (at == end)
                fail(error_brack);
            if (!is_first && takes(']'))
                break;
            Ch a;
            const bool is_one = element(s, a);
            if (!sees('-') || sees('-', ']')) {
                if (is_one)
                    add_range(s, a, a);
                continue;
            }
            ++at;
            Ch b;
            const bool is_other = element(s, b);
            if (is_one && is_other) {
                add_range(s, a, b);
                continue;
            }
            // (a class is no end of a range, so the - is a character)
            if (!is_ecma())
                fail(error_range);
            if (is_one)
                add_range(s, a, a);
            add_range(s, Ch('-'), Ch('-'));
            if (is_other)
                add_range(s, b, b);
        }
        add_set(static_cast<Set<Ch> &&>(s));
    }

    // ---- escapes ----

    Ch number_of(int digits)
    {
        unsigned v = 0;
        for (; digits; --digits) {
            const int d = at == end ? -1 : p.rules->__value(*at, 16);
            if (d < 0)
                fail(error_escape);
            v = v * 16 + static_cast<unsigned>(d);
            ++at;
        }
        if (sizeof(Ch) == 1 && v > 255)
            fail(error_escape);
        return static_cast<Ch>(v);
    }
    // behind a \ that no class or reference follows
    Ch escaped_character()
    {
        if (at == end)
            fail(error_escape);
        const Ch c = *at++;
        static constexpr char from[] = "fnrtvab\"/";
        static constexpr char to[] = "\f\n\r\t\v\a\b\"/";
        // (a and b and those behind are awk's)
        for (int i = 0; i != (p.is(awk) ? 9 : 5); ++i)
            if (c == Ch(from[i]))
                return Ch(to[i]);
        if (p.is(awk)) {
            int v = p.rules->__value(c, 8);
            if (v < 0)
                return c;
            for (int i = 0; i != 2 && at != end; ++i) {
                const int d = p.rules->__value(*at, 8);
                if (d < 0)
                    break;
                v = v * 8 + d;
                ++at;
            }
            return static_cast<Ch>(v);
        }
        if (c == Ch('0'))
            return Ch(0);
        if (c == Ch('x'))
            return number_of(2);
        if (c == Ch('u'))
            return number_of(4);
        if (c == Ch('c')) {
            if (at == end || !((*at >= Ch('a') && *at <= Ch('z')) ||
                               (*at >= Ch('A') && *at <= Ch('Z'))))
                fail(error_escape);
            return static_cast<Ch>(*at++ % 32);
        }
        if (p.letters->is(ctype_base::alnum, c) || c == Ch('_'))
            fail(error_escape);
        return c;
    }
    void reference(unsigned n)
    {
        references.push_back(n);
        add(Op::Back, static_cast<int>(n));
    }
    void escape_of_ecma()
    {
        Set<Ch> s;
        if (takes_class_escape(s)) {
            add_set(static_cast<Set<Ch> &&>(s));
            return;
        }
        int d = at == end || *at == Ch('0') ? -1 : p.rules->__value(*at, 10);
        if (d < 0) {
            add_character(escaped_character());
            return;
        }
        int n = 0;
        for (; d >= 0; d = at == end ? -1 : p.rules->__value(*at, 10)) {
            n = n * 10 + d;
            if (n > 100000)
                fail(error_backref);
            ++at;
        }
        reference(static_cast<unsigned>(n));
    }
    void escape_of_posix()
    {
        if (p.is(awk)) {
            add_character(escaped_character());
            return;
        }
        if (at == end)
            fail(error_escape);
        const Ch c = *at;
        if (is_basic())
            if (const int d = p.rules->__value(c, 10); d > 0) {
                const auto n = static_cast<unsigned>(d);
                if (n >= is_closed.size() || !is_closed[n])
                    fail(error_backref);
                ++at;
                add(Op::Back, d);
                return;
            }
        static constexpr char special[] = ".[]\\*^$+?(){}|/-";
        for (const char s : special)
            if (s && c == Ch(s)) {
                ++at;
                add_character(c);
                return;
            }
        fail(error_escape);
    }

    // ---- repetitions ----

    int count()
    {
        int n = -1;
        for (int d; at != end && (d = p.rules->__value(*at, 10)) >= 0; ++at) {
            n = (n < 0 ? 0 : n) * 10 + d;
            if (n > 100000)
                fail(error_badbrace);
        }
        return n;
    }
    bool takes_repetition(int &least, int &most)
    {
        most = endless;
        if (takes('*')) {
            least = 0;
            return true;
        }
        if (!is_basic()) {
            if (takes('+')) {
                least = 1;
                return true;
            }
            if (takes('?')) {
                least = 0;
                most = 1;
                return true;
            }
        }
        if (is_basic() ? !takes('\\', '{') : !takes('{'))
            return false;
        least = most = count();
        if (least < 0)
            fail(error_badbrace);
        if (takes(','))
            most = count();
        if (at == end)
            fail(error_brace);
        if (is_basic() ? !takes('\\', '}') : !takes('}'))
            fail(error_badbrace);
        if (most != endless && most < least)
            fail(error_badbrace);
        return true;
    }
    void repetitions(int from, unsigned marks_before)
    {
        int least, most;
        while (takes_repetition(least, most)) {
            const bool is_greedy = !(is_ecma() && takes('?'));
            const Op op = p.code[static_cast<size_t>(from)].op;
            Loop l = {least, most, is_greedy, marks_before + 1, marks, 0};
            const int n = static_cast<int>(p.loops.size());
            if (size() == from + 1 &&
                (op == Op::One || op == Op::Any || op == Op::Set)) {
                insert(from, {Op::Repeat, n});
            } else {
                l.at = p.registers;
                p.registers += 2;
                // Enter, Test, what is repeated, Round
                const int body = size() - from;
                insert(from, {Op::Test, n, body + 2});
                insert(from, {Op::Enter, n});
                add(Op::Round, n, -(body + 1));
            }
            p.loops.push_back(l);
            // (ECMAScript has one for each; POSIX's others are as good as in parentheses)
            if (is_ecma()) {
                if (takes_repetition(least, most))
                    fail(error_badrepeat);
                return;
            }
        }
    }

    // ---- expressions ----

    // behind the parenthesis that opens; which closes is the grammar's
    void group(bool is_marked)
    {
        if (++nested > 2000)
            fail(error_stack);
        ++depth;
        const unsigned n = is_marked ? ++marks : 0;
        if (is_marked) {
            is_closed.push_back(false);
            add(Op::Open, static_cast<int>(n));
        }
        alternatives();
        if (is_basic() ? !takes('\\', ')') : !takes(')'))
            fail(error_paren);
        if (is_marked) {
            is_closed[n] = true;
            add(Op::Close, static_cast<int>(n));
        }
        --depth;
        --nested;
    }
    void term_of_ecma()
    {
        const int from = size();
        const unsigned before = marks;
        if (takes('^')) {
            add(Op::Begin);
            return;
        }
        if (takes('$')) {
            add(Op::End);
            return;
        }
        if (takes('\\', 'b')) {
            add(Op::Word, 0);
            return;
        }
        if (takes('\\', 'B')) {
            add(Op::Word, 1);
            return;
        }
        if (takes('(')) {
            if (sees('?', '=') || sees('?', '!')) {
                const bool is_not = at[1] == Ch('!');
                at += 2;
                group(false);
                add(Op::Found);
                insert(from, {Op::Look, size() - from + 1, is_not});
                return;
            }
            group(!takes('?', ':') && !p.is(nosubs));
        } else if (takes('.')) {
            add(Op::Any);
        } else if (takes('[')) {
            set();
        } else if (takes('\\')) {
            escape_of_ecma();
        } else if (sees('*') || sees('+') || sees('?') || sees('{')) {
            fail(error_badrepeat);
        } else {
            add_character(*at++);
        }
        // (an empty group repeats to nothing)
        if (size() == from)
            add(Op::Jump, 1);
        repetitions(from, before);
    }
    void term_of_posix(bool is_first)
    {
        const int from = size();
        const unsigned before = marks;
        if (is_basic()) {
            if (is_first && takes('^')) {
                add(Op::Begin);
                // (a * behind it is a character)
                if (takes('*'))
                    add_character(Ch('*'));
                return;
            }
            if (sees('$')) {
                ++at;
                if (at == end || sees('\\', ')') || (has_lines() && sees('\n')))
                    add(Op::End);
                else {
                    add_character(Ch('$'));
                    repetitions(from, before);
                }
                return;
            }
            if (takes('\\', '('))
                group(!p.is(nosubs));
            else if (sees('\\', '{') || (sees('*') && !is_first))
                fail(error_badrepeat);
            else if (takes('.'))
                add(Op::Any);
            else if (takes('['))
                set();
            else if (takes('\\'))
                escape_of_posix();
            else
                add_character(*at++);
        } else {
            if (takes('^')) {
                add(Op::Begin);
                return;
            }
            if (takes('$')) {
                add(Op::End);
                return;
            }
            if (takes('('))
                group(!p.is(nosubs));
            else if (takes('.'))
                add(Op::Any);
            else if (takes('['))
                set();
            else if (takes('\\'))
                escape_of_posix();
            else if (sees('*') || sees('+') || sees('?') || sees('{'))
                fail(error_badrepeat);
            else
                add_character(*at++);
        }
        if (size() == from)
            add(Op::Jump, 1);
        repetitions(from, before);
    }
    bool is_at_end() const
    {
        if (at == end)
            return true;
        if (is_basic() ? sees('\\', ')') : sees(')')) {
            // (ECMAScript and POSIX leave no ) alone)
            if (!depth)
                fail(error_paren);
            return true;
        }
        return (!is_basic() && sees('|')) || (has_lines() && sees('\n'));
    }
    void alternatives()
    {
        const int from = size();
        vector<int> jumps; // from the end of each to the end of all
        int last = from;
        for (;;) {
            for (bool is_first = true; !is_at_end(); is_first = false)
                if (is_ecma())
                    term_of_ecma();
                else
                    term_of_posix(is_first);
            if (at == end ||
                !((!is_basic() && takes('|')) || (has_lines() && takes('\n'))))
                break;
            insert(last, {Op::Split, size() - last + 2});
            jumps.push_back(size());
            add(Op::Jump);
            last = size();
        }
        for (const int j : jumps)
            p.code[static_cast<size_t>(j)].x = size() - j;
    }

  public:
    Parser(__regex_program<Ch> &program, const Ch *first, const Ch *last)
        : p(program), at(first), end(last)
    {
    }
    void parse()
    {
        alternatives();
        if (at != end)
            fail(error_paren);
        for (const unsigned n : references)
            if (n > marks)
                fail(error_backref);
        add(Op::Found);
        p.marks = marks;
    }
};
} // namespace

template <class Ch>
__regex_program<Ch> *__regex_compile(__regex_rules<Ch> *rules, const Ch *first,
                                     const Ch *last, syntax_option_type flags)
{
    unique_ptr<__regex_rules<Ch>> own(rules);
    unique_ptr<__regex_program<Ch>> p(new __regex_program<Ch>);
    p->flags = flags;
    p->rules = static_cast<unique_ptr<__regex_rules<Ch>> &&>(own);
    p->place = p->rules->__loc();
    p->letters = &use_facet<ctype<Ch>>(p->place);
    p->word = p->rules->__class(basic_string<Ch>(1, Ch('w')), false);
    p->takes_longest = flags & (basic | extended | awk | grep | egrep);
    if constexpr (sizeof(Ch) == 1)
        for (unsigned c = 0; c != 256; ++c)
            p->folded[c] = p->rules->__same(static_cast<Ch>(c), flags & icase);
    Parser<Ch>(*p, first, last).parse();
    return p.release();
}
template <class Ch> void __regex_share(__regex_program<Ch> *p) noexcept
{
    __atomic_fetch_add(&p->owners, 1, __ATOMIC_RELAXED);
}
template <class Ch> void __regex_release(__regex_program<Ch> *p) noexcept
{
    if (__atomic_fetch_sub(&p->owners, 1, __ATOMIC_ACQ_REL) == 1)
        delete p;
}
template <class Ch>
unsigned __regex_marks(const __regex_program<Ch> *p) noexcept
{
    return p->marks;
}

// ---- the machine ----

namespace
{
template <class Ch> class Machine
{
    enum class Kind : unsigned char {
        Register, // gets its value back
        Way,      // to go on at pc from `at`
        Fewer,    // characters of a repetition, down to `limit`
        More      // characters of one that takes few, `left` at most
    };
    struct Frame {
        Kind kind;
        int pc;
        ptrdiff_t at; // of a register: its value
        ptrdiff_t limit;
    };
    const __regex_program<Ch> &p;
    const Instruction *const code;
    const Ch *const text;
    const ptrdiff_t size;
    const Ch *const before;
    const match_flag_type flags;
    const bool whole;
    vector<Frame> stack;
    // where each marked expression begins and ends, where each that is open began, and the loops' own
    vector<ptrdiff_t> values;
    vector<ptrdiff_t> best;
    ptrdiff_t start = 0;

    size_t open_of(int mark) const
    {
        return 2 * (p.marks + 1) + static_cast<size_t>(mark);
    }
    void put(size_t i, ptrdiff_t v)
    {
        if (values[i] == v)
            return;
        stack.push_back({Kind::Register, static_cast<int>(i), values[i], 0});
        values[i] = v;
    }
    bool is_one(const Instruction &i, Ch c) const
    {
        switch (i.op) {
        case Op::One:
            return p.same(c) == static_cast<Ch>(i.x);
        case Op::Any:
            return p.takes_longest ? c != Ch(0) : !ends_line(c);
        default:
            return p.is_in(p.sets[static_cast<size_t>(i.x)], c);
        }
    }
    bool is_begin(ptrdiff_t at) const
    {
        const bool lines = p.is(multiline) && !p.takes_longest;
        if (at)
            return lines && ends_line(text[at - 1]);
        if (before)
            return lines && ends_line(*before);
        return !(flags & match_not_bol);
    }
    bool is_end(ptrdiff_t at) const
    {
        if (at == size)
            return !(flags & match_not_eol);
        return p.is(multiline) && !p.takes_longest && ends_line(text[at]);
    }
    bool is_boundary(ptrdiff_t at) const
    {
        if (!at && !before && flags & match_not_bow)
            return false;
        if (at == size && flags & match_not_eow)
            return false;
        const bool l =
            at ? p.is_word(text[at - 1]) : before && p.is_word(*before);
        return l != (at != size && p.is_word(text[at]));
    }
    // how many more characters, up to `most`, the instruction takes
    ptrdiff_t run_of(const Instruction &i, ptrdiff_t at, ptrdiff_t most) const
    {
        const ptrdiff_t end =
            most == endless || most > size - at ? size : at + most;
        const ptrdiff_t from = at;
        while (at != end && is_one(i, text[at]))
            ++at;
        return at - from;
    }
    // the end of a match that begins at `at`, or -1.  The registers are as it left them
    ptrdiff_t run(int pc, ptrdiff_t at, bool is_look)
    {
        const size_t floor = stack.size();
        ptrdiff_t longest = -1;
        for (;;) {
            const Instruction &i = code[pc];
            bool goes_on = true;
            switch (i.op) {
            case Op::One:
            case Op::Any:
            case Op::Set:
                goes_on = at != size && is_one(i, text[at]);
                ++at;
                ++pc;
                break;
            case Op::Back: {
                const auto m = static_cast<size_t>(i.x);
                const ptrdiff_t a = values[2 * m], b = values[2 * m + 1];
                ++pc;
                if (a < 0) {
                    // (ECMAScript: an expression that took no part is empty)
                    goes_on = !p.takes_longest;
                    break;
                }
                goes_on = b - a <= size - at;
                for (ptrdiff_t k = a; goes_on && k != b; ++k, ++at)
                    goes_on = p.same(text[k]) == p.same(text[at]);
                break;
            }
            case Op::Begin:
                goes_on = is_begin(at);
                ++pc;
                break;
            case Op::End:
                goes_on = is_end(at);
                ++pc;
                break;
            case Op::Word:
                goes_on = is_boundary(at) != static_cast<bool>(i.x);
                ++pc;
                break;
            case Op::Open:
                put(open_of(i.x), at);
                ++pc;
                break;
            case Op::Close: {
                const auto m = static_cast<size_t>(i.x);
                put(2 * m, values[open_of(i.x)]);
                put(2 * m + 1, at);
                ++pc;
                break;
            }
            case Op::Split:
                stack.push_back({Kind::Way, pc + i.x, at, 0});
                ++pc;
                break;
            case Op::Jump:
                pc += i.x;
                break;
            case Op::Look: {
                const size_t height = stack.size();
                const bool is_there = run(pc + 1, at, true) >= 0;
                // (what it tried is forgotten, but not what the expressions in it matched)
                if (i.y || !is_there)
                    undo(height);
                else
                    forget_ways(height);
                goes_on = is_there != static_cast<bool>(i.y);
                pc += i.x;
                break;
            }
            case Op::Repeat: {
                const Loop &l = p.loops[static_cast<size_t>(i.x)];
                const Instruction &one = code[pc + 1];
                if (l.is_greedy) {
                    const ptrdiff_t n = run_of(one, at, l.most);
                    goes_on = n >= l.least;
                    if (n > l.least)
                        stack.push_back(
                            {Kind::Fewer, pc + 2, at + n, at + l.least});
                    at += n;
                } else {
                    goes_on = run_of(one, at, l.least) == l.least;
                    at += l.least;
                    if (goes_on && l.most != l.least)
                        stack.push_back(
                            {Kind::More, pc, at,
                             l.most == endless ? endless : l.most - l.least});
                }
                pc += 2;
                break;
            }
            case Op::Enter: {
                const size_t r = loop_registers(i.x);
                put(r, 0);
                put(r + 1, -1);
                ++pc;
                break;
            }
            case Op::Test: {
                const Loop &l = p.loops[static_cast<size_t>(i.x)];
                const size_t r = loop_registers(i.x);
                const ptrdiff_t n = values[r];
                if (l.most != endless && n >= l.most) {
                    pc += i.y;
                    break;
                }
                if (n >= l.least) {
                    if (!l.is_greedy) {
                        // (-1 - pc: the round begins there, which takes more than a place)
                        stack.push_back({Kind::Way, -1 - pc, at, 0});
                        pc += i.y;
                        break;
                    }
                    stack.push_back({Kind::Way, pc + i.y, at, 0});
                }
                begin_round(l, r, at);
                ++pc;
                break;
            }
            case Op::Round: {
                const Loop &l = p.loops[static_cast<size_t>(i.x)];
                const size_t r = loop_registers(i.x);
                // a round that took nothing leads nowhere new
                if (values[r + 1] == at && values[r] > l.least) {
                    goes_on = p.takes_longest;
                    pc += 1;
                    break;
                }
                pc += i.y;
                break;
            }
            case Op::Found:
                if (is_look)
                    return at;
                if ((whole && at != size) ||
                    (flags & match_not_null && at == start)) {
                    goes_on = false;
                    break;
                }
                if (!p.takes_longest || at == size || flags & match_any) {
                    values[1] = at;
                    return at;
                }
                if (at > longest) {
                    longest = at;
                    values[1] = at;
                    best = values;
                }
                goes_on = false;
                break;
            }
            if (goes_on)
                continue;
            // back to the last place where there was another way
            for (;;) {
                if (stack.size() == floor) {
                    if (longest >= 0)
                        values = best;
                    return longest;
                }
                Frame &f = stack.back();
                if (f.kind == Kind::Register) {
                    values[static_cast<size_t>(f.pc)] = f.at;
                    stack.pop_back();
                    continue;
                }
                at = f.at;
                pc = f.pc;
                if (f.kind == Kind::Way) {
                    stack.pop_back();
                    if (pc < 0) {
                        pc = -1 - pc;
                        const Instruction &t = code[pc];
                        begin_round(p.loops[static_cast<size_t>(t.x)],
                                    loop_registers(t.x), at);
                        ++pc;
                    }
                    break;
                }
                if (f.kind == Kind::Fewer) {
                    f.at = --at;
                    if (at == f.limit)
                        stack.pop_back();
                    break;
                }
                if (at == size || !is_one(code[pc + 1], text[at])) {
                    stack.pop_back();
                    continue;
                }
                f.at = ++at;
                if (f.limit != endless && !--f.limit)
                    stack.pop_back();
                pc += 2;
                break;
            }
        }
    }
    size_t loop_registers(int loop) const
    {
        return 3 * (p.marks + 1) + p.loops[static_cast<size_t>(loop)].at;
    }
    void begin_round(const Loop &l, size_t r, ptrdiff_t at)
    {
        put(r, values[r] + 1);
        put(r + 1, at);
        if (!p.takes_longest)
            for (unsigned m = l.first_mark; m <= l.last_mark; ++m) {
                put(2 * m, -1);
                put(2 * m + 1, -1);
            }
    }
    void undo(size_t height)
    {
        while (stack.size() != height) {
            if (stack.back().kind == Kind::Register)
                values[static_cast<size_t>(stack.back().pc)] = stack.back().at;
            stack.pop_back();
        }
    }
    void forget_ways(size_t height)
    {
        size_t to = height;
        for (size_t k = height; k != stack.size(); ++k)
            if (stack[k].kind == Kind::Register)
                stack[to++] = stack[k];
        stack.resize(to);
    }

  public:
    Machine(const __regex_program<Ch> &program, const Ch *first, const Ch *last,
            const Ch *in_front, match_flag_type how, bool all)
        : p(program), code(program.code.data()), text(first),
          size(last - first), before(in_front), flags(how), whole(all)
    {
    }
    bool find(vector<ptrdiff_t> &at)
    {
        const size_t n = 3 * (p.marks + 1) + p.registers;
        const bool is_here = whole || flags & match_continuous;
        for (start = 0; start <= size; ++start) {
            // (a text has few places where the first character fits)
            if (!is_here && code[0].op == Op::One)
                while (start != size && !is_one(code[0], text[start]))
                    ++start;
            values.assign(n, -1);
            stack.clear();
            values[0] = start;
            if (run(0, start, false) >= 0) {
                values.resize(2 * (p.marks + 1));
                at = static_cast<vector<ptrdiff_t> &&>(values);
                return true;
            }
            if (is_here)
                return false;
        }
        return false;
    }
};
} // namespace

template <class Ch>
bool __regex_run(const __regex_program<Ch> *p, const Ch *first, const Ch *last,
                 const Ch *before, match_flag_type flags, bool whole,
                 vector<ptrdiff_t> &at)
{
    return Machine<Ch>(*p, first, last, before, flags, whole).find(at);
}

#define REGEX(Ch)                                                              \
    template __regex_program<Ch> *__regex_compile(                             \
        __regex_rules<Ch> *, const Ch *, const Ch *, syntax_option_type);      \
    template void __regex_share(__regex_program<Ch> *) noexcept;               \
    template void __regex_release(__regex_program<Ch> *) noexcept;             \
    template unsigned __regex_marks(const __regex_program<Ch> *) noexcept;     \
    template bool __regex_run(const __regex_program<Ch> *, const Ch *,         \
                              const Ch *, const Ch *, match_flag_type, bool,   \
                              vector<ptrdiff_t> &);
REGEX(char)
REGEX(wchar_t)

} // namespace __v1
} // namespace std
