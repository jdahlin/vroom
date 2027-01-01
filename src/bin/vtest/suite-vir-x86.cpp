/*
 * VIR on x86-64 (src/test/vir-x86/checks.txt over src/test/vcc/vir_x86_*.c and friends): every probe function is
 * lowered by VIR (-fvir-report), the VIR verifier and allocation check stay quiet, the assembly is the same with six
 * emitter threads, the shape checks of the file hold at -O3 and -O2, and the program run from v++'s assembly and
 * from v++'s own object prints what clang -O2's build printed (FILE.expected, taken once).  Also: the allocator
 * diagnostics (-fvir-map, -fvir-probe) change no code, VIR's options change nothing below -O2, and the C++ direct
 * builder's regressions (src/test/cxx/vir-direct).  Not kept from the Python: the 55 programs of cxx/run built with
 * its own object and compared with clang++ (the cxx-run suite runs them), llvm tools.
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

struct Directive {
    char *kind = nullptr;
    common::vector<char *> names;
    int number = 0;
    char *argument = nullptr;
};

struct Section {
    char *file = nullptr, *label = nullptr;
    bool only_o3 = false;
    common::vector<char *> flags;
    common::vector<Directive> directives;
};

struct Context {
    Host host = {};
    char *root = nullptr, *work = nullptr;
    common::vector<Section> sections;
    int fixed = 0; /* the cases after the sections */
};

Host suite_host;
FixtureRef<Context> workspace;

const std::array<const char *, 4> aids = {
    "-fvir-verify", "-fvir-report", "-fvir-check", "-fvir-vectorize-report"};

void split_names(char *list, common::vector<char *> *out)
{
    while (char *n = strsep(&list, ","))
        out->push_back(n);
}

void parse(Context *c)
{
    size_t n = 0;
    char *text =
        file_text(text_format("%s/src/test/vir-x86/checks.txt", c->root), &n);
    Section *section = nullptr;
    char *cursor = text;
    while (char *line = strsep(&cursor, "\n")) {
        if (line[0] == '#' || !line[0])
            continue;
        if (line[0] == '@') {
            section = &c->sections.emplace_back();
            char *copy = text_dup(line + 2);
            section->file = strsep(&copy, " ");
            while (char *w = strsep(&copy, " ")) {
                if (!strcmp(w, "levels=3"))
                    section->only_o3 = true;
                else if (!strncmp(w, "label=", 6))
                    section->label = w + 6;
                else
                    section->flags.push_back(w);
            }
            continue;
        }
        Directive &d = section->directives.emplace_back();
        char *rest = text_dup(line);
        d.kind = strsep(&rest, " ");
        if (!strcmp(d.kind, "lowered") || !strcmp(d.kind, "vectorized")) {
            while (char *w = strsep(&rest, " "))
                d.names.push_back(w);
            continue;
        }
        split_names(strsep(&rest, " "), &d.names);
        if (!strcmp(d.kind, "count") || !strcmp(d.kind, "countre") ||
            !strcmp(d.kind, "atmost"))
            d.number = atoi(strsep(&rest, " "));
        d.argument = rest;
    }
}

/* the arguments common to every compile of a probe */
void common_flags(const Context *c, common::vector<char *> *a)
{
    a->push_back(text_dup("--target=x86_64-linux-gnu"));
    a->push_back(text_dup("-ffp-contract=off"));
    a->push_back(text_dup("-fno-pie"));
    a->push_back(text_dup("-isystem"));
    a->push_back(text_dup(c->host.headers));
    a->push_back(text_dup("-isystem"));
    a->push_back(text_dup("/usr/include/x86_64-linux-gnu"));
    a->push_back(text_dup("-isystem"));
    a->push_back(text_dup("/usr/include"));
}

