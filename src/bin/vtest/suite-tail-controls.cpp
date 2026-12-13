/*
 * The tail-controls suite: sibling-call flags and attributes survive mixed shared-header batch jobs.  Twelve
 * compiles of one source that includes a shared header, with different -O and -f[no-]optimize-sibling-calls
 * flags, run one after the other in one process (as vccd and `vpp --batch` do; the header's declarations are
 * cached between them, with VCC_DR=0 and with =1, the replay of the declaration cache); the assembly of each
 * must show a tail call (or not) as its flags say, and the attributes not_tail_called, disable_tail_calls and
 * returns_twice must not be lost across redeclarations or the cache.  x86-64 and arm64, no runner needed.
 */
#include "check.h"
#include "regex.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

const char *const header_text =
    "#ifndef TC_CONTROL_HEADER\n"
    "#define TC_CONTROL_HEADER\n"
    "extern int ctl_callee(int);\n"
    "__attribute__((__not_tail_called__)) int ctl_notail_gnu(int);\n"
    "int ctl_notail_gnu(int);\n"
    "[[clang::not_tail_called]] int ctl_notail_ns(int);\n"
    "int ctl_notail_ns(int);\n"
    "__attribute__((__returns_twice__)) int ctl_twice_callee(int);\n"
    "int ctl_twice_callee(int);\n"
    "__attribute__((noinline)) int ctl_plain(int a) { return ctl_callee(a); }\n"
    "__attribute__((__disable_tail_calls__)) int ctl_disabled_gnu(int);\n"
    "__attribute__((noinline)) int ctl_disabled_gnu(int a) { return "
    "ctl_callee(a); }\n"
    "[[clang::disable_tail_calls]] int ctl_disabled_ns(int);\n"
    "__attribute__((noinline)) int ctl_disabled_ns(int a) { return "
    "ctl_callee(a); }\n"
    "__attribute__((__returns_twice__)) int ctl_twice_caller(int);\n"
    "__attribute__((noinline)) int ctl_twice_caller(int a) { return "
    "ctl_callee(a); }\n"
    "__attribute__((noinline)) int ctl_notail_gnu_use(int a) { return "
    "ctl_notail_gnu(a); }\n"
    "__attribute__((noinline)) int ctl_notail_ns_use(int a) { return "
    "ctl_notail_ns(a); }\n"
    "__attribute__((noinline)) int ctl_twice_use(int a) { return "
    "ctl_twice_callee(a); }\n"
    "#endif\n";

struct Variant {
    std::array<const char *, 4> flags;
    int flag_count;
    bool tail;
};

const std::array<Variant, 12> variants = {{
    {{"-O0"}, 1, false},
    {{"-O1"}, 1, true},
    {{"-O2"}, 1, true},
    {{"-O3"}, 1, true},
    {{"-O2", "-fno-optimize-sibling-calls"}, 2, false},
    {{"-O2", "-fno-optimize-sibling-calls", "-foptimize-sibling-calls"},
     3,
     true},
    {{"-O2", "-foptimize-sibling-calls", "-fno-optimize-sibling-calls"},
     3,
     false},
    {{"-fno-optimize-sibling-calls", "-O2"}, 2, false},
    {{"-foptimize-sibling-calls", "-O0"}, 2, false},
    {{"-O2", "-fno-optimize-sibling-calls", "-O3"}, 3, false},
    {{"-O0", "-foptimize-sibling-calls", "-O2"}, 3, true},
    {{"-O2", "-fno-optimize-sibling-calls", "-foptimize-sibling-calls",
      "-fno-optimize-sibling-calls"},
     4,
     false},
}};

struct TailContext {
    char *root = nullptr;
    CheckCases cases = {};
};

TailContext tail_context;

/* the text of function NAME in the assembly: after its label up to its .size line; null when missing */
char *function_body(const char *assembly, const char *name)
{
    char *label = text_format("\n%s:", name);
    const char *at = strstr(assembly, label);
    free(label);
    if (!at)
        return nullptr;
    const char *start = strchr(at + 1, '\n');
    if (!start)
        return nullptr;
    start++;
    const char *end = nullptr;
    for (const char *line = start; *line;) {
        const char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (!strncmp(p, ".size", 5) && (p[5] == ' ' || p[5] == '\t')) {
            p += 5;
            while (*p == ' ' || *p == '\t')
                p++;
            size_t n = strlen(name);
            if (!strncmp(p, name, n)) {
                const char *q = p + n;
                while (*q == ' ' || *q == '\t')
                    q++;
                if (*q == ',') {
                    end = line;
                    break;
                }
            }
        }
        const char *next = strchr(line, '\n');
        if (!next)
            break;
        line = next + 1;
    }
    if (!end)
        return nullptr;
    auto length = static_cast<size_t>(end - start);
    char *copy = static_cast<char *>(malloc(length + 1));
    memcpy(copy, start, length);
    copy[length] = 0;
    return copy;
}

