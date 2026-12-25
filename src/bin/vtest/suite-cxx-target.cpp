// The cxx-target suite: what v++ does for the Windows x64 targets of the C and C++ front ends,
// with no object model behind them yet (replaces cxx-msvc-comdat.py, vcc-msvc-model.py,
// cxx-win64-model.py and cxx-layout-ms.py).  The expectations that were clang's answers (the
// LLP64 predefined macros, the record layouts of src/test/cxx/layout-ms: `// LAYOUT:` lines) are
// written down here and in the fixtures.
//   msvc-selectany   -S puts each selectany variable of msvc-selectany.cpp in a discard section;
//                    a thrown object's copy constructor (msvc-thrown-copy.cpp)
//   coff-weak        weak definitions are weak externals, vague linkage COMDATs (coff-weak.c, .cpp)
//   msvc-pointer-casts  a pointer cast to a smaller integer: accepted for msvc, an error for Linux
//   c-msvc-model     datamodel.c passes -fsyntax-only and -c for the MSVC triple, both spellings
//   win64-model      win64-llp64.cpp: every claim well-formed, the six LLP64 macros, objects written
//   layout-ms/NAME   the `microsoft-layout-claims` dump of each fixture, then the MSVC target
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include <array>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

struct TargetContext {
    char *root = nullptr;
    char *scratch = nullptr;
    common::vector<char *> fixtures;        /* layout-ms file names */
    common::vector<char *> ms_fixtures;     /* mangle-ms file names */
    common::vector<char *> random_fixtures; /* layout-ms-random file names */
};

TargetContext target;

struct Run {
    int status = 0;
    char *err = nullptr;
    char *out = nullptr;
};

Run vxx_run(std::initializer_list<const char *> flags, const char *source,
            const char *extra = nullptr, const char *extra2 = nullptr)
{
    common::vector<char *> args;
    for (const char *f : flags)
        args.push_back(text_dup(f));
    if (extra)
        args.push_back(text_dup(extra));
    if (extra2)
        args.push_back(text_dup(extra2));
    args.push_back(text_format("%s/%s", target.root, source));
    Run r;
    r.status = compile_capture(target.root, args.data(),
                               static_cast<int>(args.size()), &r.err, &r.out);
    return r;
}

/* the length of the line at LINE and the start of the next one (null at the end) */
const char *next_line(const char *line, size_t *n)
{
    const char *eol = strchr(line, '\n');
    if (!eol) {
        *n = strlen(line);
        return nullptr;
    }
    *n = static_cast<size_t>(eol - line);
    return eol + 1;
}

char *object_path(int index)
{
    return text_format("%s/target-%d.obj", target.scratch, index);
}

char *selectany_judge()
{
    Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                     "-fms-extensions", "-S", "-o", "-"},
                    "src/test/cxx/target/msvc-selectany.cpp");
    /* the output is the assembly; -o - and the source order are the compile's own: rerun without
       the source last problem */
    if (r.status)
        return text_format("msvc selectany: %s", r.err);
    for (const char *mangled : std::array<const char *, 4>{
             "?zero@@3HA", "?five@@3HA", "?seven@@3HB", "?x@S@@2HA"}) {
        char *tail = text_format("$%s\",", mangled);
        char *discard = text_format(",discard,\"%s\"", mangled);
        bool found = false;
        for (const char *line = r.out; line && *line && !found;) {
            size_t n = 0;
            const char *next = next_line(line, &n);
            char *copy = static_cast<char *>(malloc(n + 1));
            memcpy(copy, line, n);
            copy[n] = 0;
            if (strstr(copy, ".section\t\"") && strstr(copy, tail) &&
                strstr(copy, discard))
                found = true;
            free(copy);
            line = next;
        }
        if (!found)
            return text_format("%s: not in a discard (COMDAT) section",
                               mangled);
    }
    return nullptr;
}