/* one compile; the dump and the diagnostics in *report; the output to path, or (path null) to *out text */
char *build(const Context *c, const Section *s, int level, const char *mode,
            bool with_aids, const char *source, const char *path,
            common::vector<char *> *more, char **report, char **out)
{
    common::vector<char *> a;
    common_flags(c, &a);
    a.push_back(text_format("-O%d", level));
    if (with_aids)
        for (const char *x : aids)
            a.push_back(text_dup(x));
    if (s)
        for (int i = 0; i < std::ssize(s->flags); i++)
            a.push_back(s->flags[i]);
    if (more)
        for (int i = 0; i < std::ssize(*more); i++)
            a.push_back((*more)[i]);
    a.push_back(text_dup(mode));
    a.push_back(text_dup(source));
    if (path) {
        a.push_back(text_dup("-o"));
        a.push_back(text_dup(path));
    } else if (out) { /* (without it -S writes SOURCE.s where vtest runs) */
        a.push_back(text_dup("-o"));
        a.push_back(text_dup("-"));
    }
    Capture cap;
    capture_begin(&cap);
    char *err = nullptr;
    int status = compile_capture(c->root, a.data(), static_cast<int>(a.size()),
                                 &err, out);
    char *dump = nullptr, *dump_out = nullptr;
    size_t dn = 0, don = 0;
    capture_end(&cap, &dump_out, &don, &dump, &dn);
    if (status)
        return text_format("%s %s -O%d failed: %.500s%.500s", mode, source,
                           level, text_or_empty(err), text_or_empty(dump));
    *report = text_format("%s%s", text_or_empty(err), text_or_empty(dump));
    return nullptr;
}

bool same_bytes(const char *x, const char *y)
{
    size_t nx = 0, ny = 0;
    char *tx = file_text(x, &nx);
    char *ty = file_text(y, &ny);
    return tx && ty && nx == ny && !memcmp(tx, ty, nx);
}

/* the program from an object, run, compared with the expected output */
char *run_object(const Context *c, const char *tag, const char *object,
                 const char *expected_path)
{
    NativeResult r =
        native_link_and_run(c->host, c->work, tag, const_cast<char **>(&object),
                            1, nullptr, 0, false);
    if (r.why)
        return r.why;
    size_t n = 0;
    char *expected = file_text(expected_path, &n);
    if (!expected)
        return text_format("missing %s", expected_path);
    if (strlen(r.output) != n || memcmp(r.output, expected, n))
        return text_format("%s: output differs from clang's (exit %d): %.200s",
                           tag, r.exit_code, r.output);
    return nullptr;
}

char *expand(const char *pattern)
{
    const char *transfer = R"(\b(?:call\w*|jmp(?=\s+[A-Za-z_]))\s+)";
    common::vector<char> out;
    for (const char *p = pattern; *p;) {
        if (!strncmp(p, "@T@", 3)) {
            for (const char *q = transfer; *q; q++)
                out.push_back(*q);
            p += 3;
        } else
            out.push_back(*p++);
    }
    out.push_back(0);
    return text_dup(&out[0]);
}

bool name_lowered(const char *report, const char *name)
{
    char *needle = text_format("vir: %s: lowered,", name);
    bool found = strstr(report, needle) != nullptr;
    free(needle);
    return found;
}

char *check_directive(const Directive &d, const char *assembly,
                      const char *report)
{
    if (!strcmp(d.kind, "lowered")) {
        for (int i = 0; i < std::ssize(d.names); i++)
            if (!name_lowered(report, d.names[i]))
                return text_format("not lowered: %s\n%.600s", d.names[i],
                                   report);
        return nullptr;
    }
    if (!strcmp(d.kind, "vectorized")) {
        for (int i = 0; i < std::ssize(d.names); i++) {
            char *p =
                text_format("vec: %s: loop b\\d+: vectorized", d.names[i]);
            if (!regex_search(regex_compile(p, nullptr), report,
                              strlen(report)))
                return text_format("not vectorized: %s", d.names[i]);
        }
        return nullptr;
    }
    for (int i = 0; i < std::ssize(d.names); i++) {
        char *body = asm_function_body(assembly, d.names[i]);
        if (!body)
            return text_format("missing function %s", d.names[i]);
        size_t length = strlen(body);
        bool regular = !strcmp(d.kind, "re") || !strcmp(d.kind, "notre") ||
                       !strcmp(d.kind, "countre") || !strcmp(d.kind, "atmost");
        int count = 0;
        if (regular) {
            const char *why = nullptr;
            Regex *r = regex_compile(expand(d.argument), &why);
            if (!r)
                return text_format("bad pattern %s: %s", d.argument, why);
            Match m;
            size_t from = 0;
            while (regex_find(r, body, length, from, &m)) {
                count++;
                from = m.end;
                if (m.end == m.begin)
                    from++;
            }
        } else
            for (const char *p = body; (p = strstr(p, d.argument)); p++)
                count++;
        bool bad = false;
        if (!strcmp(d.kind, "in") || !strcmp(d.kind, "re"))
            bad = count == 0;
        else if (!strcmp(d.kind, "notin") || !strcmp(d.kind, "notre"))
            bad = count != 0;
        else if (!strcmp(d.kind, "count") || !strcmp(d.kind, "countre"))
            bad = count != d.number;
        else if (!strcmp(d.kind, "atmost"))
            bad = count > d.number;
        if (bad)
            return text_format("%s %s %s (found %d)\n%.600s", d.kind,
                               d.names[i], d.argument, count, body);
    }
    return nullptr;
}

