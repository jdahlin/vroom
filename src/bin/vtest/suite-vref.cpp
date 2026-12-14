/*
 * The vref suite: each vref command applied and the result run (the old bench/vref-test.py): the single-file
 * refactorings of C (rename, change-type, delete-var, move-up/down, add/swap/remove/change-param, extract, refs),
 * the scoped token recipes, and rename-symbol over the C++ translation units that share a header
 * (compile_commands.json, -fcxx-dump=bindings).  vref is the separate build (`cmake --build --preset vcc
 * --target vref`: build/.../vref and vref-lib/v++); the suite is empty at collection without it.  Each patch is
 * applied here (a unified diff, context checked) and the patched program is compiled by vcc itself and run
 * natively, so no host compiler, git or patch is used.  What vref must refuse is checked by its status, an
 * empty standard output, no Python traceback, and the file left unchanged.
 */
#include "check.h"
#include "collect.h"
#include "native.h"
#include <array>
#include <ctype.h>
#include <fcntl.h>
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

struct Context {
    Host host = {};
    Options options = {};
    char *root = nullptr, *build = nullptr;
    CheckCases cases = {};
};

Context context;

constexpr const char *sample_source =
    "#include \"local.h\"\n"
    "static int mix(int left, int right, int unused) { return 10 * left + "
    "right; }\n"
    "static int run(int input) {\n"
    "    int first;\n"
    "    int second;\n"
    "    first = input;\n"
    "    first += 2;\n"
    "    return mix(first, 3, 9);\n"
    "}\n"
    "int main(void) { return run(2) != 43; }\n";

