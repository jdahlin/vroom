/*
 * Collectors: a check suite declares tests with parameters, and collection expands them into cases (SEP-3 S2).
 *
 *   void collect(Collector &c)
 *   {
 *       Test &t = c.test("standard-transition");
 *       t.parametrize("kind", {"complex", "range"});      // independent axes form a product
 *       t.parametrize("target", {"x64", "a64"});
 *       t.row("legacy", {{"kind", "range"}, {"target", "x64"}});   // a named row binds correlated values
 *       t.exclude({{"kind", "complex"}, {"target", "a64"}}, "no complex on a64 yet");   // listed as dropped, with why
 *   }
 *
 * The cases are `standard-transition[kind=complex,target=x64]` (axes in declaration order) and
 * `standard-transition[legacy]`; -k, --failed and the run archive see those ids.  The judge gets the Instance and reads
 * the bound values by axis name.  An unbound axis, a repeated axis or a value that is not declared is a collection
 * error (exit 2).  `vtest SUITE --collect-only` prints the expansion of each test before the cases.
 */
#ifndef VCC_BIN_VTEST_COLLECTOR_H
#define VCC_BIN_VTEST_COLLECTOR_H

#include "check.h"
#include "collect.h"
#include "directive.h"
#include "fixture.h"
#include <initializer_list>
#include <stdio.h>

namespace vtest_suite
{

struct Binding {
    const char *axis;
    const char *value;
};

struct Instance {
    const char *id = nullptr;   /* the case's name */
    const char *test = nullptr; /* the declared test */
    int index =
        0; /* its position among the collected cases (unique: a name for scratch files) */
    common::vector<Binding> bindings;
    /* the fixtures of the test, set up for this case (null when it uses none) */
    FixtureFrame *fixtures = nullptr;
    template <class T> T &get(FixtureRef<T> ref) const
    {
        return fixtures->get(ref);
    }
    /* the value bound to AXIS; "" when the test has no such axis (a judge's bug: VBUG-style failure is the judge's) */
    const char *value(const char *axis) const;
};

class Collector;
using InstanceJudge = char *(*)(void *context, const Instance &instance);

class Test
{
  public:
    explicit Test(const char *name) : name_(name)
    {
    }
    Test &parametrize(const char *axis,
                      std::initializer_list<const char *> values);
    /* the same for values computed at collection (a count of generated cases): VALUES[0..COUNT) */
    Test &parametrize(const char *axis, const char *const *values, int count);
    Test &row(const char *name, std::initializer_list<Binding> bindings);
    Test &exclude(std::initializer_list<Binding> bindings, const char *why);
    /* the fixtures its cases need (and, through them, theirs): see fixture.h */
    Test &uses(std::initializer_list<FixtureAny> fixtures);