char *judge_section(Context *c, int index)
{
    Section &s = c->sections[index];
    char *source = text_format("%s/src/test/vcc/%s", c->root, s.file);
    char *stem = text_dup(s.file);
    stem[strlen(stem) - 2] = 0;
    char *expected =
        text_format("%s/src/test/vir-x86/%s.expected", c->root, stem);
    if (s.label)
        expected = text_format("%s-%s", expected, s.label);
    if (s.label && !file_exists(expected))
        expected =
            text_format("%s/src/test/vir-x86/%s.expected", c->root, stem);
    for (int level = 3; level >= 2; level--) {
        if (s.only_o3 && level == 2)
            break;
        char *asm1 = text_format("%s/s%d-%d.s", c->work, index, level);
        char *asm6 = text_format("%s/s%d-%d-threads.s", c->work, index, level);
        char *report = nullptr, *again = nullptr;
        common::vector<char *> one_thread, six_threads;
        one_thread.push_back(text_dup("-fvcc-threads=1"));
        six_threads.push_back(text_dup("-fvcc-threads=6"));
        char *why = build(c, &s, level, "-S", true, source, asm1, &one_thread,
                          &report, nullptr);
        if (why)
            return why;
        if (strstr(report, "verifier failures") ||
            strstr(report, "allocation check:"))
            return text_format("incorrect fallback or invalid VIR:\n%.800s",
                               report);
        why = build(c, &s, level, "-S", true, source, asm6, &six_threads,
                    &again, nullptr);
        if (why)
            return why;
        if (!same_bytes(asm1, asm6))
            return text_dup("assembly differs with six emitter threads");
        size_t n = 0;
        char *assembly = file_text(asm1, &n);
        for (int i = 0; i < std::ssize(s.directives); i++) {
            why = check_directive(s.directives[i], assembly, report);
            if (why)
                return text_format("-O%d: %s", level, why);
        }
        /* the program from the assembly and from v++'s own object */
        common::vector<char *> none;
        char *obj_a = text_format("%s/s%d-%d-a.o", c->work, index, level);
        char *obj_o = text_format("%s/s%d-%d-o.o", c->work, index, level);
        if ((why = build(c, nullptr, level, "-c", false, asm1, obj_a, &none,
                         &again, nullptr)))
            return why;
        if ((why = build(c, &s, level, "-c", true, source, obj_o, nullptr,
                         &again, nullptr)))
            return why;
        for (char *object : {obj_a, obj_o}) {
            why = run_object(c, text_format("s%d-%d", index, level), object,
                             expected);
            if (why)
                return text_format("-O%d: %s", level, why);
        }
    }
    return nullptr;
}

/* the allocator's map and probes observe the final allocation and never change another function's code */
char *judge_diagnostics(Context *c)
{
    char *source = text_format("%s/src/test/vcc/vir_x86_leaf.c", c->root);
    char *expected =
        text_format("%s/src/test/vir-x86/vir_x86_leaf.expected", c->root);
    char *report = nullptr;
    char *base_s = text_format("%s/d-base.s", c->work);
    char *base_o = text_format("%s/d-base.o", c->work);
    char *why = build(c, nullptr, 2, "-S", true, source, base_s, nullptr,
                      &report, nullptr);
    if (!why)
        why = build(c, nullptr, 2, "-c", false, source, base_o, nullptr,
                    &report, nullptr);
    if (why)
        return why;
    for (const char *mode : {"filtered", "map", "probe"}) {
        common::vector<char *> flags;
        flags.push_back(text_dup("-fvir-map"));
        flags.push_back(text_format(
            "-fvir-probe=%s", choose_text(!strcmp(mode, "probe"), "255", "0")));
        flags.push_back(
            text_format("-fvir-map-function=%s",
                        choose_text(!strcmp(mode, "filtered"),
                                    "absent_function", "vx_stack")));
        char *s = text_format("%s/d-%s.s", c->work, mode);
        char *o = text_format("%s/d-%s.o", c->work, mode);
        char *diagnostic = nullptr;
        if ((why = build(c, nullptr, 2, "-S", false, source, s, &flags,
                         &diagnostic, nullptr)))
            return why;
        if ((why = build(c, nullptr, 2, "-c", false, source, o, &flags, &report,
                         nullptr)))
            return why;
        size_t n = 0;
        if (!strcmp(mode, "filtered")) {
            if (!same_bytes(s, base_s) || !same_bytes(o, base_o))
                return text_dup("-fvir-map-function changed unselected code");
        } else if (!strstr(file_text(s, &n), "# vl-site") ||
                   !strstr(diagnostic, "vl-function vx_stack ")) {
            return text_dup("missing allocator site/decision mapping");
        }
        char *obj_s = text_format("%s/d-%s-s.o", c->work, mode);
        common::vector<char *> none;
        if ((why = build(c, nullptr, 2, "-c", false, s, obj_s, &none, &report,
                         nullptr)))
            return why;
        for (char *object : {obj_s, o}) {
            why = run_object(c, "diagnostic", object, expected);
            if (why)
                return text_format(
                    "%s: allocator diagnostics changed the program: %s", mode,
                    why);
        }
    }
    return nullptr;
}

