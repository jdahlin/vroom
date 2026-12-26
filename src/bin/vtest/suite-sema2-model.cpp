/*
 * The sema2-model suite: what sema2's model costs (doc/PLAN-sema2.md, "Measurements").  Generated programs
 * of the subset sema2 analyses, each at a few sizes, compiled in this process with
 * `v++ -std=c++20 -fsyntax-only -fcxx-analysis-statistics`; the report is the representation's sizes
 * once, then per program and size the records made, the bytes the tables hold, their persistent growths
 * (an allocation each, temporaries not counted), and the analysis's seconds and instructions (the
 * declarations analysed; the report and lowering are outside the interval).
 *
 * It fails when a program is not analysed (an error, a refusal, no statistics), and when a workload's
 * temporary allocations at a larger size exceed those at its smallest: the heap calls of the analysis
 * (owned.h's count) that are neither a table's growth nor the scratch stack's (which doubles, to the
 * longest list met), so that no temporary is made per declaration, statement or call.  Otherwise sizes and times are observations,
 * compared across commits by reading the report, never a threshold.  The workloads:
 *
 *   declarations  N namespace-scope variables
 *   functions     N function definitions
 *   references    N local variables, each initialized from a namespace-scope variable
 *   nesting       N block scopes, nested 8 deep, each declaring a variable from the enclosing block's;
 *                 the function's own scope declares none
 *   arity         N call statements of functions of 0 to 7 parameters, the arguments 8 fixed locals
 *   overloads     N call statements of an overload set of 8 functions, the same 8 locals
 *   enumerators   a scoped enumeration of N enumerators and N variables initialized from its last,
 *                 E::eN-1: its tables must be in the report, and the instructions per N may not
 *                 grow more than twofold from the smallest size to the largest (a walk of the
 *                 enumerators per E::name grows sixteenfold; where the CPU's counters are not
 *                 readable the bound is not checked)
 *
 * A rare workload: plain functions make no record of what few functions have.
 * A separate depth workload lowers two addition chains to assembly and bounds the
 * number of constant probes; a chain workload bounds the expressions of a chain of
 * member calls, p->next()->self()..., to linear in its length; a conversions workload converts a
 * class with 4 and with 64 conversion functions, which must make the same expressions (a candidate
 * keeps no record). The timing above still covers analysis alone.
 *
 * references is the one where a scope's names grow with N; arity and overloads keep the names fixed,
 * so that they measure calls and overload selection, not lookup in a growing scope.
 */