    /* ---- the recipe of a snapshot or build-and-run test (what `collector_cases` turns into a suite.h Case) ----
       t.source("src/test/ldconst/ld.c").expectation(".../x86_64.expect")
        .probe({.argv = {"v++", "--target=x86_64-linux-gnu", "-c", "ld.c", "-o", "@OBJECT@"},
                .format = ProbeFormat::ElfData, .output_file = "@OBJECT@"}); */
    struct ProbeSpec {
        std::initializer_list<const char *> argv;
        ProbeFormat format = ProbeFormat::Stderr;
        const char *output_file = nullptr;
        bool mask_x87_padding = false;
        const char *expectation =
            nullptr; /* this probe's own expectation file (default: the test's) */
        const char *copy_directory =
            nullptr; /* the job runs in a copy of this directory */
        const char *render_argument =
            nullptr;         /* the verifier's second argument */
        unsigned checks = 0; /* Probe::checks */
        bool skip_if_fails =
            false; /* the case is dropped when this compile fails */
        bool (*verify)(const char *base, const char *argument,
                       char **detail) = nullptr;
        const char *section =
            nullptr; /* Probe::section: a heading of a shared expectation file */
        bool link =
            false; /* argv is vlink's (or vobjcopy's, vnm's) command line, run in process */
        const char *error_contains = nullptr; /* Probe::error_contains */
        bool compare_as_elf =
            false; /* check_same_as_alternative: equal as elf_canonical_text says */
        bool verify_reads_streams =
            false; /* the verifier reads ID.pK.{out,err,status} on disk */
        char *(*render)(const char *base, const char *argument) =
            nullptr; /* ProbeFormat::Rendered */
    };
    /* an argument "{AXIS}" in a probe's argv is the instance's value of AXIS (a flag set per target, per level) */
    Test &source(
        const char
            *path); /* the main source: the case's directory is its directory */
    Test &expectation(
        const char *path); /* NAME.expect, when it is not source + ".expect" */
    Test &probe(
        const ProbeSpec &
            spec); /* a compile run in process whose output is compared with the expectation */
    Test &alternative_argument(
        const char *
            argument); /* one argument of the last probe's alternative command line (check_same_as_alternative) */
    Test &probe_argument(
        const char *
            argument); /* one more argument on the last probe's command line (a computed argv) */
    /* a native test: compiled with the suite's shared C flags plus FLAGS (and the runtime), run on this host; the source's
       vcc-require/vcc-stdin/vcc-args/vcc-timeout comments apply when `settings_from_source` */
    Test &native(std::initializer_list<const char *> flags,
                 bool plain_ok = false);
    Test &native_flag(
        const char
            *flag); /* one more flag of a native test (a computed list) */
    Test &settings_from_source();
    /* one more native compile of the case (its own flags, the shared ones and the vflags first, then PATH): a program of two files */
    Test &native_source(const common::vector<char *> &flags, const char *path);
    Test &native_hosted();
    Test &native_strict();
    /* the shared flags without the lenient diagnostics options (code that must compile cleanly) */ /* compiled for the system's headers and libc */
    Test &native_companion(
        const char *
            path); /* one more source of the program (by name, in the source's directory) */
    /* a raw compile (the whole v++ command line after argv[0], source last) built by the suite, and the runtime linked in:
       for the suites whose flags are not the shared native ones (`vcc`) */
    Test &compile(const common::vector<char *> &argv);
    Test &
    with_runtime(); /* the C runtime source (src/test/rt) is compiled in */
    Test &
    with_cxx_runtime(); /* and the C++ support of src/test/rt/cxx-native.c */
    Test &
    symbols(const char
                *path); /* the object must define the symbols this file lists */
    Test &directory(
        const char *
            path); /* the case runs in this directory (default: the source's) */
    Test &xfail(const char *item); /* a known failure: the TODO.md item */
    /* the `xfail` directive that applies here, if any */
    Test &xfail(const DirectiveSpec &spec, const Host &h, const Options &o);
    Test &
    timeout(int milliseconds); /* program or forked judge, per expanded case */
    Test &output_free();       /* only the exit status is checked */
    Test &link_only();         /* built and linked, not run */
    Test &compile_only();      /* compiled, not linked or run */
    Test &
    needs_process(); /* linked for the system's loader, run in a process of its own */
    Test &stdin_text(const char *text); /* what the program reads */
    Test &
    tag(const char
            *word); /* a marker: -m EXPRESSION selects by it (`//% tags`) */
    Test &arguments(std::initializer_list<const char *>
                        argv); /* the program's arguments after argv[0] */

