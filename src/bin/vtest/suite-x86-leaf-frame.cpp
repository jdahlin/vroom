/*
 * Frame-free x86-64 leaves (src/test/x86-leaf-frame/leaf.c): the option policy (-fomit-frame-pointer and its
 * negation, the last wins, -O0 keeps frames), the conservative exclusions (frame and return address, aligned locals,
 * setjmp, alloca, interrupts, stack protector, VCC_NOOPT), prefix hardening with frameless CFI, and each variant run
 * natively.  Not kept from the Python: the mixed-policy declaration-cache replay through `v++ --batch`, the signal
 * unwinding probe, llvm-dwarfdump --verify.
 */
#include "check.h"
#include "collector.h"
#include "native.h"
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

struct Variant {
    const char *name;
    std::array<const char *, 3> flags;
    bool omit;
};

const std::array<Variant, 9> variants = {{
    {.name = "O0", .flags = {"-O0", "", ""}, .omit = false},
    {.name = "O1", .flags = {"-O1", "", ""}, .omit = true},
    {.name = "O2", .flags = {"-O2", "", ""}, .omit = true},
    {.name = "O3", .flags = {"-O3", "", ""}, .omit = true},
    {.name = "no-cfi",
     .flags = {"-O2", "-fno-asynchronous-unwind-tables", ""},
     .omit = true},
    {.name = "O0-explicit",
     .flags = {"-O0", "-fomit-frame-pointer", ""},
     .omit = true},
    {.name = "keep",
     .flags = {"-O2", "-fno-omit-frame-pointer", ""},
     .omit = false},
    {.name = "last-omit",
     .flags = {"-O2", "-fno-omit-frame-pointer", "-fomit-frame-pointer"},
     .omit = true},
    {.name = "last-keep",
     .flags = {"-O2", "-fomit-frame-pointer", "-fno-omit-frame-pointer"},
     .omit = false},
}};

/* the fixture: where the probes are made (fixture.h) */
struct Context {
    Host host = {};
    char *root = nullptr, *work = nullptr;
};

Host suite_host; /* (the suite's host: the setup of `workspace` reads it) */
FixtureRef<Context> workspace;

const char *workspace_up(FixtureFrame &, Context &c)
{
    c.host = suite_host;
    c.root = text_dup(suite_host.source_root);
    mkdir(text_format("%s/build", c.root), 0777);
    c.work = text_format("%s/build/vtest-x86-leaf-frame", c.root);
    mkdir(c.work, 0777);
    return nullptr;
}

bool framed(const char *text)
{
    return regex_search(regex_compile(R"(\bpushq\s+%rbp\b)", nullptr), text,
                        strlen(text));
}

/* -S of the probe with flags (and the environment as set), the text in *assembly */
char *assemble(const Context *c, const char *name, const char *const *flags,
               int flag_count, char **assembly)
{
    common::vector<char *> a;
    a.push_back(text_dup("--target=x86_64-linux-gnu"));
    for (int i = 0; i < flag_count; i++)
        if (*flags[i])
            a.push_back(text_dup(flags[i]));
    a.push_back(text_dup("-S"));
    a.push_back(text_format("%s/src/test/x86-leaf-frame/leaf.c", c->root));
    a.push_back(text_dup("-o"));
    char *out = text_format("%s/%s.s", c->work, name);
    a.push_back(out);
    char *err = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        nullptr))
        return text_format("%s: %.400s", name, text_or_empty(err));
    size_t n = 0;
    *assembly = file_text(out, &n);
    return nullptr;
}

char *function(const char *text, const char *name, char **why)
{
    char *body = asm_function_body(text, name);
    if (!body)
        *why = text_format("missing function %s", name);
    return body;
}

