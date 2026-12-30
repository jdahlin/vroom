/*
 * The cxx-run suite: the C++ front end's programs, src/test/cxx/run, built by vcc's own driver for this
 * host (x86-64 Linux) at the level given by -O and run.  A program exits 0 or prints what its NAME.expect
 * says; at -O0 its object defines the symbols NAME.symbols lists.  Comments steer a program:
 *   cxx-run-flags: F...    flags for the compile (-std=c++17 replaces the default -std=c++20)
 *   cxx-run-vflags: F...   flags for the compile too (they were vcc's alone while clang compared)
 *   cxx-run-units: FILE... other sources of the program, in units/ (a FILE.c is C, compiled with the
 *                          common flags alone: the C front end's objects beside the program's)
 *   cxx-run-requires: cpu=NAME  collected on that CPU only; os=NAME: on that OS only; os!=NAME: not on that OS;
 *                     runner!=wine: not where Wine runs the images (a C library function its ucrtbase lacks);
 *                     comma-separated: all must hold;
 *                     feature=NAME: the host CPU has it (host-cpu.h)
 *   cxx-run-xfail: #ISSUE  a known bug: a failure counts as xfail, a pass is an error
 * NAME.symbols (-O0 only, made by --bless, absent when vcc's names are not clang's: the program runs
 * code where clang has constant data): the symbols the main object defines.
 */
#include "collect.h"
#include "collector.h"
#include "directive.h"
#include "host-cpu.h"
#include "port/tree.h"
#include <host/posix.h>
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* the flags every program has; a program's own come after (of a C unit, none: `c` true) */
void common_flags(const Host &h, const Options &o, bool hosted,
                  common::vector<char *> *flags, bool c = false)
{
    flags->push_back(text_format("--target=%s", h.native_triple));
    wasm_target_flags(h, flags);
    flags->push_back(text_dup("-nostdinc"));
    flags->push_back(text_dup("-I"));
    flags->push_back(text_format("%s/src/test/rt/include", h.source_root));
    flags->push_back(text_dup("-isystem"));
    flags->push_back(text_format("%s/freestanding", h.headers));
    if (h.intrinsics_include) { /* ext.clang.intrinsic-headers: a system's <immintrin.h> */
        flags->push_back(text_dup("-isystem"));
        flags->push_back(text_dup(h.intrinsics_include));
    }
    if (!h.wasm_bits)
        flags->push_back(text_dup("-fno-PIE"));
    /* (an exception unwinds through the frame tables; Windows' longjmp and exceptions through .pdata, which are not optional) */
    if (!hosted && strcmp(h.os, "windows") && !h.wasm_bits)
        flags->push_back(text_dup("-fno-asynchronous-unwind-tables"));
    if (!h.wasm_bits)
        flags->push_back(text_dup("-fno-stack-protector"));
    flags->push_back(text_dup("-x"));
    if (c) {
        flags->push_back(text_dup("c"));
    } else {
        flags->push_back(text_dup("c++"));
        flags->push_back(text_dup("-std=c++20"));
    }
    if (!hosted) {
        flags->push_back(text_dup("-fno-exceptions"));
        /* (Microsoft's dynamic_cast to void* reads type information, whose library is always linked) */
        if (strcmp(h.os, "windows"))
            flags->push_back(text_dup("-fno-rtti"));
    }
    flags->push_back(text_dup("-w"));
    flags->push_back(text_dup(o.level));
}

/* [cpp.replace]: a function-like macro with 70,000 parameters whose replacement list names parameters
   past 32,767 and 65,535, also as the operand of # (the front end once kept a parameter's index in 16 bits) */
char *macro_parameters_source()
{
    constexpr int count = 70000;
    size_t size = 1 << 20;
    char *text = static_cast<char *>(malloc(size));
    size_t n = 0;
    n += static_cast<size_t>(snprintf(text + n, size - n, "#define M("));
    for (int i = 0; i < count; i++) {
        if (i)
            text[n++] = ',';
        n += static_cast<size_t>(snprintf(text + n, size - n, "p%d", i));
    }
    n += static_cast<size_t>(snprintf(
        text + n, size - n,
        ") \\\n    (p1 + p32768 * 2 + p40001 * 3 + p65536 * 5 + p%d * 7 + \\\n"
        "     (int)sizeof(#p65540 #p%d))\nint main() {\n    return (M(",
        count - 1, count - 2));
    for (int i = 0; i < count; i++) {
        if (i)
            text[n++] = ',';
        n += static_cast<size_t>(snprintf(text + n, size - n, "%d", i % 7));
    }
    snprintf(text + n, size - n, ")) & 255;\n}\n");
    return text;
}