  private:
    friend class Collector;
    friend int collector_run(const char *, Collector &, InstanceJudge, void *,
                             const Options &, bool);
    struct Axis {
        const char *name = nullptr;
        common::vector<const char *> values;
    };
    struct Row {
        const char *name = nullptr;
        common::vector<Binding> bindings;
    };
    struct Exclusion {
        common::vector<Binding> bindings;
        const char *why = nullptr;
    };
    struct
        OwnedProbe { /* a ProbeSpec whose argv is copied (an initializer_list dies with its statement) */
        common::vector<const char *> argv;
        ProbeFormat format = ProbeFormat::Stderr;
        const char *output_file = nullptr;
        bool mask_x87_padding = false;
        const char *expectation = nullptr;
        const char *render_argument = nullptr;
        const char *copy_directory = nullptr;
        unsigned checks = 0; /* Probe::checks */
        bool skip_if_fails =
            false; /* the case is dropped when this compile fails */
        bool (*verify)(const char *base, const char *argument,
                       char **detail) = nullptr;
        const char *section =
            nullptr; /* Probe::section: a heading of a shared expectation file */
        bool link =
            false; /* argv is vlink's (or vobjcopy's, vnm's) command line, run in process */
        const char *error_contains = nullptr; /* Probe::error_contains */
        bool compare_as_elf =
            false; /* check_same_as_alternative: equal as elf_canonical_text says */
        common::vector<const char *> alternative;
        bool verify_reads_streams =
            false; /* the verifier reads ID.pK.{out,err,status} on disk */
        char *(*render)(const char *base, const char *argument) =
            nullptr; /* ProbeFormat::Rendered */
    };
    struct ExtraSource {
        common::vector<char *> flags;
        const char *path = nullptr;
    };
    struct Recipe {
        common::vector<ExtraSource> extras;
        bool strict = false;
        bool hosted = false;
        common::vector<char *> companions;
        struct RawCompile {
            common::vector<char *> argv;
        };
        common::vector<RawCompile> raw_compiles;
        bool has_raw = false, runtime = false, cxx_runtime = false;
        const char *symbols = nullptr;
        const char *cwd = nullptr;
        bool native = false, plain_ok = false, settings = false;
        common::vector<const char *> native_flags;
        const char *source = nullptr;
        const char *expectation = nullptr;
        common::vector<OwnedProbe> probes;
        const char *xfail = nullptr;
        const char *xfail_stage = nullptr;
        int timeout_milliseconds = 0;
        bool output_free = false, needs_process = false;
        int build = 0; /* 0 run, 1 link only, 2 compile only */
        const char *stdin_text = nullptr;
        common::vector<const char *> arguments;
    };
    Recipe &recipe()
    {
        return recipe_;
    }
    friend int collector_cases(const char *, Collector &, const Host &,
                               const Options &, Collected *);
    Recipe recipe_;
    const char *name_ = nullptr;
    common::vector<Axis> axes_;
    common::vector<Row> rows_;
    common::vector<Exclusion> exclusions_;
    common::vector<int> uses_;
};

class Collector
{
  public:
    Test &test(const char *name);
    /* a case the suite does not collect, with why ("name: reason"): listed as dropped */
    void drop(const char *why)
    {
        suite_drops_.push_back(text_dup(why));
    }
    /* the suite's skip table (skip.tsv): a recipe test it names is dropped or marked xfail by collector_cases */
    void skip_table(common::vector<SkipEntry> *table)
    {
        skips_ = table;
    }
    FixtureSet &fixtures()
    {
        return fixtures_;
    }
    /* the instances of every test, in declaration order, the product's last axis varying fastest; excluded ones go to
       `dropped` as "id: why"; exits with 2 and a message on a collection error */
    void expand(common::vector<Instance> *instances,
                common::vector<char *> *dropped);
    /* one line per test: "name: 2 x 2 + 1 row = 5 cases, 1 excluded" */
    void describe(FILE *out);

  private:
    friend int collector_cases(const char *, Collector &, const Host &,
                               const Options &, Collected *);
    common::vector<Test *> tests_;
    common::vector<char *> suite_drops_;
    common::vector<SkipEntry> *skips_ = nullptr;
    FixtureSet fixtures_ = {};
    friend int collector_run(const char *, Collector &, InstanceJudge, void *,
                             const Options &, bool);
};

/* the cases of a build-and-run or snapshot suite from the recipes of its tests: each instance becomes a Case of SUITE named
   after its id (`case_add`, so a duplicate is an error as ever); a test without a source is an error of the suite */
int collector_cases(const char *suite, Collector &collector, const Host &host,
                    const Options &o, Collected *out);

/* a suite whose cases are a list of names (`cases->names`, judged by position, `skipped` dropped): each name is a test of
   its own, so the cases go through the collector like any other (the same ids, `--collect-only`, fixtures to be added);
   the cases are `cases->judge(cases->context, index)` as before */
int collector_run_cases(CheckCases *list, const Options &o);

/* collect and run: the suite's `run` function builds a Collector and calls this */
int collector_run(const char *suite, Collector &collector, InstanceJudge judge,
                  void *context, const Options &o, bool forked = false);

} // namespace vtest_suite

#endif