char *check_variant(const Context *c, const Variant &v)
{
    char *text = nullptr;
    char *why = assemble(c, v.name, v.flags.data(), 3, &text);
    if (why)
        return why;
    for (const char *f :
         {"fl_literal", "fl_empty", "fl_callee", "fl_other_literal"}) {
        char *body = function(text, f, &why);
        if (!body)
            return why;
        if (framed(body) == v.omit)
            return text_format("%s: wrong frame policy for %s", v.name, f);
    }
    /* VIR reads stack arguments from %rsp and aligns calls with subq */
    const std::array<const char *, 5> loose = {
        "fl_parameter", "fl_stack", "fl_call", "fl_raw", "fl_clobber"};
    for (const char *f : loose) {
        char *body = function(text, f, &why);
        if (!body)
            return why;
        if (v.omit && framed(body))
            return text_format("%s: VIR kept a frame in %s", v.name, f);
        if (!v.omit && !framed(body))
            return text_format("%s: required frame omitted in %s", v.name, f);
    }
    for (const char *f : {"fl_frame", "fl_return", "fl_aligned", "fl_setjmp",
                          "fl_alloca", "fl_interrupt"}) {
        char *body = function(text, f, &why);
        if (!body)
            return why;
        if (!framed(body))
            return text_format("%s: required frame omitted in %s", v.name, f);
    }
    /* the program, run natively */
    char *obj = text_format("%s/%s.o", c->work, v.name);
    common::vector<char *> a;
    a.push_back(text_dup("--target=x86_64-linux-gnu"));
    a.push_back(text_dup("-c"));
    a.push_back(text_format("%s/%s.s", c->work, v.name));
    a.push_back(text_dup("-o"));
    a.push_back(obj);
    char *err = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        nullptr))
        return text_format("assemble: %.300s", text_or_empty(err));
    NativeResult r = native_link_and_run(c->host, c->work, v.name, &obj, 1,
                                         nullptr, 0, false);
    if (r.why)
        return r.why;
    if (r.exit_code)
        return text_format("%s: exit %d", v.name, r.exit_code);
    return nullptr;
}

char *check_extras(const Context *c, int which)
{
    char *text = nullptr, *why = nullptr;
    if (which ==
        0) { /* the compiler-wide optimization bypass keeps its frame */
        setenv("VCC_NOOPT", "1", 1);
        const std::array<const char *, 1> flags = {"-O2"};
        why = assemble(c, "noopt", flags.data(), 1, &text);
        unsetenv(
            "VCC_NOOPT"); /* (no fork on Windows: the next case runs in this process) */
        if (why)
            return why;
        char *body = function(text, "fl_literal", &why);
        if (!body)
            return why;
        if (!framed(body))
            return text_dup("VCC_NOOPT did not retain its frame");
        return nullptr;
    }
    if (which ==
        1) { /* prefix hardening stays before the first instruction, frameless CFA */
        const std::array<const char *, 6> flags = {
            "-O2",
            "-g",
            "-fasynchronous-unwind-tables",
            "-fcf-protection=branch",
            "-fpatchable-function-entry=5,2",
            ""};
        why = assemble(c, "hardening", flags.data(), 6, &text);
        if (why)
            return why;
        char *literal = function(text, "fl_literal", &why);
        if (!literal)
            return why;
        int nops = 0;
        for (const char *p = literal; (p = strstr(p, "\tnop\n")); p++)
            nops++;
        if (framed(literal) || nops != 3 || !strstr(literal, "\tendbr64\n"))
            return text_dup("hardening prefix or frame policy changed");
        if (!strstr(literal, ".cfi_startproc") ||
            !strstr(literal, ".cfi_endproc") || !strstr(literal, ".loc"))
            return text_dup("missing frameless CFI/debug directives");
        return nullptr;
    }
    /* even a literal-only function keeps the canary's frame */
    const std::array<const char *, 2> flags = {"-O2", "-fstack-protector-all"};
    why = assemble(c, "canary", flags.data(), 2, &text);
    if (why)
        return why;
    char *body = function(text, "fl_literal", &why);
    if (!body)
        return why;
    if (!framed(body))
        return text_dup("stack-protector frame omitted");
    return nullptr;
}

char *judge(void *, const Instance &instance)
{
    const Context *c = &instance.get(workspace);
    if (!strcmp(instance.test, "variant")) {
        for (const Variant &v : variants)
            if (!strcmp(v.name, instance.value("name")))
                return check_variant(c, v);
        return text_dup("no such variant");
    }
    if (!strcmp(instance.test, "noopt"))
        return check_extras(c, 0);
    if (!strcmp(instance.test, "hardening"))
        return check_extras(c, 1);
    return check_extras(c, 2);
}

int run_suite(const Host &h, const Options &o)
{
    if (!host_has_runtime(h)) {
        fprintf(stderr, "x86-leaf-frame: needs x86-64 Linux with glibc\n");
        return 0;
    }
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    Test &variant = collector.test("variant");
    variant.parametrize("name",
                        {"O0", "O1", "O2", "O3", "no-cfi", "O0-explicit",
                         "keep", "last-omit", "last-keep"});
    variant.uses({workspace});
    collector.test("noopt").uses({workspace});
    collector.test("hardening").uses({workspace});
    collector.test("stack-protector").uses({workspace});
    return collector_run("x86-leaf-frame", collector, judge, nullptr, o, true);
}

Suite leaf_suite = {
    .name = "x86-leaf-frame",
    .covers = "src/arch/x64 src/test/x86-leaf-frame",
    .about = "frame-free x86-64 leaves: policy, exclusions, CFI, runtime",
    .run = run_suite};
SuiteRegistration leaf_registration(&leaf_suite);

} // namespace

} // namespace vtest_suite
