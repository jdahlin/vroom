/*
 * x86-64 target attributes and AVX ABI: function `target(...)` attributes with always_inline, nested inline
 * targets, 32- and 64-byte vector arguments and aggregates (registers or refused), wide-vector layout, and
 * unnamed wide vectors through variadic calls.  The probes and their expectations are src/test/x86target/probes.txt
 * (clang's verdicts and LLVM signatures, taken once); the variadic programs are linked with clang's callee and
 * caller assembly (src/test/x86target/variadic) and run natively.  The Python's batch/declaration-cache replay of
 * the nested-target probe is not kept.
 */
#include "check.h"
#include "collector.h"
#include "native.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

struct Probe {
    char *name = nullptr;
    char *flags = nullptr;
    char *mode = nullptr;
    char *expect = nullptr;
    Array<char *> checks;
    char *source = nullptr;
};

struct Context {
    Host host = {};
    char *root = nullptr, *work = nullptr;
    Array<Probe> probes;
    Array<char *> variadic; /* "forward-direct:32-vector", ... */
    CheckCases cases = {};
};

Context context;

void parse_probes(Context *c)
{
    size_t n = 0;
    char *text =
        file_text(text_format("%s/src/test/x86target/probes.txt", c->root), &n);
    for (char *at = strstr(text, "\n@@ "); at;) {
        char *record = at + 4;
        char *next = strstr(record, "\n@@ ");
        if (next)
            *next = 0;
        Probe &p = c->probes.add();
        char *line_end = strchr(record, '\n');
        *line_end = 0;
        p.name = record;
        char *body = line_end + 1;
        char *dash = strstr(body, "\n---\n");
        *dash = 0;
        p.source = dash + 5;
        for (char *line = strtok(body, "\n"); line;
             line = strtok(nullptr, "\n")) {
            if (!strncmp(line, "flags", 5))
                p.flags = line + 5;
            else if (!strncmp(line, "mode ", 5))
                p.mode = line + 5;
            else if (!strncmp(line, "expect ", 7))
                p.expect = line + 7;
            else
                p.checks.add() = line;
        }
        at = next;
    }
}

bool write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    fputs(text, f);
    fclose(f);
    return true;
}

char *judge_probe(Context *c, int index, Probe &p)
{
    char *in = text_format("%s/p%d.c", c->work, index);
    char *out = text_format("%s/p%d.s", c->work, index);
    write_file(in, p.source);
    Array<char *> a;
    a.add() = text_dup("--target=x86_64-linux-gnu");
    char *flags = text_dup(text_or_empty(p.flags));
    while (char *f = strsep(&flags, " "))
        a.add() = text_dup(f);
    a.add() = text_dup(p.mode);
    a.add() = in;
    a.add() = text_dup("-o");
    a.add() = out;
    char *err = nullptr;
    int status = compile_capture(c->root, a.v, a.n, &err, nullptr);
    if (!strcmp(p.expect, "ok")) {
        if (status)
            return text_format("rejected: %.400s", text_or_empty(err));
    } else {
        if (!status)
            return text_dup("accepted, expected an error");
        if (!strcmp(p.expect, "error"))
            return nullptr;
        if (!strstr(text_or_empty(err), p.expect + 6))
            return text_format("error without '%s': %.400s", p.expect + 6,
                               text_or_empty(err));
        return nullptr;
    }
    for (int i = 0; i < p.checks.n; i++) {
        size_t n = 0;
        char *assembly = file_text(out, &n);
        bool has = strstr(assembly, strchr(p.checks[i], ' ') + 1) != nullptr;
        bool wants = !strncmp(p.checks[i], "asm-has", 7);
        if (has != wants)
            return text_format("%s failed", p.checks[i]);
    }
    return nullptr;
}

/* S (assembly text or C source) to an object: C goes -S first when mode_c */
char *to_object(const Context *c, Array<char *> *flags, const char *input,
                const char *object)
{
    Array<char *> a;
    a.add() = text_dup("--target=x86_64-linux-gnu");
    for (int i = 0; i < flags->n; i++)
        a.add() = (*flags)[i];
    a.add() = text_dup("-c");
    a.add() = text_dup(input);
    a.add() = text_dup("-o");
    a.add() = text_dup(object);
    char *err = nullptr;
    if (compile_capture(c->root, a.v, a.n, &err, nullptr))
        return text_format("%s: %.400s", input, text_or_empty(err));
    return nullptr;
}

