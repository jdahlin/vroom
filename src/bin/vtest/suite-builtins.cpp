// The builtins suite: facts about vcc's builtins that need only vpp (replaces
// `vcc-builtins.py --check-stubs` and `vcc-builtin-bodies.py`).
//   stub/N    a generated stub builtin of a target is refused with its diagnostic naming the builtin
//             ("is not implemented"), and a name of another target or no target "undeclared function"
//   body/FILE the builtins with a C body (src/frontend/c/builtin-body.cpp) leave no out-of-line helper
//             call: each src/test/vcc/builtin_body_*.c compiled with -S for aarch64 and x86-64 at -O0..-O3
//             may call only functions the program defines itself (the binary128 comparisons of aarch64's
//             long double, __eqtf2 ..., excepted: vcc has no inline one yet)
#include "check.h"
#include <array>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

struct StubCase {
    const char *target;
    const char *name;
    const char *diagnostic;
};

const std::array<StubCase, 6> stub_cases = {{
    {"aarch64-linux-gnu", "__builtin_neon_vabdh_f16", "is not implemented"},
    {"aarch64-linux-gnu", "__builtin_sve_svcntb", "is not implemented"},
    {"aarch64-linux-gnu", "__builtin_sme_svcntsb", "is not implemented"},
    {"x86_64-linux-gnu", "__builtin_ia32_tileloadd64_internal",
     "is not implemented"},
    {"x86_64-linux-gnu", "__builtin_sve_svcntb", "undeclared function"},
    {"aarch64-linux-gnu", "__builtin_vroom_nonexistent", "undeclared function"},
}};

struct BuiltinsContext {
    char *root = nullptr;
    char *scratch = nullptr;
    Array<char *> bodies;
    CheckCases cases = {};
};

BuiltinsContext builtins;

char *judge_stub(int index)
{
    const StubCase &c = stub_cases[static_cast<size_t>(index)];
    char *source = text_format("%s/stub-%d.c", builtins.scratch, index);
    FILE *f = fopen(source, "wb");
    if (!f)
        return text_dup("cannot write the probe");
    fprintf(f, "void test(void) { %s(); }\n", c.name);
    fclose(f);
    Array<char *> args;
    args.add() = text_format("--target=%s", c.target);
    for (const char *a :
         std::array<const char *, 3>{"-x", "c", "-fsyntax-only"})
        args.add() = text_dup(a);
    args.add() = source;
    char *err = nullptr;
    int status =
        compile_capture(builtins.scratch, args.v, args.n, &err, nullptr);
    unlink(source);
    if (status != 1 || !strstr(err, c.diagnostic) || !strstr(err, c.name))
        return text_format("%s: unexpected diagnostic for %s: %s", c.target,
                           c.name, err);
    return nullptr;
}

bool word_char(char c)
{
    return isalnum(static_cast<unsigned char>(c)) || c == '_';
}

/* the names a program defines or declares: a line `[static ]type name(` */
void own_names(const char *text, Array<char *> *names)
{
    for (const char *line = text; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        const char *p = line;
        if (!strncmp(p, "static", 6) && n > 6 &&
            isspace(static_cast<unsigned char>(p[6])))
            p += 6;
        while (p < line + n && isspace(static_cast<unsigned char>(*p)) &&
               p > line)
            p++;
        if (p < line + n && word_char(*p)) {
            const char *q = p;
            while (q < line + n &&
                   (word_char(*q) || isspace(static_cast<unsigned char>(*q)) ||
                    *q == '*'))
                q++;
            if (q < line + n && *q == '(') {
                const char *e = q;
                const char *s = e;
                while (s > p && word_char(s[-1]))
                    s--;
                if (s < e)
                    names->add() =
                        text_format("%.*s", static_cast<int>(e - s), s);
            }
        }
        line = next;
    }
}

bool is_double_tf2(const char *s)
{
    return strlen(s) == 7 && s[0] == '_' && s[1] == '_' &&
           islower(static_cast<unsigned char>(s[2])) &&
           islower(static_cast<unsigned char>(s[3])) && !strcmp(s + 4, "tf2");
}