/* BYTES written to PATH in one step: another run (the test list's entry for another -O level) may write the
   same file at the same time, and a reader must never see half of it */
void file_write_atomic(const char *path, const char *bytes, size_t length)
{
    char *temporary =
        text_format("%s.%d.tmp", path, static_cast<int>(getpid()));
    if (FILE *out = fopen(temporary, "wb")) {
        fwrite(bytes, 1, length, out);
        fclose(out);
        rename(temporary, path);
    }
    free(temporary);
}

char *generated_path(const Host &h, const char *name)
{
    char *dir = text_format("%s/build/vtest-generated", h.source_root);
    mkdir(dir, 0777);
    char *path = text_format("%s/%s.cpp", dir, name);
    free(dir);
    char *text = macro_parameters_source();
    file_write_atomic(path, text, strlen(text));
    free(text);
    /* its expectation and symbols are checked in (src/test/cxx/generated), copied beside the source */
    for (const char *suffix : {".expect", ".symbols"}) {
        char *from = text_format("%s/src/test/cxx/generated/%s%s",
                                 h.source_root, name, suffix);
        char *to = text_format("%s/build/vtest-generated/%s%s", h.source_root,
                               name, suffix);
        size_t length = 0;
        if (char *bytes = file_text(from, &length)) {
            file_write_atomic(to, bytes, length);
            free(bytes);
        }
        free(from);
        free(to);
    }
    return path;
}

/* the C++ support of src/test/rt/cxx-native.c, compiled into every program */
void cxx_runtime_add(const Host &h, Case *c)
{
    char *source = text_format("%s/src/test/rt/cxx-native.c", h.source_root);
    char *runtime_headers =
        text_format("%s/src/test/rt/include", h.source_root);
    char *headers = text_format("%s/freestanding", h.headers);
    char *target = text_format("--target=%s", h.native_triple);
    common::vector<const char *> argv;
    argv.push_back(target);
    if (h.wasm_bits)
        argv.push_back("-fwasm-exceptions");
    if (strcmp(
            h.os,
            "windows")) { /* (Windows: the SDK's headers, found through the registry) */
        argv.push_back("-nostdinc");
        argv.push_back("-I");
        argv.push_back(runtime_headers);
    }
    argv.push_back("-isystem");
    argv.push_back(headers);
    argv.push_back("-O2");
    argv.push_back(source);
    compile_add(c, argv.data(), static_cast<int>(argv.size()));
    free(headers);
    free(runtime_headers);
    free(source);
    free(target);
}

/* the system's libstdc++ (the unwinder and the exception functions of programs with -fexceptions; libc++ on macOS), or null */
const char *cxx_library_find(const Host &h)
{
    if (!strcmp(h.os, "darwin"))
        return "-lc++";
    return h.libstdcxx;
}

struct RunContext {
    const Host *h;
    const Options *o;
    const char *name;
    const char *path;
    char *source;
    bool hosted;
    const char *cxx_library;
    const DirectiveSpec *spec;
    int row;
};