#include "check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace vtest_suite
{

namespace
{

/* line, a text_format's or text_dup's, appended to text and freed */
void append(common::vector<char> &text, char *line)
{
    for (const char *p = line; *p; p++)
        text.push_back(*p);
    free(line);
}

/* the program of `shape` at size n, its text */
char *workload(const char *shape, int n)
{
    common::vector<char> text;
    if (!strcmp(shape, "declarations")) {
        for (int i = 0; i < n; i++)
            append(text, text_format("int v%d;\n", i));
        append(text, text_dup("int main() { return 0; }\n"));
    } else if (!strcmp(shape, "functions")) {
        for (int i = 0; i < n; i++)
            append(text, text_format("int f%d(int a) { return a; }\n", i));
        append(text, text_dup("int main() { return 0; }\n"));
    } else if (!strcmp(shape, "references")) {
        for (int i = 0; i < 64; i++)
            append(text, text_format("int v%d;\n", i));
        append(text, text_dup("int main() {\n"));
        for (int i = 0; i < n; i++)
            append(text, text_format("  int r%d = v%d;\n", i, i % 64));
        append(text, text_dup("  return 0;\n}\n"));
    } else if (!strcmp(shape, "nesting")) {
        append(text, text_dup("int v;\nint main() {\n"));
        for (int i = 0; i < n / 8; i++) {
            append(text, text_dup("  { int b1 = v;\n"));
            for (int d = 2; d <= 8; d++)
                append(text, text_format("  { int b%d = b%d;\n", d, d - 1));
            for (int d = 0; d < 8; d++)
                append(text, text_dup("  }\n"));
        }
        append(text, text_dup("  return 0;\n}\n"));
    } else if (!strcmp(shape, "arity")) {
        for (int a = 0; a < 8; a++) {
            append(text, text_format("int g%d(", a));
            for (int p = 0; p < a; p++)
                append(text, text_format("%sint p%d",
                                         choose_text(p > 0, ", ", ""), p));
            append(text, text_dup(") { return 0; }\n"));
        }
        append(text, text_dup("int main() {\n"));
        for (int p = 0; p < 8; p++)
            append(text, text_format("  int x%d = 0;\n", p));
        for (int i = 0; i < n; i++) {
            int a = i % 8;
            append(text, text_format("  g%d(", a));
            for (int p = 0; p < a; p++)
                append(text,
                       text_format("%sx%d", choose_text(p > 0, ", ", ""), p));
            append(text, text_dup(");\n"));
        }
        append(text, text_dup("  return 0;\n}\n"));
    } else if (!strcmp(shape, "enumerators")) {
        append(text, text_dup("enum class E {"));
        for (int i = 0; i < n; i++)
            append(text,
                   text_format("%se%d", choose_text(i > 0, ", ", " "), i));
        append(text, text_dup(" };\n"));
        for (int i = 0; i < n; i++)
            append(text, text_format("E v%d = E::e%d;\n", i, n - 1));
        append(text, text_dup("int main() { return 0; }\n"));
    } else {
        for (int a = 1; a <= 8; a++) {
            append(text, text_dup("int h("));
            for (int p = 0; p < a; p++)
                append(text, text_format("%sint p%d",
                                         choose_text(p > 0, ", ", ""), p));
            append(text, text_dup(") { return 0; }\n"));
        }
        append(text, text_dup("int main() {\n"));
        for (int p = 0; p < 8; p++)
            append(text, text_format("  int x%d = 0;\n", p));
        for (int i = 0; i < n; i++) {
            int a = i % 8 + 1;
            append(text, text_dup("  h("));
            for (int p = 0; p < a; p++)
                append(text,
                       text_format("%sx%d", choose_text(p > 0, ", ", ""), p));
            append(text, text_dup(");\n"));
        }
        append(text, text_dup("  return 0;\n}\n"));
    }
    text.push_back(0);
    return text.data();
}

struct Measured {
    bool analysed = false;
    unsigned long records = 0, bytes = 0, grown = 0, scratch = 0;
    unsigned long long heap = 0;
    double seconds = 0;
    unsigned long long instructions = 0;
};

/* the statistics' lines read: "analysis-statistics: table\tNAME\tRECORDS\tROOM\tSIZE\tGROWN" and
   "analysis-statistics: scratch\tNAME\tROOM\tGROWN" and "analysis-statistics: time\tSECONDS\tINSTRUCTIONS" */
Measured read_statistics(const char *diagnostics, bool print_representation)
{
    Measured m;
    bool timed = false, tabled = false;
    for (const char *line = diagnostics; line && *line;) {
        const char *end = strchr(line, '\n');
        if (!end)
            end = line + strlen(line);
        unsigned long records = 0, room = 0, size = 0, grown = 0;
        std::array<char, 64> name{};
        if (sscanf(line, "analysis-statistics: table\t%63s\t%lu\t%lu\t%lu\t%lu",
                   name.data(), &records, &room, &size, &grown) == 5) {
            m.records += records;
            m.bytes += room * size;
            m.grown += grown;
            tabled = true;
        } else if (sscanf(line, "analysis-statistics: heap\t%llu", &m.heap) ==
                   1) {
        } else if (sscanf(line, "analysis-statistics: scratch\t%63s\t%lu\t%lu",
                          name.data(), &room, &grown) == 3) {
            m.scratch += grown;
        } else if (sscanf(line, "analysis-statistics: time\t%lf\t%llu",
                          &m.seconds, &m.instructions) == 2)
            timed = true;
        else if (!strncmp(line, "analysis-statistics: representation\t", 36)) {
            if (print_representation)
                printf("  %.*s\n", static_cast<int>(end - line - 33),
                       line + 33);
        } else if (strstr(line, "error:"))
            return m;
        line = end;
        if (*line)
            line++;
    }
    /* both the interval and the tables, or the report is incomplete */
    m.analysed = timed && tabled;
    return m;
}

/* One nonconstant leaf, at either end of a skewed tree. Probing every
   subtree from its root takes quadratic work in either direction. */
bool check_lowering_depth(int depth)
{
    char *path = text_format("build/vtest-sema2-model/depth-%d.cpp", depth);
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "sema2-model: cannot write %s\n", path);
        free(path);
        return false;
    }
    fputs("int left(int x) { return x", f);
    for (int i = 0; i < depth; i++)
        fputs(" + 1", f);
    fputs("; }\nint right(int x) { return ", f);
    for (int i = 0; i < depth; i++)
        fputs("1 + (", f);
    fputs("x", f);
    for (int i = 0; i < depth; i++)
        fputc(')', f);
    fputs("; }\n", f);
    if (fclose(f)) {
        free(path);
        return false;
    }
    std::array<char *, 7> args = {text_dup("-std=c++20"),
                                  text_dup("-fcxx-analysis-statistics"),
                                  text_dup("-O0"),
                                  text_dup("-S"),
                                  text_dup("-o"),
                                  text_dup("-"),
                                  path};
    char *diagnostics = nullptr;
    int status = compile_capture(nullptr, args.data(),
                                 static_cast<int>(args.size()), &diagnostics);
    for (char *arg : args)
        free(arg);
    const char *report = strstr(text_or_empty(diagnostics),
                                "analysis-statistics: constant-visits");
    unsigned long long visits = 0;
    bool measured =
        report && sscanf(report, "analysis-statistics: constant-visits\t%llu",
                         &visits) == 1;
    /* Two trees of 2N+1 arithmetic nodes. Allow two visits per node. */
    bool ok = status == 0 && measured && visits > 0 &&
              visits <= 4ULL * (2 * static_cast<unsigned>(depth) + 1);
    if (ok)
        printf("sema2-model: depth %d, %llu constant visits\n", depth, visits);
    else
        printf("FAIL depth-%d: expected linear constant visits\n%s", depth,
               text_or_empty(diagnostics));
    free(diagnostics);
    return ok;
}