/* VIR's options have no effect below -O2 */
char *judge_low_levels(Context *c)
{
    char *source = text_format("%s/src/test/vcc/vir_x86_leaf.c", c->root);
    for (int level = 0; level < 2; level++) {
        char *plain = nullptr, *more = nullptr, *report = nullptr;
        char *why = build(c, nullptr, level, "-S", false, source, nullptr,
                          nullptr, &report, &plain);
        if (why)
            return why;
        common::vector<char *> flags;
        flags.push_back(text_dup("-fvir-verify"));
        flags.push_back(text_dup("-fvectorize"));
        if ((why = build(c, nullptr, level, "-S", true, source, nullptr, &flags,
                         &report, &more)))
            return why;
        if (!strstr(text_or_empty(plain), "vx_shift:"))
            return text_format("-O%d: no assembly", level);
        if (strcmp(text_or_empty(plain), text_or_empty(more)))
            return text_format("-O%d: VIR changed assembly", level);
    }
    return nullptr;
}

/* the C++ direct builder (src/test/cxx/vir-direct) */
void cxx_flags(common::vector<char *> *a)
{
    for (const char *f :
         {"-x", "c++", "-std=c++20", "-w", "-fvir-report", "-fvir-verify",
          "-fvir-check", "--target=x86_64-linux-gnu", "-fno-pie",
          "-fexceptions", "-fno-builtin-memcpy"})
        a->push_back(text_dup(f));
}

char *cxx_compile(const Context *c, common::vector<char *> *extra,
                  const char *source, const char *mode, const char *path,
                  int *status, char **report)
{
    common::vector<char *> a;
    cxx_flags(&a);
    for (int i = 0; i < std::ssize(*extra); i++)
        a.push_back((*extra)[i]);
    a.push_back(text_dup(mode));
    a.push_back(text_format("%s/src/test/cxx/vir-direct/%s", c->root, source));
    a.push_back(text_dup("-o"));
    a.push_back(text_dup(path));
    Capture cap;
    capture_begin(&cap);
    char *err = nullptr, *out = nullptr;
    *status = compile_capture(c->root, a.data(), static_cast<int>(a.size()),
                              &err, &out);
    char *dump = nullptr, *dump_out = nullptr;
    size_t dn = 0, don = 0;
    capture_end(&cap, &dump_out, &don, &dump, &dn);
    *report = text_format("%s%s", text_or_empty(err), text_or_empty(dump));
    return nullptr;
}