void run_declare(Test &test, const RunContext *ctx)
{
    for (char *tag : ctx->spec->tags)
        test.tag(tag);
    const Host &h = *ctx->h;
    const Options &o = *ctx->o;
    const char *path = ctx->path;
    char *source = ctx->source;
    const bool hosted = ctx->hosted;
    const char *cxx_library = ctx->cxx_library;
    common::vector<char *> own;
    directive_words(source, "cxx-run-flags", &own);
    directive_words(source, "cxx-run-vflags", &own);
    directive_row_flags(*ctx->spec, ctx->row, &own);
    common::vector<char *> flags;
    common_flags(h, o, hosted, &flags);
    for (int i = 0; i < std::ssize(own); i++)
        flags.push_back(own[i]);
    for (int k = 0; k < std::ssize(o.vflags); k++)
        flags.push_back(text_dup(o.vflags[k]));
    common::vector<char *> compile;
    for (int i = 0; i < std::ssize(flags); i++)
        compile.push_back(flags[i]);
    if (hosted) {
        compile.push_back(text_dup("--vtest-native"));
        compile.push_back(text_dup("--vtest-link"));
        compile.push_back(text_dup(cxx_library));
    }
    compile.push_back(text_dup(path));
    test.compile(compile);
    common::vector<char *> units;
    directive_words(source, "cxx-run-units", &units);
    for (char *u : ctx->spec->units)
        units.push_back(u);
    for (int u = 0; u < std::ssize(units); u++) {
        common::vector<char *> unit;
        size_t length = strlen(units[u]);
        if (length > 2 && !strcmp(units[u] + length - 2, ".c"))
            common_flags(h, o, hosted, &unit, true);
        else
            for (int i = 0; i < std::ssize(flags); i++)
                unit.push_back(flags[i]);
        unit.push_back(text_format("%s/src/test/cxx/run/units/%s",
                                   h.source_root, units[u]));
        test.compile(unit);
    }
    test.with_runtime().with_cxx_runtime();
    test.xfail(*ctx->spec, h, o);
    /* at -O0 the object defines the symbols NAME.symbols lists (above -O0 an inlined function may be gone) */
    /* (clang's symbols are ELF's: a Windows object is COFF, and its names are not those of the Itanium-named symbol
       files; a Mach-O object has other linkages and no groups; vtest reads no wasm object yet) */
    if (!strcmp(o.level, "-O0") && !expect_os && !h.wasm_bits) {
        auto stem = static_cast<int>(strrchr(path, '.') - path);
        char *symbols = text_format("%.*s.symbols", stem, path);
        if (expect_arch) {
            char *arch_symbols =
                text_format("%.*s.%s.symbols", stem, path, expect_arch);
            if (file_exists(arch_symbols))
                symbols = arch_symbols;
        }
        if (o.bless || file_exists(symbols))
            test.symbols(symbols);
    }
    test.directory(
        h.source_root); /* (-include paths in a test's flags are relative to it) */
}

