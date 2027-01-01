/*
 * The s1-acceptance suite (doc/SEP-3.md, "S1 acceptance"): the real vtest as a child runs the probe-outcomes
 * catalogue at -j 1 and -j 6 under two order seeds, uncached, and the archive, `vtest show` and the JUnit report
 * are checked against the expected outcomes declared alongside the probes in src/test/vtest-outcomes/:
 * one outcome per selected ID, the exit status, the counts.  Worker numbers, arrival order and times are ignored.
 */
#include "check.h"
#include "collector.h"
#include "run-record.h"
#include "outcome-probes.h"
#include <algorithm>
#include <array>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* the fixture: the checkout and the shared work directory */
struct Context {
    const Host *host = nullptr;
    common::vector<OutcomeProbe> probes;
    const char *hang_detail = nullptr;
};

Host suite_host;
FixtureRef<Context> workspace;

const char *workspace_up(FixtureFrame &, Context &c)
{
    c.host = &suite_host;
    /* every case works in its own directory below this one: it exists before any case runs */
    mkdir(text_format("%s/build", suite_host.source_root), 0777);
    if (mkdir(
            text_format("%s/build/vtest-s1-acceptance", suite_host.source_root),
            0777) &&
        errno != EEXIST)
        return "cannot make build/vtest-s1-acceptance";
    if (const char *error = collect_outcome_probes(suite_host, c.probes))
        return error;
    for (const OutcomeProbe &probe : c.probes)
        if (!strcmp(probe.id, "hang-1") && probe.timeout_ms)
            c.hang_detail = text_format("ran past %d ms", probe.timeout_ms);
    if (!c.hang_detail)
        return "hang-1 needs a vtest-timeout-ms directive";
    return nullptr;
}

int shell(const char *command)
{
    int status = system(command);
    if (status < 0)
        return -1;
    if ((status & 0x7f) == 0)
        return (status >> 8) & 0xff;
    return 128 + (status & 0x7f);
}

/* a fault in a suite judged in this process: CRASH for the case, ERROR for its peer in flight with the same incident,
   NOT-RUN for the case queued behind, committed verdicts kept, the run incomplete, the process dying of the signal */
char *judge_in_process(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *dir = text_format("%s/build/vtest-s1-acceptance/in-process",
                            c->host->source_root);
    shell(text_format("rm -rf '%s'", dir));
    int status = shell(text_format("cd '%s' && '%s' probe-crash -j 2 --order "
                                   "canonical --record '%s' >/dev/null 2>&1",
                                   c->host->source_root, self, dir));
    if (status != 128 + 11)
        return text_format("the child exited with %d, expected 139 (SIGSEGV)",
                           status);
    RunSummary s;
    if (!run_record_read(dir, &s))
        return text_dup("no archive");
    if (s.complete || s.problem)
        return text_format(
            "the archive of a crashed run: complete=%d problem=%s", s.complete,
            text_or_empty(s.problem));
    struct Want {
        const char *id, *outcome;
    };
    static constexpr std::array<Want, 3> want = {
        {{.id = "in-flight", .outcome = "ERROR"},
         {.id = "faults", .outcome = "CRASH"},
         {.id = "queued", .outcome = "NOT-RUN"}}};
    for (const Want &w : want) {
        int found = 0;
        for (int k = 0; k < std::ssize(s.results_list); k++) {
            if (strcmp(s.results_list[k].id, w.id))
                continue;
            found++;
            if (strcmp(s.results_list[k].outcome, w.outcome))
                return text_format("%s: %s, expected %s", w.id,
                                   s.results_list[k].outcome, w.outcome);
        }
        if (found != 1)
            return text_format("%s has %d outcomes", w.id, found);
    }
    if (s.incidents != 1)
        return text_format("%d incidents, expected 1", s.incidents);
    int linked = 0;
    for (int k = 0; k < std::ssize(s.results_list); k++)
        linked += s.results_list[k].incident == 1;
    if (linked != 2)
        return text_format("%d results link to the incident, expected 2 (the "
                           "fault and its peer)",
                           linked);
    return nullptr;
}

/* the same catalogue at -j 1 and -j 6 under two seeds gives the same sorted (id, outcome, stage) lines: what may differ
   (worker numbers, arrival order, paths, times) is left out of the comparison */
char *judge_matrix_suite(Context *c, const char *suite)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *first = nullptr;
    for (int run = 0; run < 4; run++) {
        char *dir = text_format("%s/build/vtest-s1-acceptance/matrix-%s-%d",
                                c->host->source_root, suite, run);
        shell(text_format("rm -rf '%s'", dir));
        shell(text_format("cd '%s' && '%s' %s -j %d "
                          "--order seed:%d "
                          "--record '%s' -d '%s/work' >/dev/null 2>&1",
                          c->host->source_root, self, suite, 1 + 5 * (run % 2),
                          1 + run / 2, dir, dir));
        RunSummary s;
        if (!run_record_read(dir, &s) || !s.complete)
            return text_format("run %d: the archive: %s", run,
                               text_or_empty(s.problem));
        common::vector<char *> lines;
        for (int k = 0; k < std::ssize(s.results_list); k++)
            lines.push_back(text_format(
                "%s|%s|%s", s.results_list[k].id, s.results_list[k].outcome,
                text_or_empty(s.results_list[k].stage)));
        std::sort(lines.begin(), lines.end(),
                  [](char *a, char *b) { return strcmp(a, b) < 0; });
        char *all = text_dup("");
        for (int k = 0; k < std::ssize(lines); k++)
            all = text_format("%s%s\n", all, lines[k]);
        if (!first)
            first = all;
        else if (strcmp(first, all))
            return text_format("run %d differs from run 0:\n%s\nagainst\n%s",
                               run, all, first);
    }
    return nullptr;
}

/* each is a case, matrix-equal/SUITE: one after another they are the longest of this suite by far */
constexpr std::array<const char *, 10> matrix_suites = {
    "probe-outcomes", "vir",          "diag",       "vir-shape",
    "explain",        "contracts",    "onboarding", "x86target",
    "x86-leaf-frame", "vir-roundtrip"};