/* a line of the assembly TEXT ends with DIRECTIVE and then NAME */
bool has_line(const char *text, const char *directive, const char *name)
{
    char *end = text_format("%s%s\n", directive, name);
    bool found = strstr(text, end) != nullptr;
    free(end);
    return found;
}

struct WeakRun {
    const char *language = nullptr;
    const char *standard = nullptr;
    const char *source = nullptr;
    const char *analysis = nullptr;
    bool selectany = false;
};

/* weak definitions are weak externals (.weak), which another object's
   definition replaces; vague linkage is a COMDAT (discard) */
char *coff_weak_judge()
{
    const char *cxx_source = "src/test/cxx/target/coff-weak.cpp";
    const std::array<WeakRun, 3> runs = {
        WeakRun{.language = "c",
                .standard = "-std=gnu11",
                .source = "src/test/cxx/target/coff-weak.c"},
        WeakRun{.language = "c++",
                .standard = "-std=c++20",
                .source = cxx_source,
                .selectany = true},
        WeakRun{.language = "c++",
                .standard = "-std=c++20",
                .source = cxx_source,
                .analysis = "-fsema2",
                .selectany = true}};
    for (const auto &run : runs) {
        Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", run.language,
                         run.standard, "-S", "-o", "-"},
                        run.source, run.analysis);
        const char *name_of_run = run.standard;
        if (run.analysis)
            name_of_run = run.analysis;
        if (r.status)
            return text_format("%s: %s", name_of_run, r.err);
        for (const char *name :
             {"weak_function", "weak_variable", "weak_zero"}) {
            if (!has_line(r.out, "\t.weak\t", name))
                return text_format("%s: %s: not a weak external", name_of_run,
                                   name);
            if (has_line(r.out, ",discard,", name))
                return text_format("%s: %s: in a COMDAT", name_of_run, name);
        }
        for (const char *name : {"inline_function", "any_variable"}) {
            if (!run.selectany && !strcmp(name, "any_variable"))
                continue;
            if (!has_line(r.out, ",discard,", name) ||
                has_line(r.out, "\t.weak\t", name))
                return text_format("%s: %s: not a COMDAT", name_of_run, name);
        }
    }
    return nullptr;
}

/* the copy constructor cl.exe's runtime calls for a caught object:
   X(const X&), clang's choice, whatever the order of declaration */
char *thrown_copy_judge()
{
    Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                     "-fexceptions", "-S", "-o", "-"},
                    "src/test/cxx/target/msvc-thrown-copy.cpp");
    if (r.status)
        return text_format("msvc thrown copy: %s", r.err);
    if (!strstr(r.out, "_ZN1XC1ERKS_") || strstr(r.out, "_ZN1XC1ERVKS_"))
        return text_dup("a thrown X is not copied by X(const X&)");
    return nullptr;
}

char *casts_judge()
{
    const char *cast = "src/test/cxx/target/msvc-pointer-to-small-int.cpp";
    for (int k = 0; k < 2; k++) {
        const char *triple = "--target=x86_64-pc-windows-msvc";
        if (k == 1)
            triple = "--target=x86_64-linux-gnu";
        bool rejected = k == 1;
        const char *should = "accepted";
        if (rejected)
            should = "an error";
        Run r = vxx_run({triple, "-x", "c++", "-fsyntax-only"}, cast);
        bool diagnosed =
            r.status == 1 && strstr(r.err, "expr.reinterpret.cast");
        if (rejected != diagnosed || (!rejected && r.status))
            return text_format("%s: a pointer cast to a smaller integer should "
                               "be %s: %s",
                               triple, should, r.err);
    }
    const char *nul = "src/test/cxx/target/msvc-nullptr-to-small-int.cpp";
    for (const char *triple : std::array<const char *, 2>{
             "--target=x86_64-pc-windows-msvc", "--target=x86_64-linux-gnu"}) {
        Run r = vxx_run({triple, "-x", "c++", "-fsyntax-only"}, nul);
        if (r.status != 1 || !strstr(r.err, "expr.reinterpret.cast"))
            return text_format("%s: reinterpret_cast<short>(nullptr) should "
                               "be an error: %s",
                               triple, r.err);
    }
    return nullptr;
}