char *judge_body(int index)
{
    const char *file = builtins.bodies.v[index];
    char *path = text_format("%s/src/test/vcc/%s", builtins.root, file);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    Array<char *> own;
    own_names(text, &own);
    for (const char *m : {"check_f", "check_", "check_l"})
        own.add() = text_dup(m);
    Array<char *> flags;
    if (const char *at = strstr(text, "vcc-flags: ")) {
        const char *end = strstr(at, "*/");
        if (end) {
            char *list =
                text_format("%.*s", static_cast<int>(end - at - 11), at + 11);
            char *rest = list;
            for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
                if (*w)
                    flags.add() = text_dup(w);
        }
    }
    for (const char *triple :
         std::array<const char *, 2>{"aarch64-linux-gnu", "x86_64-linux-gnu"}) {
        bool arm = !strcmp(triple, "aarch64-linux-gnu");
        for (const char *level :
             std::array<const char *, 4>{"-O0", "-O1", "-O2", "-O3"}) {
            Array<char *> args;
            for (int k = 0; k < flags.n; k++)
                args.add() = flags.v[k];
            args.add() = text_format("--target=%s", triple);
            for (const char *a : std::array<const char *, 5>{"-nostdinc", "-S",
                                                             level, "-o", "-"})
                args.add() = text_dup(a);
            args.add() = path;
            char *err = nullptr, *assembly = nullptr;
            int status =
                compile_capture(builtins.root, args.v, args.n, &err, &assembly);
            if (status)
                return text_format("%s %s %s: %s", file, triple, level, err);
            char *bad = text_dup("");
            for (const char *line = assembly; line && *line;) {
                const char *eol = strchr(line, '\n');
                size_t n = strlen(line);
                const char *next = nullptr;
                if (eol) {
                    n = static_cast<size_t>(eol - line);
                    next = eol + 1;
                }
                const char *p = line;
                while (p < line + n && isspace(static_cast<unsigned char>(*p)))
                    p++;
                const char *callee = nullptr;
                if (arm && !strncmp(p, "bl", 2) &&
                    isspace(static_cast<unsigned char>(p[2])))
                    callee = p + 2;
                if (!arm && !strncmp(p, "call", 4)) {
                    const char *q = p + 4;
                    if (*q == 'q')
                        q++;
                    if (isspace(static_cast<unsigned char>(*q)))
                        callee = q;
                }
                if (callee) {
                    while (isspace(static_cast<unsigned char>(*callee)))
                        callee++;
                    const char *e = callee;
                    while (e < line + n &&
                           !isspace(static_cast<unsigned char>(*e)) &&
                           *e != '*')
                        e++;
                    char *name = text_format(
                        "%.*s", static_cast<int>(e - callee), callee);
                    char *bare = name;
                    while (*bare == '_')
                        bare++;
                    char *at = strchr(bare, '@');
                    if (at)
                        *at = 0;
                    bool known = false;
                    for (int k = 0; k < own.n; k++)
                        if (!strcmp(own.v[k], bare))
                            known = true;
                    if (!known && !is_double_tf2(name) && !strstr(bad, name))
                        bad =
                            text_format("%s%s%s", bad, *bad ? ", " : "", name);
                }
                line = next;
            }
            if (*bad)
                return text_format("%s %s %s: calls %s", file, triple, level,
                                   bad);
        }
    }
    return nullptr;
}

char *judge_builtins(void *, int index)
{
    if (index < static_cast<int>(stub_cases.size()))
        return judge_stub(index);
    return judge_body(index - static_cast<int>(stub_cases.size()));
}

int run_builtins(const Host &h, const Options &o)
{
    builtins.root = text_dup(h.source_root);
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    builtins.scratch = text_format("%s/builtins", scratch);
    char *make = text_format("mkdir -p '%s'", builtins.scratch);
    if (system(make))
        return 1;
    char *dir = text_format("%s/src/test/vcc", h.source_root);
    const std::array<const char *, 1> suffixes = {".c"};
    Array<char *> all;
    files_below(dir, suffixes.data(), 1, &all);
    for (size_t i = 0; i < stub_cases.size(); i++)
        builtins.cases.names.add() =
            text_format("stub/%s", stub_cases[static_cast<size_t>(i)].name);
    for (int i = 0; i < all.n; i++)
        if (!strncmp(all.v[i], "builtin_body_", 13)) {
            builtins.bodies.add() = all.v[i];
            builtins.cases.names.add() = text_format("body/%s", all.v[i]);
        }
    builtins.cases.suite = "builtins";
    builtins.cases.judge = judge_builtins;
    builtins.cases.forked = true;
    return check_run(&builtins.cases, o);
}

Suite builtins_suite = {.name = "builtins",
                        .about = "builtin stubs are refused with their "
                                 "diagnostic, builtins with a C body call no "
                                 "helper",
                        .run = run_builtins};
SuiteRegistration builtins_registration(&builtins_suite);

} // namespace

} // namespace vtest_suite