constexpr const char *matrix_prefix = "matrix-equal/";

/* a compiled program that faults in the in-process loader: the incident keeps the machine state (pc, sp, flags,
   registers, the x87 state and the bytes at sp), and `show --case` prints it */
char *judge_machine_state(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *dir = text_format("%s/build/vtest-s1-acceptance/machine-state",
                            c->host->source_root);
    shell(text_format("rm -rf '%s'", dir));
    shell(
        text_format("cd '%s' && '%s' probe-fault --record '%s' >/dev/null 2>&1",
                    c->host->source_root, self, dir));
    size_t length = 0;
    char *stream = file_text(text_format("%s/run.jsonl", dir), &length);
    if (!stream)
        return text_dup("no archive");
    for (const char *want :
         {R"j("signal":11)j", R"j("address":"0x8")j", R"j("pc":"0x)j",
          R"j("sp":"0x)j", R"j("flags":"0x)j", R"j("regs":"rax=0x)j",
          R"j("x87":"cw=0x)j", R"j(mxcsr=0x)j", R"j( st0=0x)j",
          R"j("stack":")j"})
        if (!strstr(stream, want))
            return text_format("the incident lacks %s", want);
    shell(text_format(
        "'%s' --show '%s' --case probe-fault/segv > '%s/shown.txt' 2>&1", self,
        dir, dir));
    char *shown = file_text(text_format("%s/shown.txt", dir), &length);
    if (!shown || !strstr(shown, "regs") || !strstr(shown, "stack at sp"))
        return text_dup("`vtest show --case` prints no registers");
    return nullptr;
}

/* --program: the same crashing program in the loader's shard and in a process of its own: the archive names where it
   ran, only the loader's run has the machine state, a bad mode is refused */
char *judge_program_modes(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    struct Mode {
        const char *name;
        bool state;
    };
    static constexpr std::array<Mode, 3> modes = {
        {{.name = "inprocess", .state = true},
         {.name = "process", .state = false},
         {.name = "auto", .state = true}}};
    for (const Mode &m : modes) {
        char *dir = text_format("%s/build/vtest-s1-acceptance/program-%s",
                                c->host->source_root, m.name);
        shell(text_format("rm -rf '%s'", dir));
        shell(text_format("cd '%s' && '%s' probe-fault -d '%s/build' "
                          "--program %s --record '%s' >/dev/null 2>&1",
                          c->host->source_root, self, dir, m.name, dir));
        size_t length = 0;
        char *stream = file_text(text_format("%s/run.jsonl", dir), &length);
        if (!stream)
            return text_format("%s: no archive", m.name);
        if (!strstr(stream, text_format(R"j("program":"%s",)j", m.name)))
            return text_format(
                "%s: the header does not name the requested mode", m.name);
        const char *actual = m.name;
        if (!strcmp(m.name, "auto"))
            actual = "inprocess";
        if (!strstr(stream, text_format(R"j("program":"%s")j", actual)) ||
            !strstr(stream, R"j("kind":"result")j"))
            return text_format("%s: no result names the program mode %s",
                               m.name, actual);
        bool has_state = strstr(stream, R"j("pc":"0x)j") != nullptr;
        if (has_state != m.state)
            return text_format("%s: machine state present=%d, expected %d",
                               m.name, has_state, m.state);
    }
    /* a program that needs the system's loader (thread-local storage): forced in-process is refused, never run elsewhere */
    char *refusal =
        text_format("%s/build/vtest-s1-acceptance/program-refusal.txt",
                    c->host->source_root);
    shell(text_format(
        "cd '%s' && '%s' vcc -d "
        "'%s/build/vtest-s1-acceptance/refusal-out' -k vcc/data_sections "
        "--program inprocess > '%s' 2>&1",
        c->host->source_root, self, c->host->source_root, refusal));
    size_t refusal_length = 0;
    char *refused = file_text(refusal, &refusal_length);
    if (!refused || !strstr(refused, "needs a process of its own") ||
        !strstr(refused, "0 passed, 1 failed"))
        return text_format("a forced in-process run of an OS-loader program "
                           "was not refused: %s",
                           text_or_empty(refused));
    int status = shell(text_format(
        "cd '%s' && '%s' probe-fault --program sideways >/dev/null 2>&1",
        c->host->source_root, self));
    if (status != 2)
        return text_format("--program sideways exited with %d, expected 2",
                           status);
    return nullptr;
}

/* named runs: a contaminated parent (VCC_SYNTAX_RELEASE_CHECK=1 and VCC_VMREG_CHECK=1 in its environment) starts steps without the
   switches, a step that sets one sees it (even =0), in both orders; the plan explains itself and lists */
char *judge_named_runs(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    for (const char *name : {"probe-env-ab", "probe-env-ba"}) {
        char *dir = text_format("%s/build/vtest-s1-acceptance/run-%s",
                                c->host->source_root, name);
        shell(text_format("rm -rf '%s'", dir));
        int status =
            shell(text_format("cd '%s' && VCC_SYNTAX_RELEASE_CHECK=1 "
                              "VCC_VMREG_CHECK=1 '%s' --run %s "
                              "--record '%s' >'%s.txt' 2>&1",
                              c->host->source_root, self, name, dir, dir));
        if (status != 0) {
            size_t length = 0;
            return text_format(
                "%s exited with %d: %s", name, status,
                text_or_empty(file_text(text_format("%s.txt", dir), &length)));
        }
        const char *first_step = "set", *second_step = "unset";
        if (strstr(name, "ab")) {
            first_step = "unset";
            second_step = "set";
        }
        RunSummary s1, s2;
        if (!run_record_read(text_format("%s/01-%s", dir, first_step), &s1) ||
            !run_record_read(text_format("%s/02-%s", dir, second_step), &s2) ||
            !s1.complete || !s2.complete || s1.pass != 1 || s2.pass != 1)
            return text_format(
                "%s: a step has no complete archive with one passing case",
                name);
    }
    char *plan = text_format("%s/build/vtest-s1-acceptance/plan.txt",
                             c->host->source_root);
    shell(
        text_format("cd '%s' && '%s' --run cxx-run --explain -j 3 > '%s' 2>&1",
                    c->host->source_root, self, plan));
    size_t length = 0;
    char *text = file_text(plan, &length);
    if (!text || !strstr(text, "step 1 O0: suite cxx-run") ||
        !strstr(text, "set: VCC_VMREG_CHECK=1") ||
        !strstr(text, "removed from the environment: VCC_VMREG_CHECK "
                      "VCC_SYNTAX_RELEASE_CHECK") ||
        !strstr(text, "-O 0 -j 3"))
        return text_format("--explain: %s", text_or_empty(text));
    shell(text_format("cd '%s' && '%s' --list-runs > '%s' 2>&1",
                      c->host->source_root, self, plan));
    text = file_text(plan, &length);
    if (!text || !strstr(text, "cxx-run") || strstr(text, "probe-env-ab"))
        return text_format("--list-runs: %s", text_or_empty(text));
    if (shell(text_format("cd '%s' && '%s' --run nonesuch >/dev/null 2>&1",
                          c->host->source_root, self)) != 2)
        return text_dup("an unknown run is not refused with 2");
    return nullptr;
}

