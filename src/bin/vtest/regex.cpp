#include "regex.h"
#include <array>
#include "suite.h"
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

enum class Kind { Class, Begin, End, Group, Boundary, Look, Reference };

struct Sequence;

struct Atom {
    Kind kind = Kind::Class;
    std::array<bool, 256> set = {};
    common::vector<Sequence *> alternatives; /* a group */
    int min = 1, max = 1;                    /* max -1: unbounded */
    int capture = 0;       /* a capturing group: its number (1..9) */
    bool negative = false; /* a lookahead: (?!...) */
    int reference = 0;     /* \1 */
    bool lazy = false;     /* *? +? ?? {m,n}? */
};

struct Sequence {
    common::vector<Atom *> atoms;
};

struct Parser {
    const char *p = nullptr;
    const char *why = nullptr;
    int groups = 0;
};

Sequence *parse_alternatives(Parser *ps, common::vector<Sequence *> *into,
                             bool in_group);

void class_digits(Atom *a, bool negate)
{
    for (int c = 0; c < 256; c++)
        if ((c >= '0' && c <= '9') != negate)
            a->set[static_cast<size_t>(c)] = true;
}

void class_space(Atom *a, bool negate)
{
    for (int c = 0; c < 256; c++) {
        bool space = c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
                     c == '\f' || c == '\v';
        if (space != negate)
            a->set[static_cast<size_t>(c)] = true;
    }
}

void class_word(Atom *a, bool negate)
{
    for (int c = 0; c < 256; c++) {
        bool word = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                    (c >= 'A' && c <= 'Z') || c == '_';
        if (word != negate)
            a->set[static_cast<size_t>(c)] = true;
    }
}

/* an escape after the backslash: a class or a literal */
void escape_atom(Parser *ps, Atom *a)
{
    char c = *ps->p++;
    if (c == 'd')
        class_digits(a, false);
    else if (c == 'D')
        class_digits(a, true);
    else if (c == 's')
        class_space(a, false);
    else if (c == 'S')
        class_space(a, true);
    else if (c == 'w')
        class_word(a, false);
    else if (c == 'W')
        class_word(a, true);
    else if (c == 'n')
        a->set['\n'] = true;
    else if (c == 't')
        a->set['\t'] = true;
    else if (c == 0) {
        ps->why = "a trailing backslash";
        ps->p--;
    } else
        a->set[static_cast<unsigned char>(c)] = true;
}

void bracket_atom(Parser *ps, Atom *a)
{
    bool negate = false;
    if (*ps->p == '^') {
        negate = true;
        ps->p++;
    }
    std::array<bool, 256> in = {};
    bool first = true;
    while (*ps->p && (*ps->p != ']' || first)) {
        first = false;
        Atom piece = {};
        auto lo = static_cast<unsigned char>(*ps->p++);
        if (lo == '\\') {
            escape_atom(ps, &piece);
            for (size_t c = 0; c < 256; c++)
                if (piece.set[c])
                    in[c] = true;
            continue;
        }
        if (*ps->p == '-' && ps->p[1] && ps->p[1] != ']') {
            auto hi = static_cast<unsigned char>(ps->p[1]);
            ps->p += 2;
            for (int c = lo; c <= hi; c++)
                in[static_cast<size_t>(c)] = true;
        } else
            in[lo] = true;
    }
    if (*ps->p != ']') {
        ps->why = "an unclosed [";
        return;
    }
    ps->p++;
    for (size_t c = 0; c < 256; c++)
        a->set[c] = in[c] != negate;
}