char *c_model_judge(int index)
{
    const char *source = "src/test/msvc-interop/datamodel.c";
    for (int spelling = 0; spelling < 2; spelling++) {
        const char *a = "--target=x86_64-pc-windows-msvc";
        const char *b = nullptr;
        if (spelling == 1) {
            a = "-target";
            b = "x86_64-pc-windows-msvc";
        }
        Run r = vxx_run({"-x", "c", "-std=c17", "-fsyntax-only"}, source, a, b);
        if (r.status || *r.err)
            return text_format("MSVC C model rejected: %s", r.err);
        char *obj = object_path(index);
        common::vector<char *> args;
        for (const char *f : std::array<const char *, 6>{"-x", "c", "-std=c17",
                                                         "-c", a, nullptr})
            if (f)
                args.push_back(text_dup(f));
        if (b)
            args.push_back(text_dup(b));
        args.push_back(text_format("%s/%s", target.root, source));
        args.push_back(text_dup("-o"));
        args.push_back(obj);
        char *err = nullptr;
        int status =
            compile_capture(target.root, args.data(),
                            static_cast<int>(args.size()), &err, nullptr);
        bool made = access(obj, F_OK) == 0;
        unlink(obj);
        if (status || !made)
            return text_format("MSVC C object generation failed: %s", err);
    }
    return nullptr;
}

/* every line of the dump is "... well-formed" */
bool all_well_formed(const char *out)
{
    int lines = 0;
    for (const char *line = out; line && *line;) {
        size_t n = 0;
        const char *next = next_line(line, &n);
        const char *tail = " well-formed";
        size_t k = strlen(tail);
        if (n < k || strncmp(line + n - k, tail, k))
            return false;
        lines++;
        line = next;
    }
    return lines > 0;
}

char *win64_judge(int index)
{
    const char *source = "src/test/cxx/target/win64-llp64.cpp";
    Run r = vxx_run({"--target=x86_64-w64-mingw32", "-x", "c++", "-std=c++20",
                     "-fsyntax-only", "-fcxx-dump=analysis"},
                    source);
    if (r.status || *r.err || !all_well_formed(r.out))
        return text_format("Windows x64 analysis failed: %s%s", r.out, r.err);
    /* the macros clang gives for the target (checked when written) */
    char *empty = text_format("%s/empty.cpp", target.scratch);
    FILE *f = fopen(empty, "wb");
    if (f)
        fclose(f);
    common::vector<char *> args;
    for (const char *a :
         std::array<const char *, 8>{"--target=x86_64-w64-mingw32", "-x", "c++",
                                     "-std=c++20", "-dM", "-E", empty, nullptr})
        if (a)
            args.push_back(text_dup(a));
    char *err = nullptr, *defs = nullptr;
    compile_capture(target.root, args.data(), static_cast<int>(args.size()),
                    &err, &defs);
    const std::array<const char *, 6> wanted = {
        "#define __SIZE_TYPE__ long long unsigned int\n",
        "#define __PTRDIFF_TYPE__ long long int\n",
        "#define __SIZEOF_LONG__ 4\n",
        "#define __SIZEOF_POINTER__ 8\n",
        "#define __LDBL_MANT_DIG__ 64\n",
        "#define __WCHAR_WIDTH__ 16\n"};
    for (const char *w : wanted) {
        char *at = strstr(defs, w);
        if (!at || (at != defs && at[-1] != '\n'))
            return text_format("Windows x64 macros differ: no %s", w);
    }
    for (int k = 0; k < 3; k++) {
        std::array<const char *, 2> mode = {"--target=x86_64-w64-mingw32",
                                            nullptr};
        if (k == 1)
            mode[0] = "--target=x86_64-pc-windows-msvc";
        if (k == 2)
            mode[0] = "-target";
        common::vector<char *> a;
        a.push_back(text_dup(mode[0]));
        if (k == 2)
            a.push_back(text_dup("x86_64-pc-windows-msvc"));
        for (const char *x : {"-x", "c++", "-std=c++20"})
            a.push_back(text_dup(x));
        int base = static_cast<int>(a.size());
        a.push_back(text_dup("-fsyntax-only"));
        a.push_back(text_dup("-fcxx-dump=analysis"));
        a.push_back(text_format("%s/%s", target.root, source));
        char *e = nullptr, *o = nullptr;
        int status = compile_capture(target.root, a.data(),
                                     static_cast<int>(a.size()), &e, &o);
        if (k > 0 && (status || *e || !all_well_formed(o)))
            return text_format("MSVC x64 analysis failed: %s\n%s", o, e);
        /* -c: the object is written (the MinGW one and both MSVC spellings) */
        a.resize(static_cast<size_t>(base));
        a.push_back(text_dup("-c"));
        a.push_back(text_format("%s/%s", target.root, source));
        a.push_back(text_dup("-o"));
        char *obj = object_path(index * 4 + k);
        a.push_back(obj);
        status = compile_capture(target.root, a.data(),
                                 static_cast<int>(a.size()), &e, nullptr);
        bool made = access(obj, F_OK) == 0;
        unlink(obj);
        if (status || !made)
            return text_format("object generation failed (%d): %s", k, e);
    }
    return nullptr;
}