char *c_to_assembly(const Context *c, const char *feature, const char *input,
                    const char *output)
{
    Array<char *> a;
    a.add() = text_dup("--target=x86_64-linux-gnu");
    a.add() = text_format("-m%s", feature);
    a.add() = text_dup("-O0");
    a.add() = text_dup("-S");
    a.add() = text_dup(input);
    a.add() = text_dup("-o");
    a.add() = text_dup(output);
    char *err = nullptr;
    if (compile_capture(c->root, a.v, a.n, &err, nullptr))
        return text_format("%s: %.400s", input, text_or_empty(err));
    return nullptr;
}

char *judge_variadic(Context *c, int index, const char *name)
{
    /* kind:WIDTH-SHAPE */
    char *copy = text_dup(name);
    char *kind = strsep(&copy, ":");
    char *tag = strsep(&copy, ":");
    const char *feature = "avx512f";
    if (!strncmp(tag, "32", 2))
        feature = "avx";
    char *dir = text_format("%s/src/test/x86target/variadic", c->root);
    Array<char *> none;
    char *why = nullptr;
    char *caller_o = text_format("%s/v%d-caller.o", c->work, index);
    char *callee_o = text_format("%s/v%d-callee.o", c->work, index);
    if (!strcmp(kind, "reverse")) {
        /* v++'s callee (va_arg's overflow cursor), clang's caller */
        char *s = text_format("%s/v%d-callee.s", c->work, index);
        if ((why = c_to_assembly(c, feature,
                                 text_format("%s/callee-%s.c", dir, tag), s)))
            return why;
        if ((why = to_object(c, &none, s, callee_o)))
            return why;
        if ((why = to_object(c, &none,
                             text_format("%s/caller-%s-indirect.s", dir, tag),
                             caller_o)))
            return why;
    } else {
        const char *form = "direct";
        if (!strcmp(kind, "indirect"))
            form = "indirect";
        char *s = text_format("%s/v%d-caller.s", c->work, index);
        if ((why = c_to_assembly(
                 c, feature, text_format("%s/caller-%s-%s.c", dir, tag, form),
                 s)))
            return why;
        if ((why = to_object(c, &none, s, caller_o)))
            return why;
        if ((why = to_object(c, &none, text_format("%s/callee-%s.s", dir, tag),
                             callee_o)))
            return why;
    }
    std::array<char *, 2> objects = {caller_o, callee_o};
    NativeResult r =
        native_link_and_run(c->host, c->work, text_format("v%d", index),
                            objects.data(), 2, nullptr, 0, false);
    if (r.why)
        return r.why;
    if (r.exit_code)
        return text_format("exit %d", r.exit_code);
    return nullptr;
}

char *judge(void *ctx, int index)
{
    auto *c = static_cast<Context *>(ctx);
    if (index < c->probes.n)
        return judge_probe(c, index, c->probes[index]);
    return judge_variadic(c, index, c->variadic[index - c->probes.n]);
}

int run_suite(const Host &h, const Options &o)
{
    context.host = h;
    context.root = text_dup(h.source_root);
    mkdir(text_format("%s/build", h.source_root), 0777);
    context.work = text_format("%s/build/vtest-x86target", h.source_root);
    mkdir(context.work, 0777);
    parse_probes(&context);
    CheckCases &k = context.cases;
    k.suite = "x86target";
    for (int i = 0; i < context.probes.n; i++)
        k.names.add() = text_dup(context.probes[i].name);
    if (host_has_runtime(h)) {
        for (const char *tag : {"32-vector", "32-struct", "32-union",
                                "64-vector", "64-struct", "64-union"})
            for (const char *kind : {"direct", "indirect", "reverse"}) {
                char *name = text_format("%s:%s", kind, tag);
                context.variadic.add() = name;
                k.names.add() = text_format("variadic-%s", name);
            }
    } else
        k.skipped.add() = text_dup("variadic-*: needs x86-64 Linux with glibc");
    k.judge = judge;
    k.context = &context;
    k.forked = true;
    return collector_run_cases(&k, o);
}

Suite target_suite = {
    .name = "x86target",
    .covers = "src/arch/x64 src/test/x86target src/test/x86target/variadic",
    .about = "x86-64 target attributes, AVX ABI and wide vectors",
    .run = run_suite};
SuiteRegistration target_registration(&target_suite);

} // namespace

} // namespace vtest_suite