Sequence *parse_sequence(Parser *ps)
{
    auto *seq = static_cast<Sequence *>(calloc(1, sizeof(Sequence)));
    while (*ps->p && *ps->p != '|' && *ps->p != ')' && !ps->why) {
        auto *a = static_cast<Atom *>(calloc(1, sizeof(Atom)));
        a->min = 1;
        a->max = 1;
        char c = *ps->p++;
        if (c == '(') {
            a->kind = Kind::Group;
            if (ps->p[0] == '?' && ps->p[1] == ':')
                ps->p += 2;
            else if (ps->p[0] == '?' && (ps->p[1] == '!' || ps->p[1] == '=')) {
                a->kind = Kind::Look;
                a->negative = ps->p[1] == '!';
                ps->p += 2;
            } else if (ps->groups < 9)
                a->capture = ++ps->groups;
            else
                ps->why = "more than nine groups";
            parse_alternatives(ps, &a->alternatives, true);
        } else if (c == '\\' && *ps->p == 'b') {
            a->kind = Kind::Boundary;
            ps->p++;
        } else if (c == '\\' && *ps->p >= '1' && *ps->p <= '9') {
            a->kind = Kind::Reference;
            a->reference = *ps->p++ - '0';
        } else if (c == '^')
            a->kind = Kind::Begin;
        else if (c == '$')
            a->kind = Kind::End;
        else if (c == '.') {
            for (size_t k = 0; k < 256; k++)
                a->set[k] = k != '\n';
        } else if (c == '[')
            bracket_atom(ps, a);
        else if (c == '\\')
            escape_atom(ps, a);
        else if (c == '*' || c == '+' || c == '?') {
            ps->why = "nothing to repeat";
        } else
            a->set[static_cast<unsigned char>(c)] = true;
        if (*ps->p == '*') {
            a->min = 0, a->max = -1;
            ps->p++;
        } else if (*ps->p == '+') {
            a->min = 1, a->max = -1;
            ps->p++;
        } else if (*ps->p == '?') {
            a->min = 0, a->max = 1;
            ps->p++;
        } else if (*ps->p == '{' && ps->p[1] >= '0' && ps->p[1] <= '9') {
            char *end = nullptr;
            a->min = static_cast<int>(strtol(ps->p + 1, &end, 10));
            a->max = a->min;
            if (*end == ',') {
                a->max = -1;
                if (end[1] != '}')
                    a->max = static_cast<int>(strtol(end + 1, &end, 10));
                else
                    end++;
            }
            if (*end != '}')
                ps->why = "a bad {m,n}";
            else
                ps->p = end + 1;
        }
        if (*ps->p == '?' && (a->min != a->max)) {
            a->lazy = true;
            ps->p++;
        }
        seq->atoms.push_back(a);
    }
    return seq;
}

Sequence *parse_alternatives(Parser *ps, common::vector<Sequence *> *into,
                             bool in_group)
{
    into->push_back(parse_sequence(ps));
    while (*ps->p == '|' && !ps->why) {
        ps->p++;
        into->push_back(parse_sequence(ps));
    }
    if (in_group) {
        if (*ps->p != ')')
            ps->why = "an unclosed (";
        else
            ps->p++;
    }
    return nullptr;
}

/* what follows an atom that matched: the sequence's next position, or the quantifier's next repetition */
struct Next {
    int close; /* a capturing group ended here (its number), else 0 */
    const Sequence *seq;
    int index;
    int count; /* < 0: continue at index + 1; else the number of repetitions of atoms[index] so far */
    const char *started;
    const Next *outer;
};

struct Capture {
    const char *begin = nullptr, *end = nullptr;
};

struct Subject {
    const char *text = nullptr;
    size_t length = 0;
    std::array<Capture, 10> *captures = nullptr;
    const char **matched_end = nullptr;
};

bool word_character(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') || c == '_';
}

bool match_at(const Subject &s, const Sequence *seq, int index, const char *p,
              const Next *outer);

bool match_next(const Subject &s, const Next *n, const char *p)
{
    if (!n) {
        if (s.matched_end)
            *s.matched_end = p;
        return true;
    }
    if (n->close) {
        Capture was = (*s.captures)[static_cast<size_t>(n->close)];
        (*s.captures)[static_cast<size_t>(n->close)] = {.begin = n->started,
                                                        .end = p};
        if (match_next(s, n->outer, p))
            return true;
        (*s.captures)[static_cast<size_t>(n->close)] = was;
        return false;
    }
    if (n->count < 0)
        return match_at(s, n->seq, n->index + 1, p, n->outer);
    /* a repetition of the quantified atom ended at p */
    const Atom *a = n->seq->atoms[n->index];
    if (p == n->started &&
        n->count >= a->min) /* an empty repetition: no more of them */
        return match_at(s, n->seq, n->index + 1, p, n->outer);
    int count = n->count;
    if (a->lazy && count >= a->min &&
        match_at(s, n->seq, n->index + 1, p, n->outer))
        return true;
    if (a->max < 0 || count < a->max) {
        Next again = {.close = 0,
                      .seq = n->seq,
                      .index = n->index,
                      .count = count + 1,
                      .started = p,
                      .outer = n->outer};
        const Next *k = &again;
        if (a->kind == Kind::Group) {
            Next closing = {.close = a->capture,
                            .seq = nullptr,
                            .index = 0,
                            .count = 0,
                            .started = p,
                            .outer = k};
            const Next *after = k;
            if (a->capture)
                after = &closing;
            for (int i = 0; i < std::ssize(a->alternatives); i++)
                if (match_at(s, a->alternatives[i], 0, p, after))
                    return true;
        } else if (a->kind == Kind::Reference) {
            const Capture &c = (*s.captures)[static_cast<size_t>(a->reference)];
            auto length = static_cast<size_t>(c.end - c.begin);
            if (c.begin && p + length <= s.text + s.length &&
                !memcmp(p, c.begin, length))
                if (match_next(s, k, p + length))
                    return true;
        } else if (p < s.text + s.length &&
                   a->set[static_cast<unsigned char>(*p)])
            if (match_next(s, k, p + 1))
                return true;
    }
    if (count >= a->min && !a->lazy)
        return match_at(s, n->seq, n->index + 1, p, n->outer);
    return false;
}