/* A chain of `depth` calls through members, p->next()->next()...: each
   expression analysed once makes records linear in the chain (an object
   analysed again for its call doubled them per call). */
bool check_call_chain(int depth)
{
    char *path = text_format("build/vtest-sema2-model/chain-%d.cpp", depth);
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "sema2-model: cannot write %s\n", path);
        free(path);
        return false;
    }
    fputs("struct S { S *(*next)(); S *self(); };\nS *f(S *p) { return p", f);
    for (int i = 0; i < depth; i++)
        fputs("->next()->self()", f);
    fputs("; }\n", f);
    if (fclose(f)) {
        free(path);
        return false;
    }
    std::array<char *, 4> all = {text_dup("-std=c++20"),
                                 text_dup("-fsyntax-only"),
                                 text_dup("-fcxx-analysis-statistics"), path};
    char *diagnostics = nullptr;
    int status = compile_capture(nullptr, all.data(),
                                 static_cast<int>(all.size()), &diagnostics);
    for (char *arg : all)
        free(arg);
    const char *report = strstr(text_or_empty(diagnostics),
                                "analysis-statistics: table\texpressions\t");
    unsigned long records = 0;
    bool measured =
        report && sscanf(report, "analysis-statistics: table\texpressions\t%lu",
                         &records) == 1;
    /* Each link is two calls, each a few records (the callee's member, its
       pointer's read, the object's address, the call). */
    bool ok = status == 0 && measured &&
              records <= 16UL * static_cast<unsigned long>(depth) + 16;
    if (ok)
        printf("sema2-model: call chain %d, %lu expressions\n", depth, records);
    else
        printf("FAIL chain-%d: expected expressions linear in the chain\n%s",
               depth, text_or_empty(diagnostics));
    free(diagnostics);
    return ok;
}