bool body_matches(const char *body, const char *pattern)
{
    const char *why = nullptr;
    Regex *r = regex_compile(pattern, &why);
    return r && regex_search(r, body, strlen(body));
}

char *check_assembly(const char *assembly, bool tail)
{
    char *plain = function_body(assembly, "ctl_plain");
    if (!plain)
        return text_dup("missing function ctl_plain");
    const char *transfer = "\\b(?:callq?|bl)\\s+ctl_callee\\b";
    if (tail)
        transfer = "\\b(?:jmpq?|b)\\s+ctl_callee\\b";
    if (!body_matches(plain, transfer)) {
        const char *want = "ordinary";
        if (tail)
            want = "tail";
        return text_format("ctl_plain: expected %s call\n%s", want, plain);
    }
    struct Negative {
        const char *name, *callee;
    };
    const std::array<Negative, 6> negatives = {{
        {"ctl_disabled_gnu", "ctl_callee"},
        {"ctl_disabled_ns", "ctl_callee"},
        {"ctl_twice_caller", "ctl_callee"},
        {"ctl_notail_gnu_use", "ctl_notail_gnu"},
        {"ctl_notail_ns_use", "ctl_notail_ns"},
        {"ctl_twice_use", "ctl_twice_callee"},
    }};
    for (const Negative &n : negatives) {
        char *text = function_body(assembly, n.name);
        if (!text)
            return text_format("missing function %s", n.name);
        char *pattern = text_format("\\b(?:callq?|bl)\\s+%s\\b", n.callee);
        bool ok = body_matches(text, pattern);
        if (!ok)
            return text_format(
                "%s: attribute lost across redeclaration or cache\n%s", n.name,
                text);
    }
    return nullptr;
}

char *judge_tail(void *context, int index)
{
    auto *c = static_cast<TailContext *>(context);
    char *name = text_dup(c->cases.names[index]); /* TARGET:replay */
    char *colon = strchr(name, ':');
    *colon = 0;
    bool replay = colon[1] == '1';
    std::array<char, 4096> directory = {};
    snprintf(directory.data(), directory.size(), "%s/build/vtest-tail-XXXXXX",
             c->root);
    char *made = mkdtemp(directory.data());
    if (!made) {
        char *build = text_format("%s/build", c->root);
        mkdir(build, 0777);
        free(build);
        made = mkdtemp(directory.data());
    }
    if (!made)
        return text_dup("cannot make a temporary directory");
    char *header = text_format("%s/shared.h", made);
    char *source = text_format("%s/cache.c", made);
    FILE *f = fopen(header, "wb");
    if (f) {
        fputs(header_text, f);
        fclose(f);
    }
    f = fopen(source, "wb");
    if (f) {
        fputs("#include \"shared.h\"\n", f);
        fclose(f);
    }
    setenv("VCC_DR", replay ? "1" : "0", 1);
    setenv("VCC_DR_GAIN", "0", 1);
    char *problem = nullptr;
    for (int i = 0; i < 12 && !problem; i++) {
        const Variant &v = variants[static_cast<size_t>(i)];
        Array<char *> args;
        args.add() = text_format("--target=%s", name);
        args.add() = text_dup("-std=c23");
        args.add() = text_dup("-ffreestanding");
        args.add() = text_dup("-fno-stack-protector");
        for (int k = 0; k < v.flag_count; k++)
            args.add() = text_dup(v.flags[static_cast<size_t>(k)]);
        args.add() = text_dup("-S");
        args.add() = text_dup(source);
        args.add() = text_dup("-o");
        args.add() = text_dup("-");
        char *diagnostics = nullptr, *assembly = nullptr;
        int status =
            compile_capture(made, args.v, args.n, &diagnostics, &assembly);
        if (status) {
            problem = text_format("%s, replay=%d, job=%d: %s", name, replay, i,
                                  diagnostics);
            break;
        }
        char *why = check_assembly(assembly, v.tail);
        if (why)
            problem =
                text_format("%s, replay=%d, job=%d: %s", name, replay, i, why);
    }
    char *clean = text_format("rm -rf '%s'", made);
    if (system(clean))
        fprintf(stderr, "cannot remove %s\n", made);
    return problem;
}

int run_tail(const Host &h, const Options &o)
{
    tail_context.cases.suite = "tail-controls";
    tail_context.root = text_dup(h.source_root);
    for (const char *target : {"x86_64-linux-gnu", "aarch64-linux-gnu"}) {
        tail_context.cases.names.add() = text_format("%s:0", target);
        tail_context.cases.names.add() = text_format("%s:1", target);
    }
    tail_context.cases.judge = judge_tail;
    tail_context.cases.context = &tail_context;
    tail_context.cases.forked =
        true; /* (the environment and the declaration cache are the child's) */
    return check_run(&tail_context.cases, o);
}

Suite tail_suite = {.name = "tail-controls",
                    .about = "sibling-call flags and attributes across batch "
                             "jobs and the declaration cache",
                    .run = run_tail};
SuiteRegistration tail_registration(&tail_suite);

} // namespace

} // namespace vtest_suite