char *judge_cxx_direct(Context *c)
{
    int status = 0;
    char *report = nullptr;
    for (const char *level : {"-O0", "-O2"}) {
        common::vector<char *> extra;
        extra.push_back(text_dup(level));
        char *run_o = text_format("%s/cxx-run.o", c->work);
        cxx_compile(c, &extra, "run.cpp", "-c", run_o, &status, &report);
        if (status || strstr(report, "not prebuilt") ||
            !strstr(report, "prebuilt by the front end"))
            return text_format("run.cpp %s: not all built directly\n%.600s",
                               level, report);
        common::vector<char *> more;
        more.push_back(text_dup("-O0"));
        char *other_o = text_format("%s/cxx-other.o", c->work);
        cxx_compile(c, &more, "other.cpp", "-c", other_o, &status, &report);
        if (status)
            return text_format("other.cpp: %.500s", report);
        std::array<char *, 2> objects = {run_o, other_o};
        std::array<char *, 1> libs = {
            text_dup("/usr/lib/x86_64-linux-gnu/libstdc++.so.6")};
        NativeResult r =
            native_link_and_run(c->host, c->work, "cxx-run", objects.data(), 2,
                                libs.data(), 1, false);
        if (r.why)
            return r.why;
        if (r.exit_code)
            return text_format("run.cpp %s: exit %d: %.300s", level,
                               r.exit_code, r.output);
    }
    struct Refusal {
        const char *file, *text;
    };
    for (const Refusal &f :
         {Refusal{.file = "refused.cpp", .text = "a vector output of asm goto"},
          Refusal{.file = "polymorphic.cpp", .text = "trivially-copyable"}}) {
        common::vector<char *> none;
        cxx_compile(c, &none, f.file, "-c",
                    text_format("%s/refusal.o", c->work), &status, &report);
        if (status != 1 || !strstr(report, f.text))
            return text_format("%s: not refused as '%s'\n%.400s", f.file,
                               f.text, report);
    }
    common::vector<char *> none;
    cxx_compile(c, &none, "own-function.cpp", "-c",
                text_format("%s/own.o", c->work), &status, &report);
    if (status)
        return text_format("own-function.cpp (x86-64): %.400s", report);
    /* the arm64 half: the same without the x86 flags */
    common::vector<char *> a;
    for (const char *f : {"-x", "c++", "-std=c++20", "-w", "-fvir-verify",
                          "-fvir-check", "--target=aarch64-linux-gnu", "-c"})
        a.push_back(text_dup(f));
    a.push_back(
        text_format("%s/src/test/cxx/vir-direct/own-function.cpp", c->root));
    a.push_back(text_dup("-o"));
    a.push_back(text_format("%s/own-a64.o", c->work));
    char *err = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        nullptr))
        return text_format("own-function.cpp (arm64): %.400s",
                           text_or_empty(err));
    common::vector<char *> b;
    for (const char *f :
         {"-x", "c++", "-std=c++20", "-w", "-fvir-verify", "-fvir-check",
          "--target=aarch64-linux-gnu", "-O2", "-S"})
        b.push_back(text_dup(f));
    b.push_back(
        text_format("%s/src/test/cxx/vir-direct/separator.cpp", c->root));
    b.push_back(text_dup("-o"));
    b.push_back(text_dup("-"));
    char *out = nullptr;
    if (compile_capture(c->root, b.data(), static_cast<int>(b.size()), &err,
                        &out))
        return text_format("separator.cpp: %.400s", text_or_empty(err));
    if (!regex_search(regex_compile("\\bldrb\\b", nullptr), out, strlen(out)) ||
        !regex_search(regex_compile("\\bstrb\\b", nullptr), out, strlen(out)))
        return text_dup("separator.cpp: not a byte access");
    return nullptr;
}

/* what the options around a body do to a directly built function */
char *options_function(const Context *c, const char *option, const char *level,
                       const char *name, char **why)
{
    common::vector<char *> a;
    cxx_flags(&a);
    a.push_back(text_dup(option));
    a.push_back(text_dup(level));
    a.push_back(text_dup("-S"));
    a.push_back(text_format("%s/src/test/cxx/vir-direct/options.cpp", c->root));
    a.push_back(text_dup("-o"));
    a.push_back(text_dup("-"));
    char *err = nullptr, *out = nullptr;
    Capture cap;
    capture_begin(&cap);
    int status = compile_capture(c->root, a.data(), static_cast<int>(a.size()),
                                 &err, &out);
    char *x = nullptr, *y = nullptr;
    size_t xn = 0, yn = 0;
    capture_end(&cap, &x, &xn, &y, &yn);
    if (status) {
        *why = text_format("%s %s: %.400s", option, level, text_or_empty(err));
        return nullptr;
    }
    char *body = asm_function_body(out, name);
    if (!body)
        *why = text_format("%s: missing function %s", option, name);
    return body;
}