/* terminal progress: dots, one symbol per outcome (a failure ends the line, its block follows), -v one line per case, a
   mode that is not built is refused. The verbose run overrides hang-1's timeout marker, for every case: with a limit only
   a hang reaches on a loaded machine. */
char *judge_progress(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *base =
        text_format("%s/build/vtest-s1-acceptance", c->host->source_root);
    shell(text_format("cd '%s' && '%s' probe-outcomes -d "
                      "'%s/progress-build' --progress=dots "
                      "--order canonical --record '%s/progress-a' > "
                      "'%s/progress-dots.txt' 2>&1",
                      c->host->source_root, self, base, base, base));
    shell(text_format("cd '%s' && '%s' probe-outcomes -d "
                      "'%s/progress-build' -v --case-timeout 5000 "
                      "--order canonical --record '%s/progress-b' > "
                      "'%s/progress-verbose.txt' 2>&1",
                      c->host->source_root, self, base, base, base));
    size_t length = 0;
    char *dots = file_text(text_format("%s/progress-dots.txt", base), &length);
    char *verbose =
        file_text(text_format("%s/progress-verbose.txt", base), &length);
    if (!dots || !strstr(dots, "...F\nFAIL fail-1") ||
        !strstr(dots, "\nC\nFAIL crash-segv") ||
        !strstr(dots, "\nE\nFAIL exit-3") ||
        !strstr(dots, "\nT\nFAIL hang-1") || !strstr(dots, c->hang_detail))
        return text_format("dots output: %s", text_or_empty(dots));
    if (!verbose || !strstr(verbose, "PASS        pass-1") ||
        !strstr(verbose, "CRASH       crash-segv") ||
        !strstr(verbose, "TIMEOUT     hang-1") ||
        !strstr(verbose, "ran past 5000 ms"))
        return text_format("-v output: %s", text_or_empty(verbose));
    RunSummary a, b;
    if (!run_record_read(text_format("%s/progress-a", base), &a) ||
        !run_record_read(text_format("%s/progress-b", base), &b) ||
        a.cases != b.cases || a.pass != b.pass || a.fail != b.fail)
        return text_dup("the archives of the two presentations differ");
    if (shell(text_format("cd '%s' && '%s' probe-outcomes "
                          "--progress=live >/dev/null 2>&1",
                          c->host->source_root, self)) != 2)
        return text_dup("--progress=live is not refused with 2");
    return nullptr;
}

/* --compiler: the build stage is one process for the run, or with `process` one for each case (a manifest and a results
   file of its own, merged in the manifest's order, no leftover runtime object); a check suite's cases get a forked worker
   each (the state leak of probe-leak goes); the same verdicts either way; the header records the request; a bad mode is
   refused */
char *judge_compiler_modes(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *base =
        text_format("%s/build/vtest-s1-acceptance", c->host->source_root);
    for (const char *mode : {"inprocess", "process"}) {
        char *out = text_format("%s/compiler-%s", base, mode);
        shell(text_format("rm -rf '%s'", out));
        int status = shell(text_format(
            "cd '%s' && '%s' vcc -k 'x87_start_state or "
            "vir_x87_long_double' -d '%s' --compiler %s --record '%s/archive' "
            ">'%s.txt' 2>&1",
            c->host->source_root, self, out, mode, out, out));
        if (status != 0)
            return text_format("--compiler %s: exit %d", mode, status);
        size_t length = 0;
        char *stream =
            file_text(text_format("%s/archive/run.jsonl", out), &length);
        if (!stream ||
            !strstr(stream, text_format(R"j("compiler":"%s")j", mode)))
            return text_format("--compiler %s: the header does not record it",
                               mode);
        int built_alone = 0;
        for (int k = 0; k < 2; k++)
            if (access(text_format("%s/build-%d.tsv", out, k), 0) == 0)
                built_alone++;
        bool want_alone = !strcmp(mode, "process");
        if (want_alone != (built_alone == 2))
            return text_format(
                "--compiler %s: %d cases built in a process of their own", mode,
                built_alone);
        if (shell(text_format("ls '%s' | grep -q '^_rt_[0-9]*[.][0-9]*[.]o'",
                              out)) == 0)
            return text_format(
                "--compiler %s: a private runtime object was left", mode);
    }
    /* a state leak between two ordered cases: gone when each case has a worker of its own */
    int shared =
        shell(text_format("cd '%s' && '%s' probe-leak -j 1 >/dev/null 2>&1",
                          c->host->source_root, self));
    int fresh = shell(text_format(
        "cd '%s' && '%s' probe-leak -j 1 --compiler process >/dev/null 2>&1",
        c->host->source_root, self));
    if (shared != 1 || fresh != 0)
        return text_format("probe-leak: shared worker exit %d (want 1), fresh "
                           "workers exit %d (want 0)",
                           shared, fresh);
    /* a case that never ends is killed at the deadline in the isolated mode too (it once waited for ever) */
    char *outcomes =
        text_format("%s/build/vtest-s1-acceptance/isolated-outcomes.txt",
                    c->host->source_root);
    shell(text_format("cd '%s' && timeout 60 '%s' probe-outcomes -d "
                      "'%s/build/vtest-s1-acceptance/isolated-build' "
                      "--compiler process > '%s' 2>&1",
                      c->host->source_root, self, c->host->source_root,
                      outcomes));
    size_t outcomes_length = 0;
    char *outcomes_text = file_text(outcomes, &outcomes_length);
    if (!outcomes_text || !strstr(outcomes_text, "3 passed, 6 failed") ||
        !strstr(outcomes_text, c->hang_detail))
        return text_format("probe-outcomes --compiler process: %s",
                           text_or_empty(outcomes_text));
    if (shell(text_format(
            "cd '%s' && '%s' atomic --compiler sideways >/dev/null 2>&1",
            c->host->source_root, self)) != 2)
        return text_dup("--compiler sideways is not refused with 2");
    return nullptr;
}