/* the dump the fixture's annotations expect, one claim a line */
char *layout_expected(const char *text, char **problem)
{
    char *expected = text_dup("");
    char *current = nullptr;
    for (const char *line = text; line && *line;) {
        size_t n = 0;
        const char *next = next_line(line, &n);
        char *l = static_cast<char *>(malloc(n + 1));
        memcpy(l, line, n);
        l[n] = 0;
        if (!strncmp(l, "// UNSUPPORTED: ", 16)) {
            current = nullptr;
            expected = text_format("%sunsupported\t%s\n", expected, l + 16);
        }
        if (!strncmp(l, "// LAYOUT: ", 11)) {
            std::array<char *, 5> w = {};
            size_t count = 0;
            char *rest = l + 11;
            for (char *tok = nullptr; (tok = strsep(&rest, " \t"));)
                if (*tok && count < w.size())
                    w[count++] = tok;
            if (count == 4 && !strcmp(w[0], "record")) {
                current = text_dup(w[1]);
                expected = text_format("%s%s\t%s\t%s\t%s\n", expected, w[0],
                                       w[1], w[2], w[3]);
            } else if (count == 4 && !strcmp(w[0], "field") && current &&
                       !strcmp(w[1], current)) {
                expected =
                    text_format("%sfield\t%s\t%s\n", expected, w[3], w[2]);
            } else
                *problem = text_format("malformed layout annotation: %s", l);
        }
        free(l);
        line = next;
    }
    return expected;
}

char *layout_judge(int index)
{
    const char *name = target.fixtures[index];
    char *relative = text_format("src/test/cxx/layout-ms/%s", name);
    char *path = text_format("%s/%s", target.root, relative);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    char *problem = nullptr;
    char *expected = layout_expected(text, &problem);
    if (problem)
        return problem;
    if (!*expected)
        return text_dup("no layout annotations");
    Run dump = vxx_run({"-x", "c++", "-std=c++20", "-fsyntax-only",
                        "-fcxx-dump=microsoft-layout-claims"},
                       relative);
    if (dump.status || strcmp(dump.out, expected))
        return text_format("expected:\n%sgot:\n%svpp stderr: %s", expected,
                           dump.out, dump.err);
    Run msvc = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                        "-std=c++20", "-fsyntax-only"},
                       relative);
    bool ok = false;
    if (strstr(expected, "unsupported\t"))
        ok = msvc.status != 0 && strstr(msvc.err, "[impl.msvc.layout]");
    else
        ok = msvc.status == 0 && !*msvc.err;
    if (!ok)
        return text_format("MSVC target: %s", msvc.err);
    return nullptr;
}