char *judge_cxx_options(Context *c)
{
    char *why = nullptr;
    for (const char *level : {"-O0", "-O2"}) {
        char *body = nullptr;
        bool guarded_scalar = false;
        for (const char *name : {"scalar", "array", "address", "unguarded"}) {
            body = options_function(c, "-fstack-protector-strong", level, name,
                                    &why);
            if (!body)
                return why;
            bool guarded = strstr(body, "__stack_chk_fail") != nullptr;
            /* (at -O2 the array is a value, and nothing is left to overrun) */
            bool want = !strcmp(name, "address") ||
                        (!strcmp(name, "array") && !strcmp(level, "-O0"));
            if (guarded != want)
                return text_format("-fstack-protector-strong %s: %s guarded=%d",
                                   level, name, guarded);
            guarded_scalar = guarded_scalar || guarded;
        }
        body =
            options_function(c, "-fstack-protector-all", level, "scalar", &why);
        if (!body)
            return why;
        if (!strstr(body, "__stack_chk_fail"))
            return text_format("-fstack-protector-all %s: scalar unguarded",
                               level);
        body = options_function(c, "-fcf-protection=branch", level, "scalar",
                                &why);
        if (!body)
            return why;
        if (!strstr(body, "endbr64"))
            return text_format("-fcf-protection=branch %s: no endbr64", level);
        body = options_function(c, "-fpatchable-function-entry=3", level,
                                "scalar", &why);
        if (!body)
            return why;
        int nops = 0;
        for (const char *p = body; (p = strstr(p, "\tnop\n")); p++)
            nops++;
        if (nops < 3)
            return text_format("-fpatchable-function-entry %s: no nops", level);
        body = options_function(c, "-finstrument-functions", level, "scalar",
                                &why);
        if (!body)
            return why;
        int enters = 0;
        for (const char *p = body; (p = strstr(p, "__cyg_profile_func_enter"));
             p++)
            enters++;
        char *unhooked = options_function(c, "-finstrument-functions", level,
                                          "unhooked", &why);
        if (!unhooked)
            return why;
        if (enters != 1 || !strstr(body, "__cyg_profile_func_exit") ||
            strstr(unhooked, "__cyg_profile"))
            return text_format("-finstrument-functions %s: hooks", level);
        body = options_function(c, "-ftrivial-auto-var-init=zero", level,
                                "left", &why);
        if (!body)
            return why;
        if (regex_search(regex_compile("xmm|\\$0|memset|rep", nullptr), body,
                         strlen(body)))
            return text_format("uninitialized %s: zeroed", level);
    }
    return nullptr;
}

char *judge(void *, const Instance &instance)
{
    Context *c = &instance.get(workspace);
    int index = instance.index;
    if (index < std::ssize(c->sections))
        return judge_section(c, index);
    switch (index - static_cast<int>(c->sections.size())) {
    case 0:
        return judge_diagnostics(c);
    case 1:
        return judge_low_levels(c);
    case 2:
        return judge_cxx_direct(c);
    default:
        return judge_cxx_options(c);
    }
}

const char *workspace_up(FixtureFrame &, Context &c)
{
    c.host = suite_host;
    c.root = text_dup(suite_host.source_root);
    mkdir(text_format("%s/build", c.root), 0777);
    c.work = suite_work_directory();
    mkdir(c.work, 0777);
    parse(&c);
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    if (!host_has_runtime(h)) {
        fprintf(stderr, "vir-x86: needs x86-64 Linux with glibc\n");
        return 0;
    }
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    Context
        names; /* (the sections name the cases: read here, and again by the fixture) */
    names.root = text_dup(h.source_root);
    parse(&names);
    for (int i = 0; i < std::ssize(names.sections); i++) {
        Section &s = names.sections[i];
        if (s.label)
            collector.test(text_format("%s:%s", s.file, s.label))
                .uses({workspace});
        else
            collector.test(s.file).uses({workspace});
    }
    collector.test("allocator-diagnostics").uses({workspace});
    collector.test("low-levels-unchanged").uses({workspace});
    collector.test("cxx-direct-builder").uses({workspace});
    collector.test("cxx-direct-options").uses({workspace});
    return collector_run("vir-x86", collector, judge, nullptr, o, true);
}

Suite vir_x86_suite = {
    .name = "vir-x86",
    .covers = "src/arch/x64 src/test/cxx/vir-direct src/test/vcc "
              "src/test/vir-x86 src/vir",
    .about = "VIR on x86-64: lowering, shapes, runs against clang's output",
    .run = run_suite};
SuiteRegistration vir_x86_registration(&vir_x86_suite);

} // namespace

} // namespace vtest_suite