void add_program(const Host &h, const Options &o, Collector &collector,
                 const char *name, const char *path)
{
    size_t length = 0;
    char *source = file_text(path, &length);
    if (!source)
        return;
    common::vector<char *> own;
    directive_words(source, "cxx-run-flags", &own);
    directive_words(source, "cxx-run-vflags", &own);
    DirectiveSpec spec;
    char *directive_error = nullptr;
    if (!directives_parse(source, path, &spec, &directive_error)) {
        fprintf(stderr, "vtest: collection error: %s\n", directive_error);
        exit(2);
    }
    for (char *f : spec.flags)
        own.push_back(f);
    /* hosted (exceptions) is decided after each row's flags are expanded: "flags ${eh}" may be -fexceptions */
    bool hosted = false;
    common::vector<bool> row_hosted;
    for (int row = 0; row < std::max(spec.rows(), 1); row++) {
        common::vector<char *> expanded;
        directive_row_flags(spec, row, &expanded);
        bool this_row = false;
        for (int i = 0; i < std::ssize(own); i++)
            this_row = !strcmp(own[i], "-fexceptions") ||
                       (this_row && strcmp(own[i], "-fno-exceptions"));
        for (char *f : expanded)
            this_row = !strcmp(f, "-fexceptions") ||
                       (this_row && strcmp(f, "-fno-exceptions"));
        row_hosted.push_back(this_row);
        hosted |= this_row;
    }
    if (char *unmet = directive_unmet(spec, h, o)) {
        collector.drop(text_format("%s: %s", name, unmet));
        free(source);
        return;
    }
    const char *cxx_library = nullptr;
    if (hosted) { /* exceptions: libstdc++'s run time (the unwinder, __cxa_throw), the system's loader */
        cxx_library = cxx_library_find(h);
        if (!cxx_library) { /* only the rows that need it are dropped */
            bool any_left = false;
            for (int row = 0; row < std::ssize(row_hosted); row++) {
                if (row_hosted[row])
                    collector.drop(
                        text_format("%s%s: needs libstdc++.so.6 (exceptions)",
                                    name, directive_row_suffix(spec, row)));
                else
                    any_left = true;
            }
            if (!any_left) {
                free(source);
                return;
            }
        }
    }
    /* (the headers of intrinsics are a system's, found on Linux alone: a
       Windows host has none under -nostdinc) */
    if (!h.intrinsics_include && !strcmp(h.os, "windows") &&
        strstr(source, "intrin.h>")) {
        collector.drop(
            text_format("%s: no intrinsics headers on this host", name));
        free(source);
        return;
    }
    if (char *needs = directive_text(source, "cxx-run-requires")) {
        /* cpu=NAME: a program of one CPU's assembly, or layout; several
           conditions are separated by commas and all must hold */
        bool met = true;
        const char *why = "another CPU";
        for (char *item = needs; item && *item;) {
            char *end = strchr(item, ',');
            if (end)
                *end = 0;
            while (*item == ' ')
                item++;
            if (!strncmp(item, "cpu=", 4) && strcmp(item + 4, h.cpu) != 0)
                met = false;
            /* os=NAME: a feature of that target alone */
            if (!strncmp(item, "os=", 3) && strcmp(item + 3, h.os) != 0) {
                met = false;
                why = "a feature of another OS's target";
            }
            /* os!=NAME: a feature that target has no form of */
            if (!strncmp(item, "os!=", 4) && !strcmp(item + 4, h.os)) {
                met = false;
                why = "a feature this OS's target lacks";
            }
            /* runner!=wine: a UCRT function that Wine's ucrtbase does not
               implement (the program runs on Windows itself) */
            if (!strcmp(item, "runner!=wine") && h.wine) {
                met = false;
                why = "a C library function Wine lacks";
            }
            /* feature=NAME: an instruction set the host CPU must have (the
               program runs it) */
            if (!strncmp(item, "feature=", 8) &&
                !host_cpu_has_features(item + 8)) {
                met = false;
                why = "a CPU feature this host lacks";
            }
            if (!end)
                break;
            item = end + 1;
        }
        if (!met) {
            collector.drop(text_format("%s: %s", name, why));
            free(needs);
            free(source);
            return;
        }
        free(needs);
    }
    for (int row = 0; row < std::max(spec.rows(), 1); row++) {
        if (row_hosted[row] && !cxx_library)
            continue;
        const RunContext ctx = {.h = &h,
                                .o = &o,
                                .name = name,
                                .path = path,
                                .source = source,
                                .hosted = row_hosted[row],
                                .cxx_library = cxx_library,
                                .spec = &spec,
                                .row = row};
        run_declare(collector
                        .test(text_format("%s%s", name,
                                          directive_row_suffix(spec, row)))
                        .source(path),
                    &ctx);
    }
}

void collect_cxx_run(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/cxx/run", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".cpp", &names);
    Collector collector;
    /* run-msvc: the programs whose expected values are the Microsoft ABI's
       (class layouts, sizes of long, long double, wchar_t); the Windows target
       runs them in place of the run program of the same name, which has
       Itanium's values; no other target collects them */
    char *msvc_dir = text_format("%s/src/test/cxx/run-msvc", h.source_root);
    char **msvc_names = nullptr;
    int msvc_count = 0;
    if (strstr(h.native_triple, "windows-msvc"))
        msvc_count = directory_names(msvc_dir, ".cpp", &msvc_names);
    for (int i = 0; i < msvc_count; i++) {
        char *stem = text_dup(msvc_names[i]);
        stem[strlen(stem) - 4] = 0;
        char *path = text_format("%s/%s", msvc_dir, msvc_names[i]);
        add_program(h, o, collector, stem, path);
    }
    for (int i = 0; i < n; i++) {
        bool shadowed = false;
        for (int k = 0; k < msvc_count; k++)
            if (!strcmp(names[i], msvc_names[k]))
                shadowed = true;
        if (shadowed)
            continue;
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - 4] = 0;
        char *path = text_format("%s/%s", dir, names[i]);
        add_program(h, o, collector, stem, path);
    }
    free(msvc_dir);
    add_program(h, o, collector, "generated-macro-parameters",
                generated_path(h, "generated-macro-parameters"));
    collector_cases("cxx-run", collector, h, o, out);
    free(dir);
}