/* every `// MSVC: SYMBOL` line of a fixture, '\n' around each */
char *msvc_expected(const char *text)
{
    char *all = text_dup("\n");
    for (const char *line = text; line && *line;) {
        size_t n = 0;
        const char *next = next_line(line, &n);
        if (n > 9 && !strncmp(line, "// MSVC: ", 9)) {
            size_t end = 9;
            while (end < n && line[end] != ' ' && line[end] != '\t' &&
                   line[end] != '\r')
                end++;
            all = text_format("%s%.*s\n", all, static_cast<int>(end - 9),
                              line + 9);
        }
        line = next;
    }
    return all;
}

int refusal_count_of(const char *text)
{
    const char *at = strstr(text, "// MSVC-UNSUPPORTED: ");
    if (!at)
        return 0;
    return atoi(at + 21);
}

/* the sorted set comparison of two '\n'-bounded name lists: the names of A not in B */
char *names_missing(const char *a, const char *b)
{
    char *missing = text_dup("");
    for (const char *line = a + 1; line && *line;) {
        size_t n = 0;
        const char *next = next_line(line, &n);
        if (n) {
            char *needle = text_format("\n%.*s\n", static_cast<int>(n), line);
            if (!strstr(b, needle))
                missing =
                    text_format("%s %.*s", missing, static_cast<int>(n), line);
            free(needle);
        }
        line = next;
    }
    return missing;
}

/* the first tab-separated field of each line of the dump, '\n' around; unsupported counted apart */
char *dump_names(const char *out, int *refusals)
{
    char *names = text_dup("\n");
    *refusals = 0;
    for (const char *line = out; line && *line;) {
        size_t n = 0;
        const char *next = next_line(line, &n);
        size_t field = 0;
        while (field < n && line[field] != '\t')
            field++;
        if (field == 11 && !strncmp(line, "unsupported", 11))
            (*refusals)++;
        else
            names =
                text_format("%s%.*s\n", names, static_cast<int>(field), line);
        line = next;
    }
    return names;
}

char *mangle_ms_judge(int index)
{
    const char *name = target.ms_fixtures[index];
    char *relative = text_format("src/test/cxx/mangle-ms/%s", name);
    size_t length = 0;
    char *text =
        file_text(text_format("%s/%s", target.root, relative), &length);
    if (!text)
        return text_dup("cannot read the fixture");
    char *expected = msvc_expected(text);
    int expected_refusals = refusal_count_of(text);
    if (!strcmp(expected, "\n") && !expected_refusals)
        return text_dup("no expectations");
    Run dump =
        vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++", "-std=c++20",
                 "-nostdinc", "-fsyntax-only", "-fcxx-dump=microsoft-symbols"},
                relative);
    if (dump.status)
        return text_format("v++: %s", dump.err);
    int refusals = 0;
    char *names = dump_names(dump.out, &refusals);
    char *missing = names_missing(expected, names);
    char *unexpected = names_missing(names, expected);
    if (*missing || *unexpected || refusals != expected_refusals)
        return text_format("missing%s, unexpected%s, refusals %d, expected %d",
                           missing, unexpected, refusals, expected_refusals);
    return nullptr;
}

/* the symbols of the normal dump on the MSVC target are Microsoft's; and every fundamental type and
   operator code of the mangler has a fixture */
