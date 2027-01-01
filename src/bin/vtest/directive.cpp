#include "directive.h"
#include "check.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Line {
    const char *text;
    size_t length;
};

bool is_blank(char c)
{
    return c == ' ' || c == '\t';
}

/* the directive text after the marker, or null when the line carries none; `continued` when two or more blanks follow */
const char *marker_rest(const char *marker, const Line &line, size_t *length)
{
    size_t m = strlen(marker);
    size_t i = 0;
    while (i < line.length && is_blank(line.text[i]))
        i++;
    if (line.length - i < m || strncmp(line.text + i, marker, m))
        return nullptr;
    size_t end = line.length;
    if (!strcmp(marker, "/*%")) {
        while (end > i + m && is_blank(line.text[end - 1]))
            end--;
        if (end < i + m + 2 || strncmp(line.text + end - 2, "*/", 2))
            return nullptr;
        end -= 2;
    }
    *length = end - (i + m);
    return line.text + i + m;
}

void words(const char *text, size_t length, common::vector<char *> *out)
{
    size_t i = 0;
    while (i < length) {
        while (i < length && is_blank(text[i]))
            i++;
        size_t start = i;
        while (i < length && !is_blank(text[i]))
            i++;
        if (i > start)
            out->push_back(
                text_format("%.*s", static_cast<int>(i - start), text + start));
    }
}

char *fail(const char *path, int line, const char *what)
{
    return text_format("%s:%d: %s", path, line, what);
}

/* every condition of WHEN, which '+' joins, is of a kind there is */
bool known_when(const char *when)
{
    for (const char *at = when; at; at = strchr(at, '+')) {
        if (at != when)
            at++;
        if (strncmp(at, "opt:", 4) && strncmp(at, "os:", 3) &&
            strncmp(at, "arch:", 5) && strncmp(at, "std:", 4))
            return false;
    }
    return true;
}

bool known_stage(const char *stage)
{
    static constexpr std::array<const char *, 8> stages = {
        "compile", "link",    "load",   "exit",
        "output",  "symbols", "signal", "timeout"};
    return std::ranges::any_of(
        stages, [&](const char *known) { return !strcmp(stage, known); });
}

/* the text after "why=" to the end of the line, which is LENGTH long, or null */
char *why_text(const char *text, size_t length)
{
    char *line = text_format("%.*s", static_cast<int>(length), text);
    char *why = strstr(line, "why=");
    if (!why || (why != line && !is_blank(why[-1])))
        return nullptr;
    why += strlen("why=");
    size_t end = strlen(why);
    while (end && is_blank(why[end - 1]))
        why[--end] = 0;
    return why;
}

bool in_list(const char *list, const char *value)
{
    size_t n = strlen(value);
    for (const char *at = list; *at && *at != '+';) {
        size_t k = strcspn(at, ",+");
        if (k == n && !strncmp(at, value, n))
            return true;
        at += k;
        if (*at == ',')
            at++;
    }
    return false;
}

const char *level_digit(const Options &o)
{
    static std::array<char, 2> digit;
    digit[0] = o.level[strlen(o.level) - 1];
    digit[1] = 0;
    return digit.data();
}

bool condition_holds(const char *condition, const Host &h, const Options &o)
{
    if (!strncmp(condition, "opt:", 4))
        return in_list(condition + 4, level_digit(o));
    if (!strncmp(condition, "os:", 3))
        return in_list(condition + 3, h.os);
    if (!strncmp(condition, "std:", 4))
        return o.edition && in_list(condition + 4, o.edition);
    return in_list(condition + 5, h.cpu);
}

bool when_holds(const char *when, const Host &h, const Options &o)
{
    if (!condition_holds(when, h, o))
        return false;
    const char *more = strchr(when, '+');
    return !more || when_holds(more + 1, h, o);
}

} // namespace