Suite cxx_run_suite = {
    .name = "cxx-run",
    .covers = "src/codegen src/frontend/cplusplus "
              "src/frontend/cplusplus/parser src/frontend/cplusplus/sema",
    .about = "the C++ front end's programs "
             "(src/test/cxx/run), built and run natively",
    .collect = collect_cxx_run,
    .native_c = true};
SuiteRegistration cxx_run_registration(&cxx_run_suite);

/* the words after `// NAME:` of every line of a source that has one */
void line_words(const char *source, const char *name,
                common::vector<char *> *flags)
{
    char *prefix = text_format("// %s:", name);
    for (const char *at = source; at && *at;) {
        const char *end = strchr(at, '\n');
        if (!strncmp(at, prefix, strlen(prefix))) {
            auto n =
                static_cast<int>(end - at - static_cast<long>(strlen(prefix)));
            if (!end)
                n = static_cast<int>(strlen(at + strlen(prefix)));
            char *text = text_format("%.*s", n, at + strlen(prefix));
            char *rest = text;
            for (char *w = nullptr; (w = strsep(&rest, " \t"));)
                if (*w)
                    flags->push_back(text_dup(w));
            free(text);
        }
        if (!end)
            break;
        at = end + 1;
    }
    free(prefix);
}

struct EhContext {
    const Host *h;
    const Options *o;
    const char *dir;
    const char *stem;
    const char *path;
    char *source;
    bool is_cxx;
    const char *cxx_library;
};

void eh_declare(Test &test, const EhContext *ctx)
{
    const Host &h = *ctx->h;
    const Options &o = *ctx->o;
    const char *dir = ctx->dir;
    const char *stem = ctx->stem;
    const char *path = ctx->path;
    char *source = ctx->source;
    const bool is_cxx = ctx->is_cxx;
    const char *cxx_library = ctx->cxx_library;
    test.directory(h.source_root);
    if (is_cxx) {
        common::vector<char *> flags;
        common_flags(h, o, true, &flags);
        flags.push_back(text_dup("-fexceptions"));
        line_words(source, "eh-std", &flags);
        line_words(source, "eh-vflags", &flags);
        for (int v = 0; v < std::ssize(o.vflags); v++)
            flags.push_back(text_dup(o.vflags[v]));
        flags.push_back(text_dup("--vtest-native"));
        flags.push_back(text_dup("--vtest-link"));
        flags.push_back(text_dup(cxx_library));
        flags.push_back(text_dup(path));
        test.compile(flags);
    } else {
        char *cpp_path = text_format("%s/%s.cpp", dir, stem);
        bool has_cpp = file_exists(cpp_path);
        common::vector<char *> cflags;
        c_native_flags(h, o, &cflags, true);
        cflags.push_back(text_dup("-fexceptions"));
        for (int v = 0; v < std::ssize(o.vflags); v++)
            cflags.push_back(text_dup(o.vflags[v]));
        if (!has_cpp) {
            cflags.push_back(text_dup("--vtest-native"));
            cflags.push_back(text_dup("--vtest-link"));
            cflags.push_back(text_dup(cxx_library));
        }
        cflags.push_back(text_dup(path));
        if (has_cpp) {
            common::vector<char *> flags;
            common_flags(h, o, true, &flags);
            flags.push_back(text_dup("-fexceptions"));
            flags.push_back(text_dup("--vtest-native"));
            flags.push_back(text_dup("--vtest-link"));
            flags.push_back(text_dup(cxx_library));
            flags.push_back(text_dup(cpp_path));
            test.compile(flags);
        }
        test.compile(cflags);
    }
    test.with_runtime().with_cxx_runtime();
}