/* selection: -k is a literal substring, repeated -k is OR, `collect` lists what a run would take and counts it */
char *judge_selection(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *list = text_format("%s/build/vtest-s1-acceptance/selection.txt",
                             c->host->source_root);
    struct Row {
        const char *arguments;
        const char *header;
    };
    static constexpr std::array<Row, 7> rows = {
        {{.arguments = "probe-outcomes",
          .header = "probe-outcomes: 9 collected"},
         {.arguments = "probe-outcomes -k fail",
          .header = "probe-outcomes: 2 collected"},
         {.arguments = "probe-outcomes -k 'pass-1 or fail-2'",
          .header = "probe-outcomes: 2 collected"},
         {.arguments = "probe-outcomes -k nonesuch",
          .header = "probe-outcomes: 0 collected"},
         {.arguments = "probe-params::transition",
          .header = "probe-params: 4 collected"},
         {.arguments = "probe-params::transition[legacy]",
          .header = "probe-params: 1 collected"},
         {.arguments = "cxx-run -m directives",
          .header = "cxx-run: 2 collected"}}};
    for (const Row &row : rows) {
        shell(text_format("cd '%s' && '%s' %s --collect-only > '%s' 2>&1",
                          c->host->source_root, self, row.arguments, list));
        size_t length = 0;
        char *text = file_text(list, &length);
        if (!text || strncmp(text, row.header, strlen(row.header)))
            return text_format("collect %s: %s", row.arguments,
                               text_or_empty(text));
    }
    shell(text_format("cd '%s' && '%s' probe-outcomes -d "
                      "'%s/build/vtest-s1-acceptance/selection-build' -k "
                      "'pass-1 or fail-2' "
                      "> '%s' 2>&1",
                      c->host->source_root, self, c->host->source_root, list));
    size_t length = 0;
    char *text = file_text(list, &length);
    if (!text || !strstr(text, "1 passed, 1 failed"))
        return text_format("suite -k 'pass-1 or fail-2': %s",
                           text_or_empty(text));
    return nullptr;
}

/* --failed runs only what failed in the last run of the suite and level (the list is kept below the working directory,
   so this child has its own); --order seed:N is one order for one seed and another for another */
char *judge_failed_and_order(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *base =
        text_format("%s/build/vtest-s1-acceptance", c->host->source_root);
    char *cwd = text_format("%s/failed-cwd", base);
    shell(text_format("rm -rf '%s' && mkdir -p '%s'", cwd, cwd));
    shell(text_format("cd '%s' && '%s' probe-outcomes -d '%s/failed-out' "
                      ">/dev/null 2>&1",
                      cwd, self, base));
    char *again = text_format("%s/failed-again.txt", base);
    shell(text_format("cd '%s' && '%s' probe-outcomes -d '%s/failed-out' "
                      "--failed > '%s' 2>&1",
                      cwd, self, base, again));
    size_t length = 0;
    char *text = file_text(again, &length);
    if (!text || !strstr(text, "0 passed, 6 failed"))
        return text_format("--failed ran the wrong set: %s",
                           text_or_empty(text));
    std::array<char *, 3> orders = {};
    constexpr std::array<int, 3> seeds = {5, 5, 6};
    for (size_t k = 0; k < orders.size(); k++) {
        char *dir = text_format("%s/order-%zu", base, k);
        shell(text_format("rm -rf '%s'", dir));
        shell(text_format("cd '%s' && '%s' probe-outcomes -d "
                          "'%s/failed-out' --order seed:%d --record '%s' "
                          ">/dev/null 2>&1",
                          cwd, self, base, seeds[k], dir));
        RunSummary s;
        if (!run_record_read(dir, &s))
            return text_format("order run %zu has no archive", k);
        orders[k] = text_dup("");
        for (int r = 0; r < std::ssize(s.results_list); r++)
            orders[k] = text_format("%s%s ", orders[k], s.results_list[r].id);
    }
    if (strcmp(orders[0], orders[1]))
        return text_format("seed 5 twice gave two orders:\n%s\n%s", orders[0],
                           orders[1]);
    if (!strcmp(orders[0], orders[2]))
        return text_dup("seeds 5 and 6 gave the same order");
    return nullptr;
}

/* a crash incident's frames start at the code that faulted, not in the handler or the signal trampoline */
char *judge_crash_frames(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *base = text_format("%s/build/vtest-s1-acceptance/frames",
                             c->host->source_root);
    char *shown = text_format("%s.txt", base);
    shell(text_format(
        "rm -rf '%s' && cd '%s' && '%s' probe-outcomes -d "
        "'%s/build' --record '%s' "
        ">/dev/null 2>&1; '%s' --show '%s' --case crash-segv > '%s' 2>&1",
        base, c->host->source_root, self, base, base, self, base, shown));
    size_t length = 0;
    char *text = file_text(shown, &length);
    if (!text || !strstr(text, "incident 1: crashed: signal 11"))
        return text_format("no crash incident: %s", text_or_empty(text));
    if (strstr(text, "dispatch") || strstr(text, "__restore_rt"))
        return text_format("the handler's own frames are listed:\n%s", text);
    if (!strstr(text, "  /") && !strstr(text, "  build/"))
        return text_format("no frames at all:\n%s", text);
    return nullptr;
}

