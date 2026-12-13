#include "regex.h"
#include <array>
#include "suite.h"
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

enum class Kind { Class, Begin, End, Group };

struct Sequence;

struct Atom {
    Kind kind = Kind::Class;
    std::array<bool, 256> set = {};
    Array<Sequence *> alternatives; /* a group */
    int min = 1, max = 1;           /* max -1: unbounded */
};

struct Sequence {
    Array<Atom *> atoms;
};

struct Parser {
    const char *p = nullptr;
    const char *why = nullptr;
};

Sequence *parse_alternatives(Parser *ps, Array<Sequence *> *into,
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
            parse_alternatives(ps, &a->alternatives, true);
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
        }
        seq->atoms.add() = a;
    }
    return seq;
}

Sequence *parse_alternatives(Parser *ps, Array<Sequence *> *into, bool in_group)
{
    into->add() = parse_sequence(ps);
    while (*ps->p == '|' && !ps->why) {
        ps->p++;
        into->add() = parse_sequence(ps);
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
    const Sequence *seq;
    int index;
    int count; /* < 0: continue at index + 1; else the number of repetitions of atoms[index] so far */
    const char *started;
    const Next *outer;
};

struct Subject {
    const char *text;
    size_t length;
};

bool match_at(const Subject &s, const Sequence *seq, int index, const char *p,
              const Next *outer);

bool match_next(const Subject &s, const Next *n, const char *p)
{
    if (!n)
        return true;
    if (n->count < 0)
        return match_at(s, n->seq, n->index + 1, p, n->outer);
    /* a repetition of the quantified atom ended at p */
    const Atom *a = n->seq->atoms.v[n->index];
    if (p == n->started &&
        n->count >= a->min) /* an empty repetition: no more of them */
        return match_at(s, n->seq, n->index + 1, p, n->outer);
    int count = n->count;
    if (a->max < 0 || count < a->max) {
        Next again = {.seq = n->seq,
                      .index = n->index,
                      .count = count + 1,
                      .started = p,
                      .outer = n->outer};
        const Next *k = &again;
        if (a->kind == Kind::Group) {
            for (int i = 0; i < a->alternatives.n; i++)
                if (match_at(s, a->alternatives.v[i], 0, p, k))
                    return true;
        } else if (p < s.text + s.length &&
                   a->set[static_cast<unsigned char>(*p)])
            if (match_next(s, k, p + 1))
                return true;
    }
    if (count >= a->min)
        return match_at(s, n->seq, n->index + 1, p, n->outer);
    return false;
}

bool match_at(const Subject &s, const Sequence *seq, int index, const char *p,
              const Next *outer)
{
    if (index == seq->atoms.n)
        return match_next(s, outer, p);
    const Atom *a = seq->atoms.v[index];
    if (a->kind == Kind::Begin)
        return p == s.text && match_at(s, seq, index + 1, p, outer);
    if (a->kind == Kind::End)
        return p == s.text + s.length && match_at(s, seq, index + 1, p, outer);
    Next start = {.seq = seq,
                  .index = index,
                  .count = 0,
                  .started = nullptr,
                  .outer = outer};
    return match_next(s, &start, p);
}

} // namespace

struct Regex {
    Array<Sequence *> alternatives;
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
    Subject s = {.text = text, .length = length};
    for (size_t start = 0; start <= length; start++)
        for (int i = 0; i < r->alternatives.n; i++)
            if (match_at(s, r->alternatives.v[i], 0, text + start, nullptr))
                return true;
    return false;
}

} // namespace vtest_suite