/* src/test/eh: exceptions through vcc's code, hosted (the system's libstdc++ unwinder).  cxx_NAME.cpp is a C++
   program; NAME.c is the C half (with NAME.cpp, the C++ half with main, when there is one), both built by vcc with
   -fexceptions.  `// eh-std: F` and `// eh-vflags: F` steer a C++ file.  The clang builds of the old
   src/scripts/vcc-eh.py are gone; `eh-lsda` has the -fvir-report markers and the exception tables. */
void collect_eh(const Host &h, const Options &o, Collected *out)
{
    Collector collector;
    const char *cxx_library = cxx_library_find(h);
    char *dir = text_format("%s/src/test/eh", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, "", &names);
    for (int i = 0; i < n; i++) {
        size_t name_length = strlen(names[i]);
        bool is_c =
            name_length > 2 && !strcmp(names[i] + name_length - 2, ".c");
        bool is_cxx = !strncmp(names[i], "cxx_", 4) && name_length > 4 &&
                      !strcmp(names[i] + name_length - 4, ".cpp");
        if (!is_c && !is_cxx)
            continue;
        char *stem = text_dup(names[i]);
        if (is_c)
            stem[strlen(stem) - 2] = 0;
        else
            stem[strlen(stem) - 4] = 0;
        if (!cxx_library) {
            collector.drop(
                text_format("%s: needs libstdc++.so.6 (exceptions)", stem));
            continue;
        }
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        DirectiveSpec spec;
        if (!source_directives(h, o, collector, stem, path, source, &spec))
            continue;
        const EhContext ctx = {.h = &h,
                               .o = &o,
                               .dir = dir,
                               .stem = stem,
                               .path = path,
                               .source = source,
                               .is_cxx = is_cxx,
                               .cxx_library = cxx_library};
        eh_declare(collector.test(stem).source(path), &ctx);
    }
    collector_cases("eh", collector, h, o, out);
}

Suite eh_suite = {.name = "eh",
                  .covers = "src/frontend/cplusplus",
                  .about = "exceptions through vcc's code (src/test/eh), built "
                           "and run natively with libstdc++",
                  .collect = collect_eh,
                  .native_c = true};
SuiteRegistration eh_registration(&eh_suite);

/* the module that a unit's module-declaration names, M or M:part (null: none); a unit that begins with the
   global module fragment has it after that */
char *module_declared(const char *source)
{
    for (const char *line = source; line && *line;) {
        const char *end = strchr(line, '\n');
        const char *at = line;
        if (!strncmp(at, "export ", 7))
            at += 7;
        const char *semicolon = strchr(at, ';');
        if (!strncmp(at, "module ", 7) && at[7] != ':' && semicolon)
            return text_format("%.*s", static_cast<int>(semicolon - at - 7),
                               at + 7);
        if (!end)
            break;
        line = end + 1;
    }
    return nullptr;
}

/* src/test/cxx/modules/NAME: a program of module units and the units that import them, compiled in the order of
   their names: the .cppm files (1-NAME.cppm, ...) with -fmodule-output, then the .cpp ones, each finding the module
   files of those before it with -fprebuilt-module-path */
void collect_cxx_modules(const Host &h, const Options &o, Collected *out)
{
    Collector collector;
    char *dir = text_format("%s/src/test/cxx/modules", h.source_root);
    const char *scratch = o.out_directory;
    if (!scratch)
        scratch = text_format("%s/build/vtest-generated", h.source_root);
    common::vector<char *> tests;
    const std::array<const char *, 1> mains = {"main.cpp"};
    files_below(dir, mains.data(), 1, &tests);
    for (char *file : tests) {
        char *name = text_dup(file);
        name[strlen(name) - strlen("/main.cpp")] = 0;
        char *files = text_format("%s/modules%s/%s", scratch, o.level, name);
        port::tree_make(files);
        Test &test =
            collector.test(name).source(text_format("%s/%s", dir, file));
        for (const char *suffix : {".cppm", ".cpp"}) {
            char *units = text_format("%s/%s", dir, name);
            char **names = nullptr;
            int n = directory_names(units, suffix, &names);
            for (int i = 0; i < n; i++) {
                char *path = text_format("%s/%s", units, names[i]);
                size_t length = 0;
                char *source = file_text(path, &length);
                common::vector<char *> flags;
                common_flags(h, o, false, &flags);
                for (char *f : o.vflags)
                    flags.push_back(text_dup(f));
                line_words(source, "modules-flags", &flags);
                flags.push_back(
                    text_format("-fprebuilt-module-path=%s", files));
                char *module = module_declared(source);
                if (module && !strcmp(suffix, ".cppm")) {
                    flags.push_back(text_dup("-xc++-module"));
                    if (char *colon = strchr(module, ':'))
                        *colon = '-';
                    flags.push_back(text_format("-fmodule-output=%s/%s.pcm",
                                                files, module));
                }
                flags.push_back(path);
                test.compile(flags);
            }
        }
        test.with_runtime().with_cxx_runtime();
    }
    collector_cases("cxx-modules", collector, h, o, out);
}

