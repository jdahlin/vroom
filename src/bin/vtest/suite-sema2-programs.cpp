/*
 * The sema2-programs and sema2-run suites (doc/PLAN-sema2-migration.md, "Verification"): cxx-run's programs
 * (src/test/cxx/run, their flags, units, expectations and clang's symbols) through -fsema2.
 *
 * sema2-programs compiles each C++20 program and says what became of it:
 *
 *   compiles   every source compiled: sema2-run builds, runs and judges it
 *   not-yet    sema2 refused something: the first refused subclause is recorded
 *   rejects    an error in a program clang compiles: sema2 is wrong
 *   crash      the compile ended abnormally, or failed a check of its own
 *
 * src/test/cxx/sema2/programs.tsv is the expectation, a ratchet: a program that compiled must go on compiling, and one
 * may not become rejected: lifting a refusal in front of a wrong rule means fixing the rule or refusing there.  --bless
 * writes the new answers, and refuses while a program is newly rejected.
 *
 * sema2-run is cxx-run, at any -O, of the programs the file says compile.
 */
#include "check.h"
#include "collector.h"
#include "cxx-programs.h"
#include "sema2-corpus.h"
#include "sema2-inventory.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

enum class Fate : uint8_t { Compiles, NotYet, Rejects, Crash };
constexpr std::array<const char *, 4> fate_names = {"compiles", "not-yet",
                                                    "rejects", "crash"};

struct Program {
    const Case *built = nullptr;
    const char *name = nullptr; /* without the suite */
    Fate fate = Fate::Compiles;
    char *detail = nullptr;
    common::vector<InventoryUnit *> units; /* its C++20 sources' compiles */
};

struct Programs {
    common::vector<Program> list;
    char *expectation = nullptr; /* the file's text, "\n" first */
    char *sources = nullptr;     /* the checkout's src/, "/" last */
    const char *root = nullptr;  /* the checkout */
    bool inventory = false;      /* every source is compiled */
};
Programs programs;

char *expectation_path(const Host &h)
{
    return text_format("%s/src/test/cxx/sema2/programs.tsv", h.source_root);
}

void expectation_load(const Host &h)
{
    char *path = expectation_path(h);
    size_t length = 0;
    const char *text = text_or_empty(file_text(path, &length));
    programs.expectation = text_format("\n%s", text);
    programs.sources = text_format("%s/src/", h.source_root);
    programs.root = h.source_root;
    free(path);
}

/* the expectation file has NAME with `fate` */
bool expected(const char *name, Fate fate)
{
    char *line =
        text_format("\n%s\t%s", name, fate_names[static_cast<size_t>(fate)]);
    bool found = strstr(programs.expectation, line) != nullptr;
    free(line);
    return found;
}

/* the last -std= of a compile is C++20 (sema2 follows it alone); a C unit has none */
bool is_cxx20(const Compile &c)
{
    const char *last = nullptr;
    for (int i = 0; i < c.argc; i++)
        if (!strncmp(c.argv[i], "-std=", 5))
            last = c.argv[i] + 5;
    return last && (!strcmp(last, "c++20") || !strcmp(last, "gnu++20"));
}

/* the first line of `text` with `what` in it, null when there is none */
char *line_with(const char *text, const char *what)
{
    const char *at = strstr(text, what);
    if (!at)
        return nullptr;
    const char *begin = at;
    while (begin > text && begin[-1] != '\n')
        begin--;
    return text_format("%.*s", static_cast<int>(strcspn(begin, "\n")), begin);
}

/* `line`, a file under src/ at its start named from there: the expectation
   file is one for every checkout */
char *from_sources(char *line)
{
    size_t length = strlen(programs.sources);
    if (!line || strncmp(line, programs.sources, length) != 0)
        return line;
    char *rest = text_dup(line + length);
    free(line);
    return rest;
}

/* the arguments of a compile the driver reads: not vtest's own */
common::vector<char *> driver_arguments(const Compile &c)
{
    common::vector<char *> args;
    for (int i = 0; i < c.argc; i++) {
        if (!strcmp(c.argv[i], "--vtest-native"))
            continue;
        if (!strcmp(c.argv[i], "--vtest-link")) {
            i++;
            continue;
        }
        args.push_back(c.argv[i]);
    }
    return args;
}