char *mangle_ms_model_judge()
{
    char *all = text_dup("\n");
    for (int i = 0; i < std::ssize(target.ms_fixtures); i++) {
        size_t length = 0;
        char *text = file_text(text_format("%s/src/test/cxx/mangle-ms/%s",
                                           target.root, target.ms_fixtures[i]),
                               &length);
        if (text)
            all = text_format("%s%s", all, msvc_expected(text) + 1);
    }
    for (const char *stem : std::array<const char *, 3>{
             "basics", "fundamental-single", "pointers"}) {
        char *relative = text_format("src/test/cxx/mangle-ms/%s.cpp", stem);
        size_t length = 0;
        char *text =
            file_text(text_format("%s/%s", target.root, relative), &length);
        if (!text)
            return text_format("cannot read %s", relative);
        char *expected = msvc_expected(text);
        Run dump = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                            "-std=c++20", "-nostdinc", "-fsyntax-only",
                            "-fcxx-dump=symbols"},
                           relative);
        int refusals = 0;
        char *names = dump_names(dump.out, &refusals);
        char *missing = names_missing(expected, names);
        char *unexpected = names_missing(names, expected);
        if (dump.status || *dump.err || *missing || *unexpected || refusals)
            return text_format("%s: MSVC target symbols differ: %s", stem,
                               dump.err);
    }
    size_t length = 0;
    char *mangler = file_text(
        text_format("%s/src/frontend/cplusplus/abi/microsoft/mangling.cpp",
                    target.root),
        &length);
    if (!mangler)
        return text_dup("cannot read the Microsoft mangler");
    char *fundamental =
        strstr(mangler, "static const char *microsoft_fundamental");
    char *operators = strstr(mangler, "static const char *microsoft_operator");
    char *end = strstr(mangler, "struct MicrosoftNames");
    if (!fundamental || !operators || !end || operators < fundamental ||
        end < operators)
        return text_dup(
            "the mangler's tables are not where the suite reads them");
    int types = 0;
    char *missing_types = text_dup("");
    for (const char *p = fundamental; p < operators;) {
        p = strstr(p, "case FundamentalType::");
        if (!p || p >= operators)
            break;
        p += 22;
        const char *e = p;
        while (isalnum(static_cast<unsigned char>(*e)) || *e == '_')
            e++;
        char *name = text_format("%.*s", static_cast<int>(e - p), p);
        const char *r = e;
        if (*r == ':')
            r++;
        while (isspace(static_cast<unsigned char>(*r)))
            r++;
        if (strncmp(r, "return \"", 8))
            continue;
        r += 8;
        const char *q = strchr(r, '"');
        char *code = text_format("%.*s", static_cast<int>(q - r), r);
        types++;
        const char *signature_head = "";
        if (!strcmp(name, "Void"))
            signature_head = "XZ";
        char *signature = text_format("%s%s", signature_head, "");
        if (!*signature)
            signature = text_format("%s@Z", code);
        char *needle = text_format("\n?t_%s@@YAX%s\n", name, signature);
        if (!strstr(all, needle))
            missing_types = text_format("%s %s", missing_types, name);
        p = q;
    }
    int codes = 0;
    char *missing_codes = text_dup("");
    for (const char *p = operators; p < end;) {
        p = strstr(p, "case PreprocessingOpOrPunc::");
        if (!p || p >= end)
            break;
        p += 28;
        const char *r = strstr(p, "return \"?");
        const char *next_case = strstr(p, "case PreprocessingOpOrPunc::");
        if (!r || (next_case && next_case < r))
            continue;
        r += 8;
        const char *q = strchr(r, '"');
        char *code = text_format("%.*s", static_cast<int>(q - r), r);
        codes++;
        char *needle = text_format("\n?%s", code);
        if (!strstr(all, needle))
            missing_codes = text_format("%s %s", missing_codes, code);
        p = q;
    }
    if (!types || *missing_types)
        return text_format("untested fundamental types:%s", missing_types);
    if (!codes || *missing_codes)
        return text_format("untested operator codes:%s", missing_codes);
    return nullptr;
}

/* a generated file of random records whose static_asserts hold clang's layout: none may fail; the records
   v++ refuses ([impl.msvc.layout]) are counted in the file's `// REFUSALS: N` line */