/* The records of `table` after the analysis of the program at `path`
   (freed here), or -1 when it is not analysed. */
long table_records(char *path, const char *table)
{
    std::array<char *, 4> all = {text_dup("-std=c++20"),
                                 text_dup("-fsyntax-only"),
                                 text_dup("-fcxx-analysis-statistics"), path};
    char *diagnostics = nullptr;
    int status = compile_capture(nullptr, all.data(),
                                 static_cast<int>(all.size()), &diagnostics);
    char *line = text_format("analysis-statistics: table\t%s\t", table);
    const char *report = strstr(text_or_empty(diagnostics), line);
    long records = -1;
    if (status != 0 || !report ||
        sscanf(report + strlen(line), "%ld", &records) != 1) {
        printf("FAIL %s: not analysed\n%s", path, text_or_empty(diagnostics));
        records = -1;
    }
    free(line);
    free(diagnostics);
    for (char *arg : all)
        free(arg);
    return records;
}

/* One conversion of a class with `functions` conversion functions: each
   is a candidate ([over.match.conv]) whose call is made to read its type
   and given back, so the expressions do not grow with the candidates
   (kept, each candidate left a record nothing read again).  The
   expressions made, or -1 when not analysed. */
long conversion_candidates(int functions)
{
    char *path =
        text_format("build/vtest-sema2-model/conversions-%d.cpp", functions);
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "sema2-model: cannot write %s\n", path);
        free(path);
        return -1;
    }
    for (int i = 0; i < functions; i++)
        fprintf(f, "struct T%d {};\n", i);
    fputs("struct S {\n    operator long();\n", f);
    for (int i = 0; i < functions; i++)
        fprintf(f, "    operator T%d *();\n", i);
    fputs("};\nlong f(S s) { long x = s; return x; }\n", f);
    if (fclose(f)) {
        free(path);
        return -1;
    }
    return table_records(path, "expressions");
}

/* Functions with nothing few have (a virtual table slot, attributes, a
   deduced return type, ...) make no record of those; a virtual one does. */
bool check_rare_functions()
{
    char *path = text_dup("build/vtest-sema2-model/rare-functions.cpp");
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "sema2-model: cannot write %s\n", path);
        free(path);
        return false;
    }
    for (int i = 0; i < 64; i++)
        fprintf(f, "int f%d(int x) { return x + %d; }\n", i, i);
    fputs("struct S {\n    S() {}\n    int m(int x) const { return x; }\n"
          "    virtual int v();\n};\n",
          f);
    if (fclose(f)) {
        free(path);
        return false;
    }
    long records = table_records(path, "rare functions");
    if (records < 0)
        return false;
    if (records != 1) {
        printf("FAIL rare: %ld records of what few functions have, for one "
               "virtual function among 66 plain ones\n",
               records);
        return false;
    }
    printf("sema2-model: rare functions, 1 record of 67 functions\n");
    return true;
}

bool check_conversion_candidates()
{
    long few = conversion_candidates(4);
    long many = conversion_candidates(64);
    if (few < 0 || many < 0)
        return false;
    if (many > few) {
        printf("FAIL conversions: %ld expressions of 64 candidates, %ld of "
               "4: a candidate keeps a record\n",
               many, few);
        return false;
    }
    printf("sema2-model: conversion candidates 4 and 64, %ld expressions\n",
           many);
    return true;
}