bool directives_parse(const char *source, const char *path, DirectiveSpec *out,
                      char **error)
{
    const char *dot = strrchr(path, '.');
    const bool vir = dot && !strcmp(dot, ".vir");
    const std::array<const char *, 2> markers = {"//%", ";%"};
    const char *marker = markers[vir];
    bool in_rows = false;
    bool seen_parametrize = false;
    int number = 0;
    for (const char *at = source; *at;) {
        Line line = {.text = at, .length = strcspn(at, "\n")};
        if (line.length && at[line.length - 1] == '\r')
            line.length--; /* CRLF: the CR is not part of the directive */
        at += line.length;
        if (*at == '\r')
            at++;
        if (*at == '\n')
            at++;
        number++;
        size_t length = 0;
        const char *rest = marker_rest(marker, line, &length);
        if (!rest && !vir)
            rest = marker_rest("/*%", line, &length);
        if (!rest) {
            in_rows = false;
            continue;
        }
        out->present = true;
        size_t spaces = 0;
        while (spaces < length && is_blank(rest[spaces]))
            spaces++;
        if (spaces == length)
            continue;
        common::vector<char *> w;
        words(rest, length, &w);
        if (spaces >= 2) {
            if (!in_rows) {
                *error = fail(path, number,
                              "a continuation line outside parametrize");
                return false;
            }
            if (std::ssize(w) != std::ssize(out->columns)) {
                *error = fail(
                    path, number,
                    text_format("a parametrize row of %d cells, %d columns",
                                static_cast<int>(w.size()),
                                static_cast<int>(out->columns.size())));
                return false;
            }
            for (char *cell : w)
                out->cells.push_back(cell);
            continue;
        }
        in_rows = false;
        const char *key = w[0];
        const char *text = rest + spaces + strlen(key);
        const size_t text_length = length - spaces - strlen(key);
        if (!strcmp(key, "test")) {
            if (std::ssize(w) != 2) {
                *error = fail(path, number, "test takes one word");
                return false;
            }
            if (out->kind && strcmp(out->kind, w[1])) {
                *error = fail(path, number,
                              text_format("conflicting values for test: %s, %s",
                                          out->kind, w[1]));
                return false;
            }
            if (strcmp(w[1], "compile") && strcmp(w[1], "run") &&
                strcmp(w[1], "syntax")) {
                *error = fail(path, number,
                              text_format("unknown test kind '%s'", w[1]));
                return false;
            }
            out->kind = w[1];
        } else if (!strcmp(key, "tags")) {
            for (int i = 1; i < std::ssize(w); i++)
                out->tags.push_back(w[i]);
        } else if (!strcmp(key, "parametrize")) {
            if (seen_parametrize) {
                *error = fail(path, number, "a second parametrize");
                return false;
            }
            seen_parametrize = true;
            common::vector<char *> names;
            char *copy =
                text_format("%.*s", static_cast<int>(text_length), text);
            for (char *c = copy; *c; c++)
                if (*c == '(' || *c == ')' || *c == ',')
                    *c = ' ';
            words(copy, strlen(copy), &names);
            if (names.empty()) {
                *error = fail(path, number, "parametrize names no column");
                return false;
            }
            for (char *n : names)
                out->columns.push_back(n);
            in_rows = true;
        } else if (!strcmp(key, "requires")) {
            for (int i = 1; i < std::ssize(w); i++) {
                char *eq = strchr(w[i], '=');
                if (!eq || eq == w[i] || !eq[1]) {
                    *error = fail(path, number,
                                  text_format("requires wants KEY=VALUE, not "
                                              "'%s'",
                                              w[i]));
                    return false;
                }
                DirectiveRequire &r = out->requires_.emplace_back();
                r.key = text_format("%.*s", static_cast<int>(eq - w[i]), w[i]);
                r.values = text_dup(eq + 1);
                r.line = number;
                if (strcmp(r.key, "os") && strcmp(r.key, "arch") &&
                    strcmp(r.key, "abi") && strcmp(r.key, "opt")) {
                    *error =
                        fail(path, number,
                             text_format("unknown requirement '%s'", r.key));
                    return false;
                }
            }
        } else if (!strcmp(key, "units")) {
            for (int i = 1; i < std::ssize(w); i++)
                out->units.push_back(w[i]);
        } else if (!strcmp(key, "flags")) {
            for (int i = 1; i < std::ssize(w); i++) {
                out->flags.push_back(w[i]);
                out->flag_lines.push_back(number);
            }
        } else if (!strcmp(key, "xfail")) {
            DirectiveXfail &x = out->xfails.emplace_back();
            x.line = number;
            x.why = why_text(text, text_length);
            for (int i = 1; i < std::ssize(w); i++) {
                if (!strncmp(w[i], "why=", 4))
                    break;
                char *eq = strchr(w[i], '=');
                if (!eq) {
                    *error = fail(path, number,
                                  text_format("xfail wants KEY=VALUE, not "
                                              "'%s'",
                                              w[i]));
                    return false;
                }
                char *name =
                    text_format("%.*s", static_cast<int>(eq - w[i]), w[i]);
                char **slot = nullptr;
                if (!strcmp(name, "bug"))
                    slot = &x.bug;
                else if (!strcmp(name, "when"))
                    slot = &x.when;
                else if (!strcmp(name, "stage"))
                    slot = &x.stage;
                else if (!strcmp(name, "kind"))
                    slot = &x.kind;
                if (!slot) {
                    *error = fail(path, number,
                                  text_format("unknown xfail key '%s'", name));
                    return false;
                }
                if (*slot) {
                    *error = fail(path, number,
                                  text_format("xfail repeats '%s'", name));
                    return false;
                }
                *slot = eq + 1;
            }
            const bool named = text_or_empty(x.bug)[0] != 0;
            const bool explained = text_or_empty(x.why)[0] != 0;
            if (named == explained) {
                *error = fail(path, number, "xfail needs bug=ID or why=TEXT");
                return false;
            }
            if (x.stage && !known_stage(x.stage)) {
                *error = fail(path, number,
                              text_format("unknown stage '%s'", x.stage));
                return false;
            }
            if (x.when && !known_when(x.when)) {
                *error = fail(path, number,
                              text_format("unknown when '%s' (opt:, os:, "
                                          "arch: or std:)",
                                          x.when));
                return false;
            }
        } else if (!strcmp(key, "skip")) {
            DirectiveSkip &skip = out->skips.emplace_back();
            skip.why = why_text(text, text_length);
            for (int i = 1; i < std::ssize(w) && strncmp(w[i], "why=", 4);
                 i++) {
                if (strncmp(w[i], "when=", 5) || skip.when) {
                    *error = fail(path, number,
                                  text_format("skip takes when= and why=, "
                                              "not '%s'",
                                              w[i]));
                    return false;
                }
                skip.when = w[i] + 5;
                if (!known_when(skip.when)) {
                    *error = fail(path, number,
                                  text_format("unknown when '%s' (opt:, os:, "
                                              "arch: or std:)",
                                              skip.when));
                    return false;
                }
            }
            if (!text_or_empty(skip.why)[0]) {
                *error = fail(path, number, "skip needs why=TEXT");
                return false;
            }
        } else {
            *error =
                fail(path, number, text_format("unknown directive '%s'", key));
            return false;
        }
    }
    if (seen_parametrize && out->cells.empty()) {
        *error = fail(path, 1, "parametrize has no rows");
        return false;
    }
    /* every ${name} of the flags is a column */
    for (int t = 0; t < std::ssize(out->flags); t++)
        for (const char *token = out->flags[t], *p = token;
             (p = strstr(p, "${")); p += 2) {
            const char *close = strchr(p, '}');
            bool bound = false;
            if (close)
                for (char *c : out->columns)
                    if (strlen(c) == static_cast<size_t>(close - p - 2) &&
                        !strncmp(c, p + 2, strlen(c)))
                        bound = true;
            if (!bound) {
                *error = text_format("%s:%d: unbound parameter in '%s'", path,
                                     out->flag_lines[t], token);
                return false;
            }
        }
    return true;
}