/* compiles source `at` of `p`; its fate is the first one that fails */
void compile_one(Program &p, const Compile &c, int at)
{
    common::vector<char *> args = driver_arguments(c);
    for (const char *option :
         {"-fsema2", "-fno-color-diagnostics", "-fno-caret-diagnostics", "-c",
          "-o", "/dev/null"})
        args.push_back(text_dup(option));
    char *diagnostics = nullptr;
    int status = compile_capture(p.built->cwd, args.data(),
                                 static_cast<int>(args.size()), &diagnostics);
    auto *unit = static_cast<InventoryUnit *>(calloc(1, sizeof(InventoryUnit)));
    unit->program = p.name;
    unit->name = p.name;
    if (at)
        unit->name = text_format("%s#%d", p.name, at + 1);
    refusals_read(diagnostics, p.built->cwd, programs.root, &unit->refusals);
    unit->status = unit_status(status, diagnostics, !unit->refusals.empty());
    p.units.push_back(unit);
    if (!status || p.fate != Fate::Compiles)
        return;
    char *internal = from_sources(line_with(diagnostics, "(compiling "));
    if (unit->status == UnitStatus::Internal) {
        p.fate = Fate::Crash;
        p.detail = internal;
        if (!internal)
            p.detail = text_format("status %d", status);
        return;
    }
    if (!unit->refusals.empty()) {
        p.fate = Fate::NotYet;
        p.detail = unit->refusals[0].subclause;
        return;
    }
    if (status != 1) {
        p.fate = Fate::Crash;
        p.detail = text_format("status %d", status);
        return;
    }
    p.fate = Fate::Rejects;
    p.detail = from_sources(line_with(diagnostics, "error: "));
    if (!p.detail)
        p.detail = text_dup("failed with no error");
}

char *judge_program(void *, const Instance &instance)
{
    Program &p = programs.list[instance.index];
    for (int i = 0; i < std::ssize(p.built->sources); i++)
        if ((p.fate == Fate::Compiles || programs.inventory) &&
            is_cxx20(p.built->sources[i]))
            compile_one(p, p.built->sources[i], i);
    if (expected(p.name, p.fate))
        return nullptr;
    switch (p.fate) {
    case Fate::Compiles:
        return text_dup("GAINED: compiles now, rerun with --bless");
    case Fate::NotYet:
        if (expected(p.name, Fate::Compiles))
            return text_format("LOST: compiled, now refused [%s]", p.detail);
        if (expected(p.name, Fate::NotYet))
            return nullptr;
        return text_format("refused now [%s], rerun with --bless", p.detail);
    case Fate::Rejects:
    case Fate::Crash:
        return text_format("%s: %s", fate_names[static_cast<size_t>(p.fate)],
                           p.detail);
    }
    return nullptr;
}

/* clang's answer to a program it compiles is its record in the file: none is newly wrong */
bool newly_wrong(const Program &p)
{
    return (p.fate == Fate::Rejects || p.fate == Fate::Crash) &&
           !expected(p.name, Fate::Rejects) && !expected(p.name, Fate::Crash);
}

int programs_bless(const Host &h)
{
    /* (the first time there is no file: what is wrong is recorded) */
    if (programs.expectation[1])
        for (const Program &p : programs.list)
            if (newly_wrong(p)) {
                fprintf(stderr,
                        "sema2-programs: not blessed, %s is newly wrong\n",
                        p.name);
                return 1;
            }
    char *path = expectation_path(h);
    FILE *out = fopen(path, "wb");
    free(path);
    if (!out)
        return 1;
    fputs(
        "# PROGRAM\tfate\tsubclause or error: src/test/cxx/run under -fsema2; "
        "vtest sema2-programs --bless\n",
        out);
    for (const Program &p : programs.list) {
        fprintf(out, "%s\t%s", p.name, fate_names[static_cast<size_t>(p.fate)]);
        if (p.detail)
            fprintf(out, "\t%s", p.detail);
        fputc('\n', out);
    }
    fclose(out);
    return 0;
}