int run_sema2_model(const Host &, const Options &o)
{
    static constexpr std::array<const char *, 7> shapes = {
        "declarations", "functions", "references", "nesting",
        "arity",        "overloads", "enumerators"};
    static constexpr std::array<int, 3> sizes = {500, 2000, 8000};
    mkdir("build", 0777);
    mkdir("build/vtest-sema2-model", 0777);
    int failures = 0;
    printf("sema2-model: representation (type, bytes, alignment)\n");
    bool first = true;
    for (const char *shape : shapes) {
        /* -k WORD: the workloads whose name has it */
        if (!o.filters.empty() && !strstr(shape, o.filters[0]))
            continue;
        /* the smallest size's temporary allocations, which no larger one
           may exceed */
        long long smallest_temporary = -1;
        /* the smallest size's instructions per N (enumerators) */
        unsigned long long smallest_per_n = 0;
        for (int n : sizes) {
            char *path =
                text_format("build/vtest-sema2-model/%s-%d.cpp", shape, n);
            char *source = workload(shape, n);
            FILE *f = fopen(path, "wb");
            if (!f) {
                fprintf(stderr, "sema2-model: cannot write %s\n", path);
                return 1;
            }
            fputs(source, f);
            fclose(f);
            free(source);
            std::array<char *, 5> args = {
                text_dup("-std=c++20"), text_dup("-fsyntax-only"),
                text_dup("-fcxx-analysis-statistics"),
                text_dup("-fno-color-diagnostics"), path};
            char *diagnostics = nullptr;
            int status =
                compile_capture(nullptr, args.data(),
                                static_cast<int>(args.size()), &diagnostics);
            Measured m = read_statistics(diagnostics, first);
            if (first)
                printf("sema2-model: workload, N, records, table bytes, "
                       "growths, scratch growths, ms, instructions per N\n");
            first = false;
            if (status != 0 || !m.analysed) {
                printf("FAIL %s-%d: not analysed\n%s", shape, n,
                       text_or_empty(diagnostics));
                failures++;
                continue;
            }
            printf("  %-12s %6d %8lu %10lu %4lu %4lu %8.2f %10llu\n", shape, n,
                   m.records, m.bytes, m.grown, m.scratch, m.seconds * 1000,
                   m.instructions / static_cast<unsigned long long>(n));
            long long temporary = static_cast<long long>(m.heap) -
                                  static_cast<long long>(m.grown) -
                                  static_cast<long long>(m.scratch);
            unsigned long long per_n =
                m.instructions / static_cast<unsigned long long>(n);
            if (!strcmp(shape, "enumerators")) {
                if (!strstr(diagnostics, "table\tenumerations\t") ||
                    !strstr(diagnostics, "table\tenumerators\t")) {
                    printf("FAIL %s-%d: no enumeration or enumerator table "
                           "in the report\n",
                           shape, n);
                    failures++;
                }
                if (!smallest_per_n)
                    smallest_per_n = per_n;
                else if (per_n > 2 * smallest_per_n) {
                    printf("FAIL %s-%d: %llu instructions per N, %llu at the "
                           "smallest size: a lookup walks the enumerators\n",
                           shape, n, per_n, smallest_per_n);
                    failures++;
                }
            }
            if (smallest_temporary < 0)
                smallest_temporary = temporary;
            else if (temporary > smallest_temporary) {
                printf("FAIL %s-%d: %lld temporary allocations, %lld at the "
                       "smallest size: a temporary grows with the program\n",
                       shape, n, temporary, smallest_temporary);
                failures++;
            }
            free(diagnostics);
        }
    }
    if (o.filters.empty() || strstr("depth", o.filters[0]))
        for (int depth : {32, 128})
            if (!check_lowering_depth(depth))
                failures++;
    if (o.filters.empty() || strstr("chain", o.filters[0]))
        for (int depth : {8, 64})
            if (!check_call_chain(depth))
                failures++;
    if (o.filters.empty() || strstr("conversions", o.filters[0]))
        if (!check_conversion_candidates())
            failures++;
    if (o.filters.empty() || strstr("rare", o.filters[0]))
        if (!check_rare_functions())
            failures++;
    printf("sema2-model: %d workloads failed\n", failures);
    return failures != 0;
}

Suite sema2_model_suite = {
    .name = "sema2-model",
    .covers = "src/frontend/cplusplus/sema2/storage",
    .about =
        "-fcxx-analysis-statistics on generated programs: the model's sizes, "
        "records, "
        "table bytes and growths, analysis time, temporary allocations "
        "and lowering visits",
    .run = run_sema2_model};
SuiteRegistration sema2_model_registration(&sema2_model_suite);

} // namespace

} // namespace vtest_suite