/* `vcc-require: program=process` in a test's source: the case runs in a process of its own whatever --program auto
   would do, and an explicit --program inprocess is a conflict, reported UNSUPPORTED with the reason */
char *judge_require_process(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *base = text_format("%s/build/vtest-s1-acceptance/require",
                             c->host->source_root);
    char *shown = text_format("%s-shown.txt", base);
    shell(text_format("rm -rf '%s-auto' '%s-forced'", base, base));
    int auto_status =
        shell(text_format("cd '%s' && '%s' vcc -k require_process -d "
                          "'%s-build' --record '%s-auto' "
                          ">/dev/null 2>&1",
                          c->host->source_root, self, base, base));
    if (auto_status != 0)
        return text_format(
            "the case did not pass under --program auto (exit %d)",
            auto_status);
    size_t length = 0;
    char *stream = file_text(text_format("%s-auto/run.jsonl", base), &length);
    if (!stream || !strstr(stream, R"j("program":"process")j"))
        return text_dup("the case did not run in a process of its own");
    int forced_status = shell(text_format(
        "cd '%s' && '%s' vcc -k require_process --program inprocess "
        "-d '%s-build' --record '%s-forced' >/dev/null 2>&1; '%s' --show "
        "'%s-forced' "
        "--case vcc/require_process > '%s' 2>&1",
        c->host->source_root, self, base, base, self, base, shown));
    (void)forced_status;
    char *text = file_text(shown, &length);
    if (!text || !strstr(text, "UNSUPPORTED") ||
        !strstr(text, "needs a process of its own"))
        return text_format("a forced --program inprocess is not UNSUPPORTED "
                           "with the reason: %s",
                           text_or_empty(text));
    return nullptr;
}

/* fixtures: a dependency chain set up in order, the suite scope once and the case scope for each case, teardown in
   reverse after a failing case too, a failed setup reported once and its cases ERROR */
char *judge_fixtures(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *out = text_format("%s/build/vtest-s1-acceptance/fixtures.txt",
                            c->host->source_root);
    shell(text_format("cd '%s' && '%s' probe-fixtures > '%s' 2>&1",
                      c->host->source_root, self, out));
    size_t length = 0;
    char *text = file_text(out, &length);
    if (!text)
        return text_dup("probe-fixtures printed nothing");
    struct Count {
        const char *needle;
        int expected;
    };
    static constexpr std::array<Count, 6> counts = {
        {{.needle = "fixture-event: up base", .expected = 1},
         {.needle = "fixture-event: down base", .expected = 1},
         {.needle = "fixture-event: up chain", .expected = 3},
         {.needle = "fixture-event: down chain", .expected = 3},
         {.needle = "fixture broken failed: no such tool", .expected = 1},
         {.needle = "ERROR needs-broken", .expected = 1}}};
    for (const Count &count : counts) {
        int found = 0;
        for (const char *p = strstr(text, count.needle); p;
             p = strstr(p + 1, count.needle))
            found++;
        if (found != count.expected)
            return text_format("\"%s\" %d times, not %d: %s", count.needle,
                               found, count.expected, text);
    }
    const char *last_chain = strstr(text, "down base");
    if (!strstr(text, "FAIL fails-late") || !last_chain ||
        strstr(last_chain, "up chain"))
        return text_format("order or verdicts: %s", text);
    return nullptr;
}