Suite cxx_modules_suite = {
    .name = "cxx-modules",
    .covers = "src/frontend/cplusplus src/driver/module-interface.cpp "
              "src/test/cxx/modules",
    .about = "programs of C++20 module units "
             "(src/test/cxx/modules), built and run natively",
    .collect = collect_cxx_modules,
    .native_c = true};
SuiteRegistration cxx_modules_registration(&cxx_modules_suite);

/* src/test/cxx/modules-refused/NAME: what importing refuses: the .cppm files' module files are written, in the order
   of their names, without a word, and main.cpp's diagnostics are main.cpp.stderr.  A `modules-flags` line of
   main.cpp adds options, which may name a module file that is checked in (a damaged one) */
void collect_cxx_modules_refused(const Host &h, const Options &o,
                                 Collected *out)
{
    Collector collector;
    char *dir = text_format("%s/src/test/cxx/modules-refused", h.source_root);
    const char *scratch = o.out_directory;
    if (!scratch)
        scratch = text_format("%s/build/vtest-generated", h.source_root);
    common::vector<char *> tests;
    const std::array<const char *, 1> mains = {"main.cpp"};
    files_below(dir, mains.data(), 1, &tests);
    for (char *file : tests) {
        char *name = text_dup(file);
        name[strlen(name) - strlen("/main.cpp")] = 0;
        char *units = text_format("%s/%s", dir, name);
        char *files = text_format("%s/modules-refused/%s", scratch, name);
        port::tree_make(files);
        char *path = text_format("-fprebuilt-module-path=%s", files);
        Test &test = collector.test(name)
                         .source(text_format("%s/main.cpp", units))
                         .directory(units);
        char **names = nullptr;
        int n = directory_names(units, ".cppm", &names);
        for (int i = 0; i < n; i++) {
            size_t length = 0;
            char *module = module_declared(
                file_text(text_format("%s/%s", units, names[i]), &length));
            if (!module)
                continue;
            if (char *colon = strchr(module, ':'))
                *colon = '-';
            test.probe({.argv = {"v++", "-std=c++20", "-nostdinc", "-x",
                                 "c++-module", "--precompile"},
                        .expectation = "",
                        .checks = check_silent});
            test.probe_argument(path);
            test.probe_argument(names[i]);
            test.probe_argument("-o");
            test.probe_argument(text_format("%s/%s.pcm", files, module));
        }
        test.probe({.argv = {"v++", "-std=c++20", "-nostdinc", "-fsyntax-only"},
                    .expectation = text_format("%s/main.cpp.stderr", units),
                    .checks = check_exit_matches_errors});
        test.probe_argument(path);
        size_t length = 0;
        common::vector<char *> flags;
        line_words(file_text(text_format("%s/main.cpp", units), &length),
                   "modules-flags", &flags);
        for (char *flag : flags)
            test.probe_argument(flag);
        test.probe_argument("main.cpp");
    }
    collector_cases("cxx-modules-refused", collector, h, o, out);
}

Suite cxx_modules_refused_suite = {
    .name = "cxx-modules-refused",
    .covers = "src/frontend/cplusplus src/test/cxx/modules-refused",
    .about = "the diagnostics of units that import modules "
             "(src/test/cxx/modules-refused)",
    .collect = collect_cxx_modules_refused,
    .snapshot = true};