int run_sema2_programs(const Host &h, const Options &o)
{
    expectation_load(h);
    programs.inventory = o.inventory != nullptr;
    /* (every program, whatever -k selects: the summary and the file need no selection of their own) */
    static Collected all;
    cxx_run_collect("sema2-programs", h, o, nullptr, &all);
    Collector collector;
    for (Case &c : all.cases) {
        const char *name = strchr(c.name, '/') + 1;
        if (!is_cxx20(c.sources[0])) {
            collector.drop(text_format("%s: another edition", name));
            continue;
        }
        /* (cxx-run-xfail marks a bug of the old analysis: judged here as any other) */
        Program &p = programs.list.emplace_back();
        p.built = &c;
        p.name = name;
        collector.test(name);
    }
    int status = collector_run("sema2-programs", collector, judge_program,
                               nullptr, o, false);
    if (o.list)
        return status;
    std::array<int, 4> counts = {};
    for (const Program &p : programs.list)
        counts[static_cast<size_t>(p.fate)]++;
    if (o.filters.empty())
        printf("sema2-programs: %d C++20 programs: %d compile, %d not yet, %d "
               "rejected, %d crash\n",
               static_cast<int>(programs.list.size()), counts[0], counts[1],
               counts[2], counts[3]);
    if (o.inventory) {
        common::vector<const InventoryUnit *> units;
        for (const Program &p : programs.list)
            for (const InventoryUnit *u : p.units)
                units.push_back(u);
        bool partial = static_cast<int>(o.filters.size()) || !o.nodes.empty() ||
                       o.markers || o.failed_only || o.replay;
        if (inventory_write(o.inventory, "sema2-programs", units, partial))
            return 1;
    }
    if (!o.bless)
        return status;
    if (!o.filters.empty()) {
        fprintf(stderr, "sema2-programs: --bless needs every program\n");
        return 1;
    }
    return programs_bless(h);
}

Suite sema2_programs_suite = {
    .name = "sema2-programs",
    .covers = "src/frontend/cplusplus/sema2 src/test/cxx/sema2",
    .about = "-fsema2 on cxx-run's C++20 programs: which compile",
    .run = run_sema2_programs};
SuiteRegistration sema2_programs_registration(&sema2_programs_suite);

/* a program (with every row of it) that compiles */
bool program_compiles(const char *stem)
{
    if (expected(stem, Fate::Compiles))
        return true;
    char *row = text_format("\n%s[", stem);
    const char *at = strstr(programs.expectation, row);
    bool compiles = at != nullptr;
    for (; at; at = strstr(at + 1, row)) {
        const char *fate = strchr(at, '\t') + 1;
        compiles &= !strncmp(fate, "compiles", 8);
    }
    free(row);
    return compiles;
}

void collect_sema2_run(const Host &h, const Options &o, Collected *out)
{
    expectation_load(h);
    Options with = o;
    with.vflags = {};
    for (char *flag : o.vflags)
        with.vflags.push_back(flag);
    with.vflags.push_back(text_dup("-fsema2"));
    /* (the names clang's object defines are not sema2's to bless) */
    with.bless = false;
    Collected all;
    cxx_run_collect("sema2-run", h, with, program_compiles, &all);
    out->tests = all.tests;
    out->dropped = all.dropped;
    for (const Case &c : all.cases) {
        if (!is_cxx20(c.sources[0]))
            continue;
        /* (cxx-run-xfail marks a bug of the old analysis: here the program
           passes or fails on its own) */
        Case &own = out->cases.emplace_back();
        own = c;
        own.xfail = nullptr;
        own.xfail_stage = nullptr;
    }
}

Suite sema2_run_suite = {
    .name = "sema2-run",
    .covers = "src/frontend/cplusplus/sema2 src/test/cxx/sema2",
    .about = "cxx-run's programs that -fsema2 compiles, built and run natively",
    .collect = collect_sema2_run,
    .native_c = true};
SuiteRegistration sema2_run_registration(&sema2_run_suite);

} // namespace

void corpus_add_programs(const Host &h, const Options &o, Corpus *corpus)
{
    Collected all;
    cxx_run_collect("sema2-claims", h, o, nullptr, &all);
    for (const Case &c : all.cases)
        for (int i = 0; i < std::ssize(c.sources); i++) {
            if (!is_cxx20(c.sources[i]))
                continue;
            CorpusFile &f = corpus->files.emplace_back();
            f.name = text_dup(strchr(c.name, '/') + 1);
            if (i)
                f.name = text_format("%s#%d", f.name, i + 1);
            f.directory = c.cwd;
            f.args = driver_arguments(c.sources[i]);
            /* the source is last */
            f.path = f.args.back();
            f.args.pop_back();
        }
}

} // namespace vtest_suite