char *random_layout_judge(int index)
{
    const char *name = target.random_fixtures[index];
    char *relative = text_format("src/test/cxx/layout-ms-random/%s", name);
    size_t length = 0;
    char *text =
        file_text(text_format("%s/%s", target.root, relative), &length);
    if (!text)
        return text_dup("cannot read the file");
    const char *tag = strstr(text, "// REFUSALS: ");
    if (!tag)
        return text_dup("no REFUSALS line");
    int wanted = atoi(tag + 13);
    Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                     "-std=c++20", "-fsyntax-only"},
                    relative);
    int failed = 0, refused = 0;
    char *first = nullptr;
    for (const char *line = r.err; line && *line;) {
        size_t n = 0;
        const char *next = next_line(line, &n);
        char *copy = text_format("%.*s", static_cast<int>(n), line);
        if (strstr(copy, "static assertion failed")) {
            failed++;
            if (!first)
                first = copy;
        } else if (strstr(copy, "impl.msvc.layout"))
            refused++;
        line = next;
    }
    if (failed)
        return text_format("%d layouts differ from clang's, first: %s", failed,
                           first);
    if (refused != wanted)
        return text_format("%d records refused, the file says %d", refused,
                           wanted);
    return nullptr;
}

constexpr int fixed_cases = 6;

char *judge_target(void *, const Instance &instance)
{
    int index = instance.index;
    switch (index) {
    case 0:
        if (char *bad = thrown_copy_judge())
            return bad;
        return selectany_judge();
    case 1:
        return casts_judge();
    case 2:
        return c_model_judge(index);
    case 3:
        return win64_judge(index);
    case 4:
        return mangle_ms_model_judge();
    case 5:
        return coff_weak_judge();
    default:
        if (index - fixed_cases < std::ssize(target.fixtures))
            return layout_judge(index - fixed_cases);
        if (index - fixed_cases - std::ssize(target.fixtures) <
            std::ssize(target.ms_fixtures))
            return mangle_ms_judge(index - fixed_cases -
                                   static_cast<int>(target.fixtures.size()));
        return random_layout_judge(index - fixed_cases -
                                   static_cast<int>(target.fixtures.size()) -
                                   static_cast<int>(target.ms_fixtures.size()));
    }
}

int run_target(const Host &h, const Options &o)
{
    target.root = text_dup(h.source_root);
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    target.scratch = text_format("%s/cxx-target", scratch);
    if (!port::tree_make(target.scratch))
        return 1;
    char *dir = text_format("%s/src/test/cxx/layout-ms", h.source_root);
    const std::array<const char *, 1> suffixes = {".cpp"};
    files_below(dir, suffixes.data(), 1, &target.fixtures);
    Collector collector;
    collector.test("msvc-selectany");
    collector.test("msvc-pointer-casts");
    collector.test("c-msvc-model");
    collector.test("win64-model");
    collector.test("mangle-ms/model");
    collector.test("coff-weak");
    char *ms_dir = text_format("%s/src/test/cxx/mangle-ms", h.source_root);
    files_below(ms_dir, suffixes.data(), 1, &target.ms_fixtures);
    char *random_dir =
        text_format("%s/src/test/cxx/layout-ms-random", h.source_root);
    files_below(random_dir, suffixes.data(), 1, &target.random_fixtures);
    for (int i = 0; i < std::ssize(target.fixtures); i++)
        collector.test(text_format("layout-ms/%s", target.fixtures[i]));
    for (int i = 0; i < std::ssize(target.ms_fixtures); i++)
        collector.test(text_format("mangle-ms/%s", target.ms_fixtures[i]));
    for (int i = 0; i < std::ssize(target.random_fixtures); i++)
        collector.test(
            text_format("layout-ms-random/%s", target.random_fixtures[i]));
    return collector_run("cxx-target", collector, judge_target, nullptr, o,
                         true);
}

Suite target_suite = {
    .name = "cxx-target",
    .covers = "src/frontend/cplusplus src/test/cxx/layout-ms "
              "src/test/cxx/layout-ms-random src/test/cxx/mangle-ms "
              "src/test/cxx/target src/test/msvc-interop",
    .about = "the Windows x64 targets of the C and C++ front "
             "ends: data models, selectany, MS layouts",
    .run = run_target};
SuiteRegistration target_registration(&target_suite);

} // namespace

} // namespace vtest_suite