bool file_write(const char *dir, const char *name, const char *text)
{
    char *path = text_format("%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    fputs(text, f);
    fclose(f);
    return true;
}

char *file_read(const char *dir, const char *name)
{
    size_t n = 0;
    return file_text(text_format("%s/%s", dir, name), &n);
}

/* the lines of TEXT without their '\n' (a final '\n' makes no empty line) */
void lines_split(const char *text, Array<char *> *out)
{
    for (const char *at = text; at && *at;) {
        const char *nl = strchr(at, '\n');
        size_t n = strlen(at);
        if (nl)
            n = static_cast<size_t>(nl - at);
        out->add() = text_format("%.*s", static_cast<int>(n), at);
        if (!nl)
            break;
        at = nl + 1;
    }
}

char *replace_all(const char *text, const char *from, const char *to)
{
    Array<char> out;
    size_t n = strlen(from);
    for (const char *p = text; *p;) {
        if (!strncmp(p, from, n)) {
            for (const char *q = to; *q; q++)
                out.add() = *q;
            p += n;
        } else {
            out.add() = *p++;
        }
    }
    out.add() = 0;
    return text_dup(out.v);
}

/* ---- a unified diff applied ---- */

struct Hunk {
    int old_start = 0, old_count = 0, new_count = 0;
    Array<char *> lines; /* with their ' ', '-' or '+' */
};

/* "-A,B" or "+A" of a hunk header: the start and the count (1 when absent) */
bool range_parse(const char *text, int *start, int *count)
{
    char *end = nullptr;
    *start = static_cast<int>(strtol(text, &end, 10));
    *count = 1;
    if (end == text)
        return false;
    if (*end == ',')
        *count = static_cast<int>(strtol(end + 1, nullptr, 10));
    return true;
}

/* one file's hunks applied to its text in dir: null, or why not */
char *file_patch(const char *dir, const char *name, Array<Hunk> &hunks)
{
    char *text = file_read(dir, name);
    if (!text)
        return text_format("patch: no file %s", name);
    Array<char *> original;
    lines_split(text, &original);
    Array<char *> result;
    int at = 0;
    for (int h = 0; h < hunks.n; h++) {
        Hunk &hunk = hunks[h];
        int start = hunk.old_start - 1;
        if (!hunk.old_count)
            start = hunk.old_start;
        if (start < at || start > original.n)
            return text_format("patch: %s hunk %d out of order", name, h + 1);
        for (; at < start; at++)
            result.add() = original[at];
        for (int k = 0; k < hunk.lines.n; k++) {
            const char *line = hunk.lines[k];
            if (line[0] == '+') {
                result.add() = text_dup(line + 1);
                continue;
            }
            if (at >= original.n || strcmp(original[at], line + 1))
                return text_format(
                    "patch: %s hunk %d: context mismatch at line %d", name,
                    h + 1, at + 1);
            if (line[0] == ' ')
                result.add() = original[at];
            at++;
        }
    }
    for (; at < original.n; at++)
        result.add() = original[at];
    char *joined = text_dup("");
    Array<char> out;
    for (int i = 0; i < result.n; i++) {
        for (const char *p = result[i]; *p; p++)
            out.add() = *p;
        out.add() = '\n';
    }
    out.add() = 0;
    joined = text_dup(out.v);
    if (!file_write(dir, name, joined))
        return text_format("patch: cannot write %s", name);
    return nullptr;
}

/* the patch (git's or difflib's unified diff, `--- a/F`, `+++ b/F`, `@@ -A,B +C,D @@`) applied below dir */
char *patch_apply(const char *dir, const char *patch)
{
    Array<char *> lines;
    lines_split(patch, &lines);
    int i = 0;
    while (i < lines.n) {
        if (strncmp(lines[i], "--- ", 4)) {
            i++;
            continue;
        }
        char *name = text_dup(lines[i] + 4);
        name[strcspn(name, "\t")] = 0;
        const char *file = name;
        if (!strncmp(file, "a/", 2))
            file += 2;
        i++;
        if (i >= lines.n || strncmp(lines[i], "+++ ", 4))
            return text_format("patch: no +++ line after %s", name);
        i++;
        Array<Hunk> hunks;
        while (i < lines.n && !strncmp(lines[i], "@@ ", 3)) {
            Hunk &hunk = hunks.add();
            int ns = 0;
            const char *minus = strchr(lines[i], '-');
            const char *plus = strchr(lines[i], '+');
            if (!minus || !plus ||
                !range_parse(minus + 1, &hunk.old_start, &hunk.old_count) ||
                !range_parse(plus + 1, &ns, &hunk.new_count))
                return text_format("patch: bad hunk header %s", lines[i]);
            i++;
            int old_seen = 0, new_seen = 0;
            while (i < lines.n &&
                   (old_seen < hunk.old_count || new_seen < hunk.new_count)) {
                char *line = lines[i];
                if (line[0] == '\\') {
                    i++;
                    continue;
                }
                if (!line[0])
                    line = text_dup(" ");
                if (line[0] != '+')
                    old_seen++;
                if (line[0] != '-')
                    new_seen++;
                hunk.lines.add() = line;
                i++;
            }
            while (i < lines.n && lines[i][0] == '\\')
                i++;
        }
        char *why = file_patch(dir, file, hunks);
        if (why)
            return why;
    }
    return nullptr;
}

/* ---- running vref ---- */

struct Outcome {
    int status = 0;
    char *out = nullptr;
    char *err = nullptr;
};

/* the program in dir with arguments; its output and diagnostics through files of the directory */
Outcome program_run(const char *dir, Array<char *> &argv)
{
    Outcome r;
    char *out_path = text_format("%s/run.out", dir);
    char *err_path = text_format("%s/run.err", dir);
    argv.add() = nullptr;
    pid_t pid = fork();
    if (pid == 0) {
        if (chdir(dir))
            _exit(126);
        int out = open(out_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int err = open(err_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int in = open("/dev/null", O_RDONLY);
        dup2(in, 0);
        dup2(out, 1);
        dup2(err, 2);
        execv(argv[0], argv.v);
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    r.status = 128 + WTERMSIG(status);
    if (WIFEXITED(status))
        r.status = WEXITSTATUS(status);
    size_t n = 0;
    r.out = file_text(out_path, &n);
    r.err = file_text(err_path, &n);
    if (!r.out)
        r.out = text_dup("");
    if (!r.err)
        r.err = text_dup("");
    return r;
}

/* vref OP FILE WHERE PARAMS -- -DTEST=1 on SOURCE written as FILE: the changed file (the patch applied), the
   lines of `refs`, or, with FAIL, nothing; null with *why set when vref did not do what was asked */
char *vref_step(const char *dir, const char *file, const char *source,
                const char *op, const char *where,
                std::initializer_list<const char *> params, bool fail,
                char **why)
{
    file_write(dir, file, source);
    Array<char *> argv;
    argv.add() = text_format("%s/vref", context.build);
    argv.add() = text_dup(op);
    argv.add() = text_dup(file);
    argv.add() = text_dup(where);
    for (const char *p : params)
        argv.add() = text_dup(p);
    argv.add() = text_dup("--");
    argv.add() = text_dup("-DTEST=1");
    Outcome r = program_run(dir, argv);
    if ((r.status != 0) != fail) {
        *why = text_format("%s %s %s: status %d: %s", op, file, where, r.status,
                           r.err);
        return nullptr;
    }
    char *now = file_read(dir, file);
    if (!now || strcmp(now, source)) {
        *why = text_format("%s %s: vref changed the file itself", op, file);
        return nullptr;
    }
    if (fail) {
        if (*r.out || strstr(r.err, "Traceback"))
            *why = text_format(
                "%s %s %s: refused with output or a traceback: %s%s", op, file,
                where, r.out, r.err);
        return nullptr;
    }
    if (!strcmp(op, "refs"))
        return r.out;
    if (strncmp(r.out, "--- a/", 6)) {
        *why = text_format("%s: no patch on standard output: %s", op, r.out);
        return nullptr;
    }
    *why = patch_apply(dir, r.out);
    if (*why)
        return nullptr;
    return file_read(dir, file);
}

/* compile the sources (C, or C++ when CXX) with -DTEST=1 by vcc, link them natively and run: null, or why not */
char *compile_and_run(const char *dir, const char *tag,
                      std::initializer_list<const char *> sources, bool cxx)
{
    const Host &h = context.host;
    Array<char *> objects;
    for (const char *source : sources) {
        Array<char *> argv;
        if (cxx) {
            argv.add() = text_format("--target=%s", h.triple);
            for (const char *a :
                 {"-x", "c++", "-std=c++20", "-w", "-fno-exceptions",
                  "-fno-rtti", "-O0", "-fno-PIE"})
                argv.add() = text_dup(a);
        } else {
            c_native_flags(h, context.options, &argv, false);
        }
        argv.add() = text_dup("-DTEST=1");
        argv.add() = text_dup("-c");
        argv.add() = text_dup(source);
        argv.add() = text_dup("-o");
        char *object = text_format("%s/%s-%d.o", dir, tag, objects.n);
        argv.add() = object;
        char *err = nullptr;
        if (compile_capture(dir, argv.v, argv.n, &err))
            return text_format("vcc: %s: %.500s", source, text_or_empty(err));
        objects.add() = object;
    }
    NativeResult r = native_link_and_run(h, dir, tag, objects.v, objects.n,
                                         nullptr, 0, false);
    if (r.why)
        return r.why;
    if (r.exit_code)
        return text_format("%s exited %d: %.300s", tag, r.exit_code,
                           text_or_empty(r.output));
    return nullptr;
}

char *work_directory_make(const char *name)
{
    char *dir = text_format("%s/vref-%s", context.options.out_directory, name);
    char *command = text_format("rm -rf '%s' && mkdir -p '%s'", dir, dir);
    if (system(command))
        return nullptr;
    return dir;
}

/* ---- the cases ---- */

struct Operation {
    const char *op, *where;
    std::array<const char *, 3> params;
    const char *expected;
};

char *case_c_single_file(const char *dir)
{
    char *why = nullptr;
    file_write(dir, "local.h", "#if TEST != 1\n#error missing flag\n#endif\n");
    static constexpr std::array<Operation, 10> operations = {{
        {.op = "rename",
         .where = "6:5",
         .params = {"total"},
         .expected = "return mix(total, 3, 9);"},
        {.op = "change-type",
         .where = "4:9",
         .params = {"long"},
         .expected = "long first;"},
        {.op = "delete-var",
         .where = "5:9",
         .params = {},
         .expected = "int first;\n    first = input;"},
        {.op = "move-up",
         .where = "5:9",
         .params = {},
         .expected = "int second;\n    int first;"},
        {.op = "move-down",
         .where = "4:9",
         .params = {},
         .expected = "int second;\n    int first;"},
        {.op = "add-param",
         .where = "8:12",
         .params = {"int", "extra", "7"},
         .expected = "mix(first, 3, 9, 7)"},
        {.op = "swap-param",
         .where = "2:12",
         .params = {"1", "2"},
         .expected = "mix(3, first, 9)"},
        {.op = "remove-param",
         .where = "2:12",
         .params = {"3"},
         .expected = "mix(first, 3)"},
        {.op = "change-param-type",
         .where = "2:12",
         .params = {"2", "long"},
         .expected = "long right"},
        {.op = "extract",
         .where = "6:5",
         .params = {"7:15", "advance"},
         .expected = "advance(&first, &input);"},
    }};
    for (const Operation &o : operations) {
        Array<const char *> params;
        for (const char *p : o.params) {
            if (p)
                params.add() = p;
        }
        /* (the parameters one to three, as the call takes a list) */
        char *changed = nullptr;
        if (params.n == 0)
            changed = vref_step(dir, "sample.c", sample_source, o.op, o.where,
                                {}, false, &why);
        else if (params.n == 1)
            changed = vref_step(dir, "sample.c", sample_source, o.op, o.where,
                                {params[0]}, false, &why);
        else if (params.n == 2)
            changed = vref_step(dir, "sample.c", sample_source, o.op, o.where,
                                {params[0], params[1]}, false, &why);
        else
            changed = vref_step(dir, "sample.c", sample_source, o.op, o.where,
                                {params[0], params[1], params[2]}, false, &why);
        if (why)
            return why;
        if (!strstr(changed, o.expected))
            return text_format("%s: no \"%s\" in\n%s", o.op, o.expected,
                               changed);
        why = compile_and_run(dir, o.op, {"sample.c"}, false);
        if (why)
            return text_format("%s: %s", o.op, why);
    }
    const char *shadow =
        "int n;\nint f(int n) {\n    { int n = 4; n++; }\n    return n;\n}\n";
    char *refs =
        vref_step(dir, "sample.c", shadow, "refs", "2:11", {}, false, &why);
    if (why)
        return why;
    if (strcmp(refs, "sample.c:2:11\nsample.c:4:12\n"))
        return text_format("refs: %s", refs);
    struct Refusal {
        const char *op, *where, *first, *second;
        const char *source;
    };
    char *with_side_effect =
        replace_all(sample_source, "3, 9);", "3, first++);");
    char *with_address =
        text_format("%svoid *addr = (void *)&mix;\n", sample_source);
    const std::array<Refusal, 8> refusals = {{
        {.op = "rename",
         .where = "3:20",
         .first = "first",
         .second = nullptr,
         .source = sample_source},
        {.op = "rename",
         .where = "3:20",
         .first = "while",
         .second = nullptr,
         .source = sample_source},
        {.op = "delete-var",
         .where = "4:9",
         .first = nullptr,
         .second = nullptr,
         .source = sample_source},
        {.op = "remove-param",
         .where = "2:12",
         .first = "1",
         .second = nullptr,
         .source = sample_source},
        {.op = "remove-param",
         .where = "2:12",
         .first = "3",
         .second = nullptr,
         .source = with_side_effect},
        {.op = "swap-param",
         .where = "2:12",
         .first = "1",
         .second = "2",
         .source = with_address},
        {.op = "extract",
         .where = "6:5",
         .first = "8:28",
         .second = "helper",
         .source = sample_source},
        {.op = "rename",
         .where = "2:11",
         .first = "x2",
         .second = nullptr,
         .source =
             "#define BOTH(x) (#x, x)\nint f(int p) { return BOTH(p); }\n"},
    }};
    for (const Refusal &r : refusals) {
        if (!r.first)
            vref_step(dir, "sample.c", r.source, r.op, r.where, {}, true, &why);
        else if (!r.second)
            vref_step(dir, "sample.c", r.source, r.op, r.where, {r.first}, true,
                      &why);
        else
            vref_step(dir, "sample.c", r.source, r.op, r.where,
                      {r.first, r.second}, true, &why);
        if (why)
            return text_format("refusal %s %s: %s", r.op, r.where, why);
    }
    return nullptr;
}

char *case_recipe_pair_columns(const char *dir)
{
    char *why = nullptr;
    char *fixtures = text_format("%s/src/test/vref", context.root);
    char *source = file_read(fixtures, "pair-columns.c");
    char *recipe = text_format("%s/pair-columns.toml", fixtures);
    if (!source)
        return text_dup("no pair-columns.c");
    char *changed =
        vref_step(dir, "columns.c", source, "recipe", recipe, {}, false, &why);
    if (why)
        return why;
    if (!strstr(changed, "right[row] = pairs[row].second;"))
        return text_format("recipe: not rewritten:\n%s", changed);
    why = compile_and_run(dir, "columns", {"columns.c"}, false);
    if (why)
        return why;
    const std::array<std::array<const char *, 2>, 3> mutations = {{
        {"limit * 2", "limit * 3"},
        {"xs[used]", "xs /* keep */ [used]"},
        {"free(xs);", "int old = xs[0]; free(xs);"},
    }};
    for (const auto &m : mutations) {
        vref_step(dir, "columns.c", replace_all(source, m[0], m[1]), "recipe",
                  recipe, {}, true, &why);
        if (why)
            return text_format("the recipe must refuse %s -> %s: %s", m[0],
                               m[1], why);
    }
    return nullptr;
}

char *case_recipe_guards(const char *dir)
{
    char *why = nullptr;
    const char *header = "within = \"int f ( int p ) {\"\n";
    struct Guard {
        const char *source, *rules;
    };
    const std::array<Guard, 4> guards = {{
        {.source = "int f(int p) { return p; }",
         .rules = "[ [rule] ]"}, /* invalid TOML */
        {.source = "int f(int p) { return p; }",
         .rules = "[[rule]]\nmatch=\"return @p\"\nreplace=\"return "
                  "p\"\n[[rule]]\nmatch=\"return @p\"\nreplace=\"return p\"\n"},
        {.source = "int f(int p) { { int p=1; } return p; }",
         .rules = "[[rule]]\nmatch=\"return @p\"\nreplace=\"return 0\""},
        {.source = "#define F(x) (x)\nint f(int p) { return F(p); }",
         .rules = "[[rule]]\nmatch=\"( p )\"\nreplace=\"(1)\""},
    }};
    int n = 0;
    for (const Guard &g : guards) {
        file_write(dir, "bad.toml", text_format("%s%s", header, g.rules));
        vref_step(dir, "guard.c", g.source, "recipe",
                  text_format("%s/bad.toml", dir), {}, true, &why);
        if (why)
            return text_format("guard %d: %s", n, why);
        n++;
    }
    return nullptr;
}

char *case_recipe_outline(const char *dir)
{
    char *why = nullptr;
    char *outline = text_format("%s/outline.toml", dir);
    file_write(dir, "outline.toml",
               "within = \"static int fill ( Box * p ) {\"\n[outline_if]\n"
               "match = \"if ( @p -> n ) {\"\nname = \"increment\"\nparameters "
               "= [\"p\"]\n");
    const char *source =
        "typedef struct { int n; } Box;\n"
        "static int fill(Box *p)\n"
        "{\n"
        "    if (p->n) {\n"
        "        int prior = p->n;\n"
        "        for (int i = 0; i < 2; ++i)\n"
        "            p->n += prior;\n"
        "    }\n"
        "    return p->n;\n"
        "}\n"
        "int main(void) { Box b = {2}; return fill(&b) != 6; }\n";
    char *changed =
        vref_step(dir, "outline.c", source, "recipe", outline, {}, false, &why);
    if (why)
        return why;
    if (!strstr(changed, "static void increment(Box *p)") ||
        !strstr(changed, "if (p->n)\n        increment(p);"))
        return text_format("outline: not rewritten:\n%s", changed);
    why = compile_and_run(dir, "outline", {"outline.c"}, false);
    if (why)
        return why;
    for (const char *blocked : {"return 1;", "p = 0;", "goto out;"}) {
        char *bad = replace_all(
            source,
            "int prior =", text_format("%s\n        int prior =", blocked));
        bad = replace_all(bad, "    return p->n;", "out: return p->n;");
        vref_step(dir, "outline.c", bad, "recipe", outline, {}, true, &why);
        if (why)
            return text_format("blocked %s: %s", blocked, why);
    }
    char *bad = replace_all(source, "    if (p->n)",
                            "    int extra = 1;\n    if (p->n)");
    bad = replace_all(bad, "+= prior", "+= extra");
    vref_step(dir, "outline.c", bad, "recipe", outline, {}, true, &why);
    if (why)
        return text_format("a local the block reads: %s", why);
    file_write(dir, "outline.toml",
               "within = \"int f ( int n ) {\"\n[outline_if]\n"
               "match = \"if ( @count ) {\"\nname = \"status\"\nparameters = "
               "[\"count\", \"p\"]\n"
               "return_status = true\n");
    const char *status_source =
        "int f(int n) {\n"
        "    int count = n;\n"
        "    int *p = &n;\n"
        "    if (count) {\n"
        "        if (*p < 0)\n"
        "            return 1;\n"
        "        return 0;\n"
        "    }\n"
        "    return 2;\n"
        "}\n"
        "int main(void) { return f(-1) != 1 || f(1) != 0 || f(0) != 2; }\n";
    changed = vref_step(dir, "status.c", status_source, "recipe", outline, {},
                        false, &why);
    if (why)
        return why;
    if (!strstr(changed, "return status(count, p);"))
        return text_format("status: not rewritten:\n%s", changed);
    why = compile_and_run(dir, "status", {"status.c"}, false);
    if (why)
        return why;
    for (const char *replacement :
         {"if (*p) return 0;", "count++; return 0;"}) {
        char *mutated = text_dup(status_source);
        const char *at = strstr(mutated, "return 0;");
        mutated = text_format("%.*s%s%s", static_cast<int>(at - mutated),
                              mutated, replacement, at + strlen("return 0;"));
        vref_step(dir, "status.c", mutated, "recipe", outline, {}, true, &why);
        if (why)
            return text_format("status %s: %s", replacement, why);
    }
    return nullptr;
}

constexpr const char *box_header =
    "#pragma once\n"
    "template <typename T> struct Box {\n"
    "    Box() = default;\n"
    "    explicit Box(T v) : value(v) {}\n"
    "    ~Box() {}\n"
    "    T get() const;\n"
    "    T value{};\n"
    "};\n"
    "template <typename T> T Box<T>::get() const { return value; }\n"
    "using IntBox = Box<int>;\n";
constexpr const char *a_source =
    "#include \"box.h\"\n"
    "int a() { Box<int> b(4); IntBox c(2); return b.get() + c.value; }\n";
constexpr const char *b_source = "#include \"box.h\"\n"
                                 "struct Holder : Box<long> {};\n"
                                 "int a();\n"
                                 "int main() { Holder h; h.value = 1; return "
                                 "a() + static_cast<int>(h.get()) != 7; }\n";

struct ThreeFiles {
    const char *header, *a, *b;
};

/* vref rename-symbol box.h WHERE NAME over a.cpp and b.cpp (their commands carry CMake's PCH options, which
   the bindings run must drop): the patch applied, null with *why when it
   failed or, with FAIL, did not refuse cleanly */
bool rename_cxx(const char *dir, const ThreeFiles &files, const char *where,
                const char *name, bool fail, char **why)
{
    file_write(dir, "box.h", files.header);
    file_write(dir, "a.cpp", files.a);
    file_write(dir, "b.cpp", files.b);
    file_write(dir, "clang.pch",
               "CPCH, not vcc's image"); /* what clang wrote */
    char *commands = text_dup("[");
    const char *separator = "";
    for (const char *tu : {"a.cpp", "b.cpp"}) {
        commands = text_format("%s%s{\"directory\": \"%s\", \"file\": "
                               "\"%s/%s\", \"arguments\": [\"clang++\", "
                               "\"-x\", \"c++\", \"-std=c++20\", \"-c\", "
                               "\"-Xclang\", \"-include-pch\", \"-Xclang\", "
                               "\"missing.pch\", "
                               "\"%s\", \"-o\", \"%s.o\"]}",
                               commands, separator, dir, dir, tu, tu, tu);
        separator = ", ";
    }
    file_write(dir, "compile_commands.json", text_format("%s]", commands));
    Array<char *> argv;
    argv.add() = text_format("%s/vref", context.build);
    for (const char *a : {"rename-symbol", "box.h", where, name, "--commands",
                          "compile_commands.json"})
        argv.add() = text_dup(a);
    Outcome r = program_run(dir, argv);
    if ((r.status != 0) != fail) {
        *why = text_format("rename-symbol %s %s: status %d: %s", where, name,
                           r.status, r.err);
        return false;
    }
    if (strcmp(file_read(dir, "box.h"), files.header) ||
        strcmp(file_read(dir, "a.cpp"), files.a) ||
        strcmp(file_read(dir, "b.cpp"), files.b)) {
        *why = text_dup("rename-symbol changed a file itself");
        return false;
    }
    if (fail) {
        if (*r.out || strstr(r.err, "Traceback")) {
            *why = text_format("refusal with output or a traceback: %s%s",
                               r.out, r.err);
            return false;
        }
        return true;
    }
    *why = patch_apply(dir, r.out);
    return !*why;
}

/* the word WORD (not a part of a longer name) is in TEXT */
bool has_word(const char *text, const char *word)
{
    size_t n = strlen(word);
    for (const char *at = text; (at = strstr(at, word)); at++) {
        bool before =
            at == text ||
            !(isalnum(static_cast<unsigned char>(at[-1])) || at[-1] == '_');
        bool after =
            !(isalnum(static_cast<unsigned char>(at[n])) || at[n] == '_');
        if (before && after)
            return true;
    }
    return false;
}

char *case_rename_symbol_cxx(const char *dir)
{
    char *why = nullptr;
    const ThreeFiles files = {
        .header = box_header, .a = a_source, .b = b_source};
    if (!rename_cxx(dir, files, "2:30", "Crate", false, &why))
        return why;
    char *header = file_read(dir, "box.h");
    char *a = file_read(dir, "a.cpp");
    char *b = file_read(dir, "b.cpp");
    if (has_word(header, "Box") || has_word(a, "Box") || has_word(b, "Box"))
        return text_format("a Box is left:\n%s%s%s", header, a, b);
    if (!strstr(header, "template <typename T> T Crate<T>::get()") ||
        !strstr(header, "~Crate()") ||
        !strstr(b, "struct Holder : Crate<long>"))
        return text_format("not renamed everywhere:\n%s%s", header, b);
    why = compile_and_run(dir, "crate", {"a.cpp", "b.cpp"}, true);
    if (why)
        return why;
    /* refused: a macro names it, the new name is another entity's */
    char *macro_a = replace_all(a_source, "int a() {",
                                "#define MAKE Box<int>\nint a() { MAKE m;");
    const ThreeFiles macro = {
        .header = box_header, .a = macro_a, .b = b_source};
    if (!rename_cxx(dir, macro, "2:30", "Crate", true, &why))
        return text_format("macro: %s", why);
    if (!rename_cxx(dir, files, "2:30", "a", true, &why))
        return text_format("clash: %s", why);
    /* a template no translation unit instantiates is analysed with its own parameters as arguments: its use
       of the class is renamed too */
    char *wider = text_format(
        "%stemplate <class U> int unused(U u) { Box<U> b(u); return 0; }\n",
        box_header);
    const ThreeFiles uninstantiated = {
        .header = wider, .a = a_source, .b = b_source};
    if (!rename_cxx(dir, uninstantiated, "2:30", "Crate", false, &why))
        return text_format("uninstantiated: %s", why);
    if (!strstr(file_read(dir, "box.h"), "Crate<U> b(u)"))
        return text_format("the uninstantiated template keeps its Box:\n%s",
                           file_read(dir, "box.h"));
    return nullptr;
}

struct CaseEntry {
    const char *name;
    char *(*run)(const char *dir);
};

const std::array<CaseEntry, 5> entries = {{
    {.name = "c-single-file", .run = case_c_single_file},
    {.name = "recipe-pair-columns", .run = case_recipe_pair_columns},
    {.name = "recipe-guards", .run = case_recipe_guards},
    {.name = "recipe-outline", .run = case_recipe_outline},
    {.name = "rename-symbol-cxx", .run = case_rename_symbol_cxx},
}};

char *judge_vref(void *, int index)
{
    const char *name = context.cases.names[index];
    for (const CaseEntry &e : entries) {
        if (strcmp(e.name, name))
            continue;
        char *dir = work_directory_make(name);
        if (!dir)
            return text_dup("no work directory");
        return e.run(dir);
    }
    return text_dup("unknown case");
}

int run_vref(const Host &h, const Options &o)
{
    context.host = h;
    context.options = o;
    context.root = text_dup(h.source_root);
    std::array<char, 4096> self = {};
    ssize_t length = readlink("/proc/self/exe", self.data(), self.size() - 1);
    if (length > 0) {
        char *slash = strrchr(self.data(), '/');
        if (slash)
            *slash = 0;
    }
    context.build = text_dup(self.data());
    mkdir(o.out_directory, 0777);
    context.options.out_directory = realpath(
        o.out_directory, nullptr); /* (programs run in other directories) */
    context.cases.suite = "vref";
    context.cases.judge = judge_vref;
    bool built = !access(text_format("%s/vref", context.build), X_OK) &&
                 !access(text_format("%s/vref-lib/v++", context.build), X_OK);
    for (const CaseEntry &e : entries) {
        if (built)
            context.cases.names.add() = text_dup(e.name);
        else
            context.cases.skipped.add() = text_format(
                "%s: needs the vref build (cmake --build --preset vcc --target "
                "vref)",
                e.name);
    }
    context.cases.forked = true;
    return check_run(&context.cases, o);
}

Suite vref_suite = {.name = "vref",
                    .about =
                        "vref's commands applied and the results run: C "
                        "refactorings, recipes, rename-symbol "
                        "over C++ translation units (needs the vref build)",
                    .run = run_vref};
SuiteRegistration vref_registration(&vref_suite);

} // namespace

} // namespace vtest_suite