SuiteRegistration cxx_modules_refused_registration(&cxx_modules_refused_suite);

struct AbiContext {
    const Host *h;
    const Options *o;
    const char *dir;
    const char *name;
    const char *caller;
    const char *callee;
    char *caller_source;
    char *callee_source;
};

void abi_declare(Test &test, const AbiContext *ctx)
{
    const Host &h = *ctx->h;
    const Options &o = *ctx->o;
    const char *dir = ctx->dir;
    char **names = nullptr;
    (void)names;
    const char *name = ctx->name;
    const char *caller = ctx->caller;
    const char *callee = ctx->callee;
    char *caller_source = ctx->caller_source;
    char *callee_source = ctx->callee_source;
    const std::array<const char *, 2> sources = {caller, callee};
    const std::array<char *, 2> texts = {caller_source, callee_source};
    for (size_t k = 0; k < 2; k++) {
        common::vector<char *> flags;
        common_flags(h, o, false, &flags);
        flags.push_back(text_dup("-I"));
        flags.push_back(text_format("%s/%s", dir, name));
        directive_words(texts[k], "abi-vflags", &flags);
        for (int v = 0; v < std::ssize(o.vflags); v++)
            flags.push_back(text_dup(o.vflags[v]));
        flags.push_back(text_dup(sources[k]));
        test.compile(flags);
    }
    test.with_runtime().with_cxx_runtime();
    char *xfail = directive_text(caller_source, "vcc-xfail-x86");
    if (!xfail)
        xfail = directive_text(caller_source, "vcc-xfail");
}

/* src/test/cxx/abi/NAME (caller.cpp, callee.cpp, both by vcc) of the tests that say `abi-cxx-x86_64`: the
   cross-compiler runs of the old src/scripts/vcc-abi.py were checked once, caller.expect is what clang++ printed */
void collect_cxx_abi(const Host &h, const Options &o, Collected *out)
{
    Collector collector;
    char *dir = text_format("%s/src/test/cxx/abi", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, "", &names);
    for (int i = 0; i < n; i++) {
        char *caller = text_format("%s/%s/caller.cpp", dir, names[i]);
        char *callee = text_format("%s/%s/callee.cpp", dir, names[i]);
        size_t length = 0;
        char *caller_source = file_text(caller, &length);
        char *callee_source = file_text(callee, &length);
        if (!caller_source || !callee_source)
            continue;
        if (!strstr(caller_source, "abi-cxx-x86_64")) {
            collector.drop(text_format("%s: arm64 Linux only", names[i]));
            continue;
        }
        if (!strcmp(
                h.cpu,
                "aarch64")) { /* `vcc-skip-arm64: WHY` in caller.cpp: the old arm64 runs left it out */
            if (char *why = directive_text(caller_source, "vcc-skip-arm64")) {
                collector.drop(text_format("%s: %s", names[i], why));
                continue;
            }
        }
        DirectiveSpec spec;
        if (!source_directives(h, o, collector, names[i], caller, caller_source,
                               &spec))
            continue;
        const AbiContext ctx = {.h = &h,
                                .o = &o,
                                .dir = dir,
                                .name = names[i],
                                .caller = caller,
                                .callee = callee,
                                .caller_source = caller_source,
                                .callee_source = callee_source};
        abi_declare(collector.test(names[i]).source(caller), &ctx);
    }
    collector_cases("cxx-abi", collector, h, o, out);
}

Suite cxx_abi_suite = {.name = "cxx-abi",
                       .covers =
                           "src/frontend/cplusplus src/frontend/cplusplus/sema",
                       .about = "C++ calling-convention tests "
                                "(src/test/cxx/abi), caller and callee by vcc",
                       .collect = collect_cxx_abi,
                       .native_c = true};
SuiteRegistration cxx_abi_registration(&cxx_abi_suite);

} // namespace

void cxx_runtime_add_to(const Host &h, Case *c)
{
    cxx_runtime_add(h, c);
}

void cxx_run_flags(const Host &h, const Options &o, bool hosted,
                   common::vector<char *> *flags)
{
    common_flags(h, o, hosted, flags);
}

} // namespace vtest_suite