/* the command line is pytest's: no subcommands (an old one says what replaced it), SUITE::TEXT, --collect-only, --lf, -n */
char *judge_cli(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *out = text_format("%s/build/vtest-s1-acceptance/cli.txt",
                            c->host->source_root);
    struct Row {
        const char *arguments;
        const char *expected;
    };
    /* every directory a suite says it covers exists */
    for (const Suite *s = suite_first(); s; s = s->next) {
        char *list = text_dup(s->covers);
        for (char *directory = strtok(list, " "); directory;
             directory = strtok(nullptr, " ")) {
            struct stat info = {};
            if (stat(text_format("%s/%s", c->host->source_root, directory),
                     &info) != 0)
                return text_format("%s covers %s: there is no such directory",
                                   s->name, directory);
        }
    }
    /* review of the PR: a directory that selects many suites, the fail-fast of isolated mode, `--replay`'s operand, one
       archive directory per suite of a session */
    static constexpr std::array<Row, 31> rows = {
        {{.arguments = "--list-runs", .expected = "verify "},
         {.arguments = "diag --verify-each --collect-only",
          .expected = "diag: "},
         {.arguments = "diag --set report.tail-lines=0",
          .expected = "report.tail-lines takes 1 to 200 (not 0)"},
         {.arguments = "diag --set nosuch.key=1",
          .expected = "no option 'nosuch.key'"},
         {.arguments = "--help", .expected = "report.tail-lines"},
         {.arguments = "build/linux/src/vtest-out/diag-O2/a.o --collect-only",
          .expected = "diag: "},
         {.arguments = "src/test/diag --collect-only", .expected = "diag: "},
         {.arguments = "src/nowhere",
          .expected = "no suite covers 'src/nowhere'"},
         {.arguments = "suite probe-outcomes",
          .expected =
              "there are no subcommands: `vtest suite` is now `vtest NAME`"},
         {.arguments = "nosuchsuite",
          .expected = "no suite named 'nosuchsuite'"},
         {.arguments = "probe-outcomes::fail-1 --collect-only",
          .expected = "probe-outcomes: 1 collected"},
         {.arguments = "probe-outcomes::fail --collect-only",
          .expected =
              "probe-outcomes: 0 collected"}, /* (an id, not a substring) */
         {.arguments = "probe-params -k nonesuch; echo rc=$?",
          .expected = "rc=5"}, /* (pytest's: no tests were collected) */
         {.arguments = "probe-params",
          .expected =
              "3 passed, 0 failed, 1 skipped"}, /* (UNSUPPORTED is a skip) */
         {.arguments = "probe-outcomes -j 1 --maxfail 2 --case-timeout 1000",
          .expected = "3 passed, 2 failed, 4 not run"},
         {.arguments = "probe-params --durations 1 -s",
          .expected = "slowest 1 durations"},
         {.arguments = "--help",
          .expected = "options (a long one also as --name=VALUE)"},
         {.arguments = "probe-params --maxfail=2 --progress=none",
          .expected = "3 passed, 0 failed, 1 skipped"},
         {.arguments = "probe-params -r; echo rc=$?", .expected = "rc=4"},
         {.arguments = "probe-env probe-leak --bogus; echo rc=$?",
          .expected = "rc=4"},
         {.arguments = "probe-env probe-leak --node=nonesuch; echo rc=$?",
          .expected = "rc=5"},
         {.arguments = "probe-params --bogus; echo rc=$?", .expected = "rc=4"},
         {.arguments = "probe-params -rfs",
          .expected = "SKIPPED transition[kind=range,target=a64]"},
         {.arguments = "probe-params --durations 0",
          .expected = "slowest 4 durations"},
         {.arguments = "probe-params -m nonesuch; echo rc=$?",
          .expected = "rc=5"},
         {.arguments = "probe-outcomes probe-params --collect-only",
          .expected = "--collect-only lists one SUITE"},
         {.arguments = "probe-outcomes -n 2 -k pass-1 --collect-only",
          .expected = "probe-outcomes: 1 collected"},
         {.arguments = "src/frontend src/vir src/arch src/bin/vtest src/port "
                       "src/diag --collect-only",
          .expected = "--collect-only lists one SUITE"},
         {.arguments =
              "probe-outcomes -j 1 --compiler process -x --case-timeout 1000",
          .expected = "3 passed, 1 failed, 5 not run"},
         {.arguments = "probe-leak -j 1 --replay "
                       "build/vtest-s1-acceptance/nonexistent.journal",
          .expected = "probe-leak"},
         {.arguments = "probe-env probe-leak -j 1 --order canonical --record "
                       "build/vtest-s1-acceptance/session "
                       "> /dev/null 2>&1; @SELF@ --show "
                       "build/vtest-s1-acceptance/session",
          .expected = "probe-leak: 2 cases"}}};
    for (const Row &row : rows) {
        /* "@SELF@": the vtest running this suite (a sanitizer build's, or another output directory's) */
        char *arguments = text_dup(row.arguments);
        while (char *at = strstr(arguments, "@SELF@")) {
            *at = 0;
            arguments = text_format("%s'%s'%s", arguments, self, at + 6);
        }
        shell(text_format("cd '%s' && '%s' %s > '%s' 2>&1",
                          c->host->source_root, self, arguments, out));
        size_t length = 0;
        char *text = file_text(out, &length);
        if (!text || !strstr(text, row.expected))
            return text_format("vtest %s: expected \"%s\", got: %s",
                               row.arguments, row.expected,
                               text_or_empty(text));
    }
    return nullptr;
}

/* a collector's expansion (product, named row, exclusion with a reason) and a judge's UNSUPPORTED */
char *judge_collector(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *base = text_format("%s/build/vtest-s1-acceptance/collector",
                             c->host->source_root);
    char *listed = text_format("%s-listed.txt", base);
    shell(text_format(
        "cd '%s' && '%s' probe-params --collect-only --why > '%s' 2>&1",
        c->host->source_root, self, listed));
    size_t length = 0;
    char *text = file_text(listed, &length);
    if (!text || !strstr(text, "probe-params: 4 collected, 2 dropped") ||
        !strstr(text, "transition: 2 x 2 + 1 row = 5 cases, 1 exclusion") ||
        !strstr(text, "transition[kind=range,target=a64]") ||
        !strstr(text, "transition[legacy]") ||
        !strstr(text, "no complex on a64 yet"))
        return text_format("the expansion is not as declared: %s",
                           text_or_empty(text));
    shell(text_format("rm -rf '%s'", base));
    shell(text_format(
        "cd '%s' && '%s' probe-params --record '%s' >/dev/null 2>&1",
        c->host->source_root, self, base));
    char *shown = text_format("%s-shown.txt", base);
    shell(text_format("'%s' --show '%s' --case "
                      "'transition[kind=range,target=a64]' > '%s' 2>&1",
                      self, base, shown));
    text = file_text(shown, &length);
    if (!text || !strstr(text, ": UNSUPPORTED") ||
        !strstr(text, "needs hardware this host lacks"))
        return text_format(
            "the judge's unsupported() is not UNSUPPORTED in the archive: %s",
            text_or_empty(text));
    char *selected = text_format("%s-selected.txt", base);
    shell(text_format(
        "cd '%s' && '%s' probe-params --collect-only -k legacy > '%s' 2>&1",
        c->host->source_root, self, selected));
    text = file_text(selected, &length);
    if (!text || !strstr(text, "probe-params: 1 collected"))
        return text_format("-k legacy: %s", text_or_empty(text));
    return nullptr;
}

/* the build process dies: one incident, every case ERROR against it (nothing says which one it was compiling), incomplete */
char *judge_build_crash(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *dir = text_format("%s/build/vtest-s1-acceptance/build-crash",
                            c->host->source_root);
    shell(text_format("rm -rf '%s'", dir));
    int status =
        shell(text_format("cd '%s' && '%s' vcc -k vir_x87 -d '%s-out' --break "
                          "build-crash --record '%s' >/dev/null 2>&1",
                          c->host->source_root, self, dir, dir));
    if (status != 2)
        return text_format("the child exited with %d, expected 2", status);
    RunSummary s;
    if (!run_record_read(dir, &s) || s.complete || s.problem ||
        s.incidents != 1 || s.cases < 1)
        return text_format(
            "the archive: complete=%d incidents=%d cases=%d problem=%s",
            s.complete, s.incidents, s.cases, text_or_empty(s.problem));
    for (int k = 0; k < std::ssize(s.results_list); k++)
        if (strcmp(s.results_list[k].outcome, "ERROR") ||
            s.results_list[k].incident != 1)
            return text_format("%s: %s, expected ERROR against incident 1",
                               s.results_list[k].id, s.results_list[k].outcome);
    return nullptr;
}