char *directive_row_suffix(const DirectiveSpec &spec, int row)
{
    if (spec.columns.empty())
        return text_dup("");
    char *text = text_dup("[");
    for (int c = 0; c < std::ssize(spec.columns); c++) {
        const char *comma = ",";
        if (!c)
            comma = "";
        text = text_format(
            "%s%s%s=%s", text, comma, spec.columns[c],
            spec.cells[row * static_cast<int>(spec.columns.size()) + c]);
    }
    return text_format("%s]", text);
}

void directive_row_flags(const DirectiveSpec &spec, int row,
                         common::vector<char *> *out)
{
    /* one pass over each token: a value that contains "${name}" is not scanned again */
    for (char *token : spec.flags) {
        common::vector<char> text;
        for (const char *at = token; *at;) {
            const char *value = nullptr;
            size_t name_length = 0;
            if (at[0] == '$' && at[1] == '{') {
                const char *close = strchr(at, '}');
                if (close) {
                    name_length = static_cast<size_t>(close - at - 2);
                    for (int c = 0; c < std::ssize(spec.columns); c++)
                        if (strlen(spec.columns[c]) == name_length &&
                            !strncmp(spec.columns[c], at + 2, name_length))
                            if (!value) /* a repeated column name: the first cell */
                                value =
                                    spec.cells[row * static_cast<int>(
                                                         spec.columns.size()) +
                                               c];
                }
            }
            if (value) {
                for (const char *v = value; *v; v++)
                    text.push_back(*v);
                at += name_length + 3;
            } else {
                text.push_back(*at++);
            }
        }
        text.push_back(0);
        out->push_back(text_dup(text.data()));
    }
}

char *directive_unmet(const DirectiveSpec &spec, const Host &h,
                      const Options &o)
{
    for (const DirectiveRequire &r : spec.requires_) {
        const char *have = nullptr;
        if (!strcmp(r.key, "os"))
            have = h.os;
        else if (!strcmp(r.key, "arch"))
            have = h.cpu;
        else if (!strcmp(r.key, "opt"))
            have = level_digit(o);
        else
            have = choose_text(strstr(h.native_triple, "windows") != nullptr,
                               "llp64",
                               choose_text(h.wasm_bits == 32, "ilp32", "lp64"));
        if (!in_list(r.values, have))
            return text_format("requires %s=%s, this is %s", r.key, r.values,
                               have);
    }
    for (const DirectiveSkip &skip : spec.skips)
        if (!skip.when || when_holds(skip.when, h, o))
            return skip.why;
    return nullptr;
}

const DirectiveXfail *directive_xfail(const DirectiveSpec &spec, const Host &h,
                                      const Options &o)
{
    for (const DirectiveXfail &x : spec.xfails)
        if (!x.when || when_holds(x.when, h, o))
            return &x;
    return nullptr;
}

} // namespace vtest_suite
