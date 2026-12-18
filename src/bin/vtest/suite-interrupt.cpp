/*
 * x86-64 interrupt functions (src/test/interrupt): entry and IRETQ, integer and FP state preserved, the
 * kernel hardening flags, the diagnostics, UIRET.  Each program is compiled by v++ (-S then assembled, or -c),
 * linked with the assembly entry stub by vlink against glibc and run natively; UIRET itself is only
 * inspected (executing it needs an OS-enabled user-interrupt facility).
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

struct Context {
    Host host = {};
    char *root = nullptr, *work = nullptr;
};

Context context;

const char *const base_flags = "--target=x86_64-linux-gnu";

/* v++ with these flags and one input; mode "-S" returns the text (*assembly), "-c" writes OUT */
char *vxx(const Context *c, Array<char *> *flags, const char *mode,
          const char *input, const char *output, char **assembly)
{
    Array<char *> a;
    a.add() = text_dup(base_flags);
    a.add() = text_dup("-fasynchronous-unwind-tables");
    for (int i = 0; i < flags->n; i++)
        a.add() = (*flags)[i];
    a.add() = text_dup(mode);
    a.add() = text_dup(input);
    a.add() = text_dup("-o");
    a.add() = text_dup(output);
    char *err = nullptr;
    if (compile_capture(c->root, a.v, a.n, &err, nullptr))
        return text_format("%s %s: %.600s", mode, input, text_or_empty(err));
    if (assembly) {
        size_t n = 0;
        *assembly = file_text(output, &n);
    }
    return nullptr;
}

char *write_file(const Context *c, const char *name, const char *text)
{
    char *path = text_format("%s/%s", c->work, name);
    FILE *f = fopen(path, "wb");
    if (!f)
        return nullptr;
    fputs(text, f);
    fclose(f);
    return path;
}

/* compile SOURCE (-S then assemble, or -c) and link with the stubs; the program must exit 0 */
char *build_and_run(const Context *c, const char *tag, Array<char *> *flags,
                    const char *source, bool via_assembly, char **assembly,
                    const char *thunk)
{
    char *entry_o = text_format("%s/%s-entry.o", c->work, tag);
    char *entry = text_format("%s/src/test/interrupt/entry.S", c->root);
    Array<char *> none;
    char *why = vxx(c, &none, "-c", entry, entry_o, nullptr);
    if (why)
        return why;
    char *obj = text_format("%s/%s.o", c->work, tag);
    if (via_assembly) {
        char *s = text_format("%s/%s.s", c->work, tag);
        why = vxx(c, flags, "-S", source, s, assembly);
        if (!why)
            why = vxx(c, &none, "-c", s, obj, nullptr);
    } else
        why = vxx(c, flags, "-c", source, obj, nullptr);
    if (why)
        return why;
    Array<char *> objects;
    objects.add() = obj;
    objects.add() = entry_o;
    if (thunk) {
        char *t = write_file(c, text_format("%s-thunk.S", tag),
                             ".text\n.globl __x86_return_thunk\n"
                             "__x86_return_thunk:\nret\n.section "
                             ".note.GNU-stack,\"\",@progbits\n");
        char *to = text_format("%s/%s-thunk.o", c->work, tag);
        why = vxx(c, &none, "-c", t, to, nullptr);
        if (why)
            return why;
        objects.add() = to;
    }
    NativeResult r = native_link_and_run(c->host, c->work, tag, objects.v,
                                         objects.n, nullptr, 0, false);
    if (r.why)
        return r.why;
    if (r.exit_code)
        return text_format("%s exited %d: %.300s", tag, r.exit_code, r.output);
    return nullptr;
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
        } else
            out.add() = *p++;
    }
    out.add() = 0;
    return text_dup(&out[0]);
}

char *flag(const char *s)
{
    return text_dup(s);
}

const std::array<const char *, 6> invalid = {
    "int __attribute__((interrupt)) f(void *p) { return 0; }",
    "void __attribute__((interrupt)) f(void) {}",
    "void __attribute__((interrupt)) f(int p) {}",
    "void __attribute__((interrupt)) f(void *p, unsigned e) {}",
    "void __attribute__((interrupt)) f(void *p, unsigned long e, int extra) {}",
    "void __attribute__((interrupt)) f(void *p) {} void g(void) { f(0); }"};

const char *uintr_source =
    "\n#ifndef __UINTR__\n#error missing user-interrupt predefine\n#endif\n"
    "struct frame { unsigned long ip, flags, sp; };\nextern void exit(int);\n"
    "__attribute__((interrupt)) void handler(struct frame *p, unsigned long "
    "vector) {\n"
    "    exit(vector != 41 || p->ip != 42 || p->flags != 43 || p->sp != "
    "44);\n}\n"
    "int main(void) {\n    __asm__ volatile(\"push $44; push $43; push $42; "
    "push $41; jmp handler\");\n"
    "    return 1;\n}\n";