/* state leakage: in one worker the second case fails; isolated, both pass (the archive says which) */
char *judge_leak(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    for (int isolated = 0; isolated < 2; isolated++) {
        char *dir = text_format("%s/build/vtest-s1-acceptance/leak-%d",
                                c->host->source_root, isolated);
        shell(text_format("rm -rf '%s'", dir));
        const char *flag = "";
        if (isolated)
            flag = "--isolate";
        int status =
            shell(text_format("cd '%s' && '%s' probe-leak -j 1 %s "
                              "--order canonical --record '%s' >/dev/null 2>&1",
                              c->host->source_root, self, flag, dir));
        RunSummary s;
        if (!run_record_read(dir, &s) || !s.complete)
            return text_format("the archive: %s", text_or_empty(s.problem));
        const char *want = "FAIL";
        int want_status = 1;
        if (isolated) {
            want = "PASS";
            want_status = 0;
        }
        if (status != want_status)
            return text_format("isolated=%d: exit %d, expected %d", isolated,
                               status, want_status);
        for (int k = 0; k < std::ssize(s.results_list); k++)
            if (!strcmp(s.results_list[k].id, "leak-read") &&
                strcmp(s.results_list[k].outcome, want))
                return text_format("isolated=%d: leak-read is %s, expected %s",
                                   isolated, s.results_list[k].outcome, want);
    }
    return nullptr;
}

/* two cases held at a barrier, one then faults, a third queued: the fault is CRASH with one incident, the peer and the
   queued case still get their verdicts */
char *judge_barrier(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *dir = text_format("%s/build/vtest-s1-acceptance/barrier",
                            c->host->source_root);
    shell(text_format("rm -rf '%s'", dir));
    int status = shell(text_format("cd '%s' && '%s' probe-barrier -j 2 --order "
                                   "canonical --record '%s' >/dev/null 2>&1",
                                   c->host->source_root, self, dir));
    if (status != 1)
        return text_format("the child exited with %d, expected 1", status);
    RunSummary s;
    if (!run_record_read(dir, &s) || !s.complete)
        return text_format("the archive: %s", text_or_empty(s.problem));
    struct Want {
        const char *id, *outcome;
    };
    static constexpr std::array<Want, 3> want = {
        {{.id = "held-pass", .outcome = "PASS"},
         {.id = "held-segv", .outcome = "CRASH"},
         {.id = "queued-pass", .outcome = "PASS"}}};
    for (const Want &w : want) {
        int found = 0;
        for (int k = 0; k < std::ssize(s.results_list); k++) {
            if (strcmp(s.results_list[k].id, w.id))
                continue;
            found++;
            if (strcmp(s.results_list[k].outcome, w.outcome))
                return text_format("%s: %s, expected %s", w.id,
                                   s.results_list[k].outcome, w.outcome);
        }
        if (found != 1)
            return text_format("%s has %d outcomes", w.id, found);
    }
    if (s.incidents != 1)
        return text_format("%d incidents, expected 1", s.incidents);
    return nullptr;
}

/* fail-fast: -x at one job in table order stops at the first failure; everything after it is NOT-RUN, never a pass */
char *judge_fail_fast(Context *c)
{
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *dir = text_format("%s/build/vtest-s1-acceptance/fail-fast",
                            c->host->source_root);
    shell(text_format("rm -rf '%s'", dir));
    int status =
        shell(text_format("cd '%s' && '%s' probe-outcomes -j 1 -x "
                          "--order canonical --record '%s' >/dev/null 2>&1",
                          c->host->source_root, self, dir));
    if (status != 1)
        return text_format("the child exited with %d, expected 1", status);
    RunSummary s;
    if (!run_record_read(dir, &s) || !s.complete)
        return text_format("the archive: %s", text_or_empty(s.problem));
    if (std::ssize(s.results_list) != std::ssize(c->probes))
        return text_format("%d outcomes for %d cases",
                           static_cast<int>(s.results_list.size()),
                           static_cast<int>(c->probes.size()));
    /* pass-1..3 PASS, fail-1 FAIL, then NOT-RUN: the table's first failure is the fourth row */
    for (int i = 0; i < std::ssize(c->probes); i++) {
        const char *want = "NOT-RUN";
        if (i < 3)
            want = "PASS";
        else if (i == 3)
            want = "FAIL";
        for (int k = 0; k < std::ssize(s.results_list); k++)
            if (!strcmp(s.results_list[k].id, c->probes[i].id) &&
                strcmp(s.results_list[k].outcome, want))
                return text_format("%s: %s, expected %s", c->probes[i].id,
                                   s.results_list[k].outcome, want);
    }
    return nullptr;
}

struct NamedJudge {
    const char *name;
    char *(*judge)(Context *);
};
constexpr std::array<NamedJudge, 17> judges = {{
    {.name = "fail-fast", .judge = judge_fail_fast},
    {.name = "barrier-crash", .judge = judge_barrier},
    {.name = "state-leak", .judge = judge_leak},
    {.name = "in-process-crash", .judge = judge_in_process},
    {.name = "build-crash", .judge = judge_build_crash},
    {.name = "machine-state", .judge = judge_machine_state},
    {.name = "program-modes", .judge = judge_program_modes},
    {.name = "named-runs", .judge = judge_named_runs},
    {.name = "progress", .judge = judge_progress},
    {.name = "compiler-modes", .judge = judge_compiler_modes},
    {.name = "selection", .judge = judge_selection},
    {.name = "failed-and-order", .judge = judge_failed_and_order},
    {.name = "crash-frames", .judge = judge_crash_frames},
    {.name = "require-process", .judge = judge_require_process},
    {.name = "collector", .judge = judge_collector},
    {.name = "cli", .judge = judge_cli},
    {.name = "fixtures", .judge = judge_fixtures},
}};

