/*
 * The tail-controls suite: sibling-call flags and attributes survive mixed shared-header batch jobs.  Twelve
 * compiles of one source that includes a shared header, with different -O and -f[no-]optimize-sibling-calls
 * flags, run one after the other in one process (as `v++ --batch` does; the header's declarations are
 * cached between them, with VCC_DR=0 and with =1, the replay of the declaration cache); the assembly of each
 * must show a tail call (or not) as its flags say, and the attributes not_tail_called, disable_tail_calls and
 * returns_twice must not be lost across redeclarations or the cache.  x86-64 and arm64, no runner needed.
 */
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include "regex.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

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
    {.flags = {"-O0"}, .flag_count = 1, .tail = false},
    {.flags = {"-O1"}, .flag_count = 1, .tail = true},
    {.flags = {"-O2"}, .flag_count = 1, .tail = true},
    {.flags = {"-O3"}, .flag_count = 1, .tail = true},
    {.flags = {"-O2", "-fno-optimize-sibling-calls"},
     .flag_count = 2,
     .tail = false},
    {.flags = {"-O2", "-fno-optimize-sibling-calls",
               "-foptimize-sibling-calls"},
     .flag_count = 3,
     .tail = true},
    {.flags = {"-O2", "-foptimize-sibling-calls",
               "-fno-optimize-sibling-calls"},
     .flag_count = 3,
     .tail = false},
    {.flags = {"-fno-optimize-sibling-calls", "-O2"},
     .flag_count = 2,
     .tail = false},
    {.flags = {"-foptimize-sibling-calls", "-O0"},
     .flag_count = 2,
     .tail = false},
    {.flags = {"-O2", "-fno-optimize-sibling-calls", "-O3"},
     .flag_count = 3,
     .tail = false},
    {.flags = {"-O0", "-foptimize-sibling-calls", "-O2"},
     .flag_count = 3,
     .tail = true},
    {.flags = {"-O2", "-fno-optimize-sibling-calls", "-foptimize-sibling-calls",
               "-fno-optimize-sibling-calls"},
     .flag_count = 4,
     .tail = false},
}};

struct TailContext {
    char *root = nullptr;
};

Host suite_host;
FixtureRef<TailContext> workspace;

const char *workspace_up(FixtureFrame &, TailContext &c)
{
    c.root = text_dup(suite_host.source_root);
    return nullptr;
}

bool body_matches(const char *body, const char *pattern)
{
    const char *why = nullptr;
    Regex *r = regex_compile(pattern, &why);
    return r && regex_search(r, body, strlen(body));
}

char *check_assembly(const char *assembly, bool tail)
{
    char *plain = asm_function_body(assembly, "ctl_plain");
    if (!plain)
        return text_dup("missing function ctl_plain");
    const char *transfer = R"(\b(?:callq?|bl)\s+ctl_callee\b)";
    if (tail)
        transfer = R"(\b(?:jmpq?|b)\s+ctl_callee\b)";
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
        {.name = "ctl_disabled_gnu", .callee = "ctl_callee"},
        {.name = "ctl_disabled_ns", .callee = "ctl_callee"},
        {.name = "ctl_twice_caller", .callee = "ctl_callee"},
        {.name = "ctl_notail_gnu_use", .callee = "ctl_notail_gnu"},
        {.name = "ctl_notail_ns_use", .callee = "ctl_notail_ns"},
        {.name = "ctl_twice_use", .callee = "ctl_twice_callee"},
    }};
    for (const Negative &n : negatives) {
        char *text = asm_function_body(assembly, n.name);
        if (!text)
            return text_format("missing function %s", n.name);
        char *pattern = text_format(R"(\b(?:callq?|bl)\s+%s\b)", n.callee);
        bool ok = body_matches(text, pattern);
        if (!ok)
            return text_format(
                "%s: attribute lost across redeclaration or cache\n%s", n.name,
                text);
    }
    return nullptr;
}

char *judge_tail(void *, const Instance &instance)
{
    const TailContext *c = &instance.get(workspace);
    char *name = text_dup(instance.value("target"));
    bool replay = !strcmp(instance.value("replay"), "1");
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
    setenv("VCC_DR", "0", 1);
    if (replay)
        setenv("VCC_DR", "1", 1);
    setenv("VCC_DR_GAIN", "0", 1);
    char *problem = nullptr;
    for (int i = 0; i < 12 && !problem; i++) {
        const Variant &v = variants[static_cast<size_t>(i)];
        common::vector<char *> args;
        args.push_back(text_format("--target=%s", name));
        args.push_back(text_dup("-std=c23"));
        args.push_back(text_dup("-ffreestanding"));
        args.push_back(text_dup("-fno-stack-protector"));
        for (int k = 0; k < v.flag_count; k++)
            args.push_back(text_dup(v.flags[static_cast<size_t>(k)]));
        args.push_back(text_dup("-S"));
        args.push_back(text_dup(source));
        args.push_back(text_dup("-o"));
        args.push_back(text_dup("-"));
        char *diagnostics = nullptr, *assembly = nullptr;
        int status =
            compile_capture(made, args.data(), static_cast<int>(args.size()),
                            &diagnostics, &assembly);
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
    if (!port::tree_remove(made))
        fprintf(stderr, "cannot remove %s\n", made);
    return problem;
}

int run_tail(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<TailContext, workspace_up>(
        "workspace", FixtureSuite);
    collector.test("tail")
        .parametrize("target", {"x86_64-linux-gnu", "aarch64-linux-gnu"})
        .parametrize("replay", {"0", "1"})
        .uses({workspace});
    /* (the environment and the declaration cache are the child's: each case is forked) */
    return collector_run("tail-controls", collector, judge_tail, nullptr, o,
                         true);
}

Suite tail_suite = {.name = "tail-controls",
                    .about = "sibling-call flags and attributes across batch "
                             "jobs and the declaration cache",
                    .run = run_tail};
SuiteRegistration tail_registration(&tail_suite);

} // namespace

} // namespace vtest_suite