bool match_at(const Subject &s, const Sequence *seq, int index, const char *p,
              const Next *outer)
{
    if (index == std::ssize(seq->atoms))
        return match_next(s, outer, p);
    const Atom *a = seq->atoms[index];
    if (a->kind == Kind::Begin)
        return p == s.text && match_at(s, seq, index + 1, p, outer);
    if (a->kind == Kind::End) { /* (Python's $: also before a final newline) */
        const char *end = s.text + s.length;
        bool at = p == end || (p == end - 1 && *p == '\n');
        return at && match_at(s, seq, index + 1, p, outer);
    }
    if (a->kind == Kind::Boundary) {
        bool before = p > s.text && word_character(p[-1]);
        bool after = p < s.text + s.length && word_character(*p);
        return before != after && match_at(s, seq, index + 1, p, outer);
    }
    if (a->kind == Kind::Look) {
        bool found = false;
        for (int i = 0; i < std::ssize(a->alternatives) && !found; i++)
            found = match_at(s, a->alternatives[i], 0, p, nullptr);
        return found != a->negative && match_at(s, seq, index + 1, p, outer);
    }
    Next start = {.close = 0,
                  .seq = seq,
                  .index = index,
                  .count = 0,
                  .started = nullptr,
                  .outer = outer};
    return match_next(s, &start, p);
}

} // namespace

struct Regex {
    common::vector<Sequence *> alternatives;
};

Regex *regex_compile(const char *pattern, const char **why)
{
    auto *r = static_cast<Regex *>(calloc(1, sizeof(Regex)));
    Parser ps = {.p = pattern};
    parse_alternatives(&ps, &r->alternatives, false);
    if (!ps.why && *ps.p)
        ps.why = "an unmatched )";
    if (ps.why) {
        *why = ps.why;
        return nullptr;
    }
    return r;
}

bool regex_search(const Regex *r, const char *text, size_t length)
{
    std::array<Capture, 10> captures = {};
    Subject s = {.text = text, .length = length, .captures = &captures};
    for (size_t start = 0; start <= length; start++)
        for (int i = 0; i < std::ssize(r->alternatives); i++)
            if (match_at(s, r->alternatives[i], 0, text + start, nullptr))
                return true;
    return false;
}

bool regex_match(const Regex *r, const char *text, size_t length)
{
    std::array<Capture, 10> captures = {};
    Subject s = {.text = text, .length = length, .captures = &captures};
    for (int i = 0; i < std::ssize(r->alternatives); i++)
        if (match_at(s, r->alternatives[i], 0, text, nullptr))
            return true;
    return false;
}

bool regex_find(const Regex *r, const char *text, size_t length, size_t from,
                Match *m)
{
    std::array<Capture, 10> captures = {};
    const char *end = nullptr;
    Subject s = {.text = text,
                 .length = length,
                 .captures = &captures,
                 .matched_end = &end};
    for (size_t start = from; start <= length; start++)
        for (int i = 0; i < std::ssize(r->alternatives); i++)
            if (match_at(s, r->alternatives[i], 0, text + start, nullptr)) {
                m->begin = start;
                m->end = static_cast<size_t>(end - text);
                for (size_t g = 0; g < 10; g++) {
                    m->group_begin[g] = m->group_end[g] = 0;
                    if (captures[g].begin) {
                        m->group_begin[g] =
                            static_cast<size_t>(captures[g].begin - text);
                        m->group_end[g] =
                            static_cast<size_t>(captures[g].end - text);
                    }
                }
                return true;
            }
    return false;
}

} // namespace vtest_suite