/* the first four cases are the runs of the matrix (-j 1/6 x seed 1/2) */
char *judge(void *, const Instance &instance)
{
    Context *c = &instance.get(workspace);
    for (const NamedJudge &named : judges)
        if (!strcmp(named.name, instance.test))
            return named.judge(c);
    if (!strncmp(instance.test, matrix_prefix, strlen(matrix_prefix)))
        return judge_matrix_suite(c, instance.test + strlen(matrix_prefix));
    int index = instance.index;
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    int jobs = 1;
    if (index % 2)
        jobs = 6;
    int seed = 1 + index / 2;
    char *dir = text_format("%s/build/vtest-s1-acceptance/run-%d",
                            c->host->source_root, index);
    shell(text_format("rm -rf '%s'", dir));
    int status =
        shell(text_format("cd '%s' && '%s' probe-outcomes -j %d --order "
                          "seed:%d --record '%s' "
                          ">/dev/null 2>&1",
                          c->host->source_root, self, jobs, seed, dir));
    if (status != 1)
        return text_format("the child exited with %d, expected 1", status);
    RunSummary s;
    if (!run_record_read(dir, &s))
        return text_dup("no archive");
    if (!s.complete)
        return text_format("the archive is incomplete: %s",
                           text_or_empty(s.problem));
    if (std::ssize(s.results_list) != std::ssize(c->probes))
        return text_format("%d outcomes for %d cases",
                           static_cast<int>(s.results_list.size()),
                           static_cast<int>(c->probes.size()));
    for (const OutcomeProbe &probe : c->probes) {
        int found = 0;
        for (int k = 0; k < std::ssize(s.results_list); k++) {
            if (strcmp(s.results_list[k].id, probe.id))
                continue;
            found++;
            if (strcmp(s.results_list[k].outcome, probe.expected))
                return text_format("%s: %s, expected %s", probe.id,
                                   s.results_list[k].outcome, probe.expected);
        }
        if (found != 1)
            return text_format("%s has %d outcomes", probe.id, found);
    }
    /* every case that ran has a start record (the -x run's NOT-RUN cases have none) */
    if (s.starts != std::ssize(c->probes))
        return text_format("%d start records for %d cases", s.starts,
                           static_cast<int>(c->probes.size()));
    /* each crash or error is explained by an incident record */
    int linked = 0;
    for (int k = 0; k < std::ssize(s.results_list); k++)
        if (s.results_list[k].incident)
            linked++;
    if (linked != 4 || s.incidents != 4)
        return text_format("%d results link to %d incidents, expected 3",
                           linked, s.incidents);
    /* a fault keeps its evidence: the signal and frames as module+offset, for a symbolizer */
    size_t stream_length = 0;
    char *stream = file_text(text_format("%s/run.jsonl", dir), &stream_length);
    if (!stream || !strstr(stream, R"j("signal":11,"address":)j") ||
        !strstr(stream, R"j("frames":[")j") || !strstr(stream, "+0x"))
        return text_dup("the SIGSEGV incident has no fault evidence");
    /* the offline reader and the report agree with the table (3 FAIL-class errors: 2 FAIL, 2 CRASH, 1 ERROR) */
    char *report = text_format("%s/report.xml", dir);
    if (shell(text_format("'%s' --report '%s' --junit-xml '%s'", self, dir,
                          report)))
        return text_dup("vtest report failed");
    size_t n = 0;
    char *xml = file_text(report, &n);
    if (!xml ||
        !strstr(xml, R"j(tests="9" failures="2" errors="4" skipped="0")j"))
        return text_format("the JUnit counts: %s", text_or_empty(xml));
    if (shell(text_format("'%s' --show '%s' >/dev/null", self, dir)) != 1)
        return text_dup("vtest show did not exit 1 for a run with failures");
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    collector.test("j1-seed1").uses({workspace});
    collector.test("j6-seed1").uses({workspace});
    collector.test("j1-seed2").uses({workspace});
    collector.test("j6-seed2").uses({workspace});
    collector.test("fail-fast").uses({workspace});
    collector.test("barrier-crash").uses({workspace});
    collector.test("state-leak").uses({workspace});
    collector.test("in-process-crash").uses({workspace});
    collector.test("build-crash").uses({workspace});
    for (const char *name : matrix_suites)
        /* (x86-leaf-frame runs x86-64 programs) */
        if (strcmp(name, "x86-leaf-frame") || !strcmp(h.cpu, "x86_64"))
            collector.test(text_format("%s%s", matrix_prefix, name))
                .uses({workspace});
    /* the machine state and --program are the in-process ELF loader's (vtest.cpp's image_load:
       x86-64 Linux only; TODO: #2182) */
    const bool has_elf_loader = strcmp(h.os, "darwin") != 0;
    if (has_elf_loader && !strcmp(h.cpu, "x86_64")) {
        collector.test("machine-state").uses({workspace});
        collector.test("program-modes").uses({workspace});
    } else {
        collector.drop("machine-state: no in-process loader for this host");
        collector.drop("program-modes: no in-process loader for this host");
    }
    if (has_elf_loader) {
        collector.test("require-process").uses({workspace});
    } else {
        collector.drop("require-process: the ELF loader's");
    }
    collector.test("named-runs").uses({workspace});
    collector.test("progress").uses({workspace});
    collector.test("compiler-modes").uses({workspace});
    collector.test("selection").uses({workspace});
    collector.test("failed-and-order").uses({workspace});
    collector.test("crash-frames").uses({workspace});
    collector.test("collector").uses({workspace});
    collector.test("cli").uses({workspace});
    collector.test("fixtures").uses({workspace});
    return collector_run("s1-acceptance", collector, judge, nullptr, o, true);
}

Suite acceptance_suite = {
    .name = "s1-acceptance",
    .covers = "src/bin/vtest src/port",
    .about = "SEP-3 S1: the outcome catalogue run as a child at -j 1 and -j 6, "
             "archive, show and JUnit against an independent table",
    .run = run_suite};
SuiteRegistration acceptance_registration(&acceptance_suite);

} // namespace

} // namespace vtest_suite