char *judge(void *ctx, const Instance &instance)
{
    auto *c = static_cast<Context *>(ctx);
    int index = instance.index;
    const char *test = instance.test;
    char *tag = text_format("t%d", index);
    char *ret = text_format("%s/src/test/interrupt/return.c", c->root);
    Array<char *> flags;
    char *assembly = nullptr;
    if (!strcmp(test, "return")) {
        /* return[level=O1,state=gregs,mode=s] */
        flags.add() = text_format("-%s", instance.value("level"));
        if (!strcmp(instance.value("state"), "gregs")) {
            flags.add() = flag("-mgeneral-regs-only");
            flags.add() = flag("-DGREGS");
        }
        return build_and_run(c, tag, &flags, ret,
                             !strcmp(instance.value("mode"), "s"), nullptr,
                             nullptr);
    }
    if (!strcmp(test, "local-fp")) {
        size_t n = 0;
        char *text = file_text(ret, &n);
        const std::array<const char *, 5> decls = {
            "static void disturb", "static void check", "void handler0",
            "void handler1", "int main"};
        for (const char *d : decls)
            text = replace_all(
                text, d,
                text_format("__attribute__((target(\"sse2\"))) %s", d));
        /* (a file per case: they run at once) */
        char *src = write_file(c, text_format("local-fp%d.c", index), text);
        flags.add() = flag(instance.value("flag"));
        flags.add() = flag("-O2");
        return build_and_run(c, tag, &flags, src, false, nullptr, nullptr);
    }
    if (!strcmp(test, "hardened")) {
        const std::array<const char *, 5> h = {
            "-O2", "-fcf-protection=branch", "-fpatchable-function-entry=3,1",
            "-mfunction-return=thunk-extern", "-mindirect-branch-cs-prefix"};
        for (const char *f : h)
            flags.add() = flag(f);
        flags.add() = flag("-fstack-protector-all");
        char *why = build_and_run(c, tag, &flags, ret,
                                  !strcmp(instance.value("mode"), "s"),
                                  &assembly, "thunk");
        if (!why && assembly &&
            (!strstr(assembly, "endbr64") ||
             !strstr(assembly, "__x86_return_thunk")))
            return text_dup(
                "interrupt integration lost kernel entry/return protection");
        return why;
    }
    if (!strcmp(test, "invalid")) {
        auto which = static_cast<size_t>(atoi(instance.value("declaration")));
        char *src =
            write_file(c, text_format("invalid%d.c", index), invalid[which]);
        flags.add() = flag("-fsyntax-only");
        Array<char *> a;
        a.add() = text_dup(base_flags);
        a.add() = text_dup("-fsyntax-only");
        a.add() = src;
        char *err = nullptr;
        if (!compile_capture(c->root, a.v, a.n, &err, nullptr))
            return text_format("accepted invalid interrupt declaration: %s",
                               invalid[which]);
        return nullptr;
    }
    /* uintr, local-uintr */
    bool local = !strcmp(instance.value("variant"), "local");
    char *text = text_dup(uintr_source);
    if (local) {
        text = replace_all(text,
                           "#ifndef __UINTR__\n#error missing user-interrupt "
                           "predefine\n#endif",
                           "");
        text = replace_all(text, "__attribute__((interrupt))",
                           "__attribute__((interrupt, target(\"uintr\")))");
        text = text_format(
            "%s\n__attribute__((interrupt)) void ordinary(void *p) {}\n", text);
    } else
        flags.add() = flag("-muintr");
    flags.add() = flag("-mgeneral-regs-only");
    char *src = write_file(c, text_format("%s-uintr.c", tag), text);
    char *s = text_format("%s/%s.s", c->work, tag);
    char *why = vxx(c, &flags, "-S", src, s, &assembly);
    if (why)
        return why;
    if (!strstr(assembly, "0xf3, 0x0f, 0x01, 0xec"))
        return text_dup("missing UIRET encoding");
    if (local && !strstr(assembly, "0x48, 0xcf"))
        return text_dup("function-local UIRET selection leaked or was ignored");
    Array<char *> none;
    char *obj = text_format("%s/%s.o", c->work, tag);
    why = vxx(c, &none, "-c", s, obj, nullptr);
    if (why)
        return why;
    NativeResult r =
        native_link_and_run(c->host, c->work, tag, &obj, 1, nullptr, 0, false);
    if (r.why)
        return r.why;
    if (r.exit_code)
        return text_format("exited %d", r.exit_code);
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    if (!host_has_runtime(h)) {
        fprintf(stderr, "interrupt: needs x86-64 Linux with glibc\n");
        return 0;
    }
    context.host = h;
    context.root = text_dup(h.source_root);
    context.work = text_format("%s/build/vtest-interrupt", h.source_root);
    mkdir(text_format("%s/build", h.source_root), 0777);
    mkdir(context.work, 0777);
    Collector collector;
    collector.test("return")
        .parametrize("level", {"O0", "O1", "O2"})
        .parametrize("state", {"fp", "gregs"})
        .parametrize("mode", {"s", "c"});
    collector.test("local-fp")
        .parametrize("flag", {"-mno-sse2", "-mgeneral-regs-only"});
    collector.test("hardened").parametrize("mode", {"s", "c"});
    collector.test("invalid").parametrize("declaration",
                                          {"0", "1", "2", "3", "4", "5"});
    collector.test("uintr").parametrize("variant", {"plain", "local"});
    return collector_run("interrupt", collector, judge, &context, o, true);
}

Suite interrupt_suite = {
    .name = "interrupt",
    .covers = "src/test/interrupt",
    .about = "x86-64 interrupt functions: entry, IRETQ, state, diagnostics",
    .run = run_suite};
SuiteRegistration interrupt_registration(&interrupt_suite);

} // namespace

} // namespace vtest_suite
