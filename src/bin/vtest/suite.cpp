/*
 * vtest collect / vtest suite: see suite.h.  The phases are separate and timed:
 * collect (the host probe, the case list), build (one `vtest build` process:
 * compile and link every case in this checkout's own compiler), run (the
 * built images, in shards: one `vtest run --shard K/N` process each, so a
 * crash or hang stays in its shard), judge (exit status and output against
 * the expectation files).  No other compiler is run.
 */
#include "native.h"
#include "collect.h"
#include "cores.h"
#include "option.h"
#include "run-record.h"
#include "collector.h"
#include "port/clock.h"
#include "port/job-regions.h"
#include "port/task.h"
#include <algorithm>
#include <array>
#include <errno.h>
#include <host/posix.h>
#include "port/path.h"
#include "port/process.h"
#include "check.h"
#include "port/tree.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/utsname.h>
#include <unistd.h>
#endif

namespace vtest_suite
{

static Suite *suite_head = nullptr;

SuiteRegistration::SuiteRegistration(Suite *suite)
{
    suite->next = suite_head;
    suite_head = suite;
}

Suite *suite_first()
{
    return suite_head;
}

const char *outcome_kind(bool passed, bool xfail, bool infrastructure)
{
    if (infrastructure)
        return "fail";
    if (passed && xfail)
        return "xpass";
    if (passed)
        return "pass";
    if (xfail)
        return "xfail";
    return "fail";
}

bool xfail_covers(const char *declared, const char *stage)
{
    if (!declared)
        return strcmp(stage, "lost") != 0 && strcmp(stage, "signal") != 0 &&
               strcmp(stage, "timeout") != 0;
    return !strcmp(declared, stage);
}

const char *xfail_stage_named(const char *bug)
{
    if (strstr(bug, ", signal: "))
        return "signal";
    if (strstr(bug, ", timeout: "))
        return "timeout";
    return nullptr;
}

namespace
{

/* the archive's name of a verdict kind; a failure's stage says CRASH, TIMEOUT or ERROR (no result at all) */
const char *outcome_label(const char *kind, const char *stage)
{
    if (!strcmp(kind, "fail")) {
        if (!strcmp(stage, "signal"))
            return "CRASH";
        if (!strcmp(stage, "timeout"))
            return "TIMEOUT";
        if (!strcmp(stage, "lost"))
            return "ERROR";
        if (!strcmp(stage, "unsupported"))
            return "UNSUPPORTED";
    }
    if (!strcmp(kind, "pass"))
        return "PASS";
    if (!strcmp(kind, "xfail"))
        return "XFAIL";
    if (!strcmp(kind, "xpass"))
        return "XPASS";
    return "FAIL";
}

/* a passing case has no failing stage */
const char *stage_of(const char *kind, const char *stage)
{
    if (!strcmp(kind, "pass"))
        return nullptr;
    return stage;
}

/* the machine state of a faulted run (ID.fault, written by the in-process loader), or nothing */
const char *fault_evidence_of(const char *out_dir, const char *id)
{
    size_t length = 0;
    char *text = file_text(text_format("%s/%s.fault", out_dir, id), &length);
    if (!text || !length)
        return nullptr;
    return text;
}

struct Outcome {
    const char *kind; /* pass, fail, xfail, xpass */
    const char
        *stage; /* compile, link, load, run, output, exit, timeout, signal */
    char *detail;
    double milliseconds;
};

/* vtest itself again, with these arguments */
port::ChildProcess spawn(char **argv)
{
    std::array<char, 4096> self = {};
    port::ChildProcess child;

    if (port::process_executable(self.data(), self.size()) <= 0 ||
        !port::process_start(self.data(), argv, &child)) {
        fprintf(stderr, "vtest: cannot start another vtest\n");
        exit(2);
    }
    return child;
}

/* mkdir -p: DIR and the parents that do not exist yet */
void make_directories(const char *dir)
{
    std::array<char, 4096> path = {};
    size_t length = strlen(dir);
    if (length >= path.size())
        return;
    memcpy(path.data(), dir, length + 1);
    for (size_t i = 1; i < length; i++) {
        if (path[i] != '/')
            continue;
        path[i] = 0;
        mkdir(path.data(), 0777);
        path[i] = '/';
    }
    mkdir(path.data(), 0777);
}

int wait_for(port::ChildProcess child)
{
    port::ChildExit how;

    port::process_wait(&child, -1, &how);
    if (how.signal)
        return 128 + how.signal;
    return how.code;
}

/* vtest run -d DIR --timeout MS --shard K/N [--wine PROG] [--resume] [--isolate] */
/* the build stage: one `vtest build` process for every case (the compiler's driver library and its pool reused), or with
   --compiler process one process per case, o.jobs of them at a time, each with a manifest of its own and its own
   results file, merged into build.tsv in the manifest's order */
int build_stage(const Options &o, common::vector<char *> &build_args,
                const char *manifest, int case_count, const char *out_dir)
{
    if (strcmp(o.compiler, "process"))
        return wait_for(spawn(build_args.data()));
    size_t length = 0;
    char *text = file_text(manifest, &length);
    if (!text)
        return 2;
    common::vector<char *> lines;
    for (char *line = text; *line;) {
        char *end = strchr(line, '\n');
        if (!end)
            break;
        *end = 0;
        lines.push_back(line);
        line = end + 1;
    }
    int rc = 0;
    int width = std::max(1, o.jobs);
    for (int first = 0; first < std::ssize(lines); first += width) {
        common::vector<port::ChildProcess> children;
        for (int i = first; i < std::ssize(lines) && i < first + width; i++) {
            char *own = text_format("%s/manifest-%d", out_dir, i);
            if (FILE *f = fopen(own, "w")) {
                fprintf(f, "%s\n", lines[i]);
                fclose(f);
            }
            common::vector<char *> args;
            for (int k = 0; k < std::ssize(build_args) && build_args[k]; k++) {
                if (k == 3)
                    args.push_back(own);
                else if (k == 7)
                    args.push_back(text_dup(
                        "1")); /* (the -j value: this process compiles one case) */
                else
                    args.push_back(build_args[k]);
            }
            args.push_back(text_dup("--results"));
            args.push_back(text_format("build-%d.tsv", i));
            args.push_back(nullptr);
            children.push_back(spawn(args.data()));
        }
        for (int k = 0; k < std::ssize(children); k++)
            rc |= wait_for(children[k]);
    }
    /* build.tsv: the children's lines in the manifest's order */
    char *merged = text_format("%s/build.tsv", out_dir);
    FILE *out = fopen(merged, "w");
    if (!out)
        rc |= 1;
    for (int i = 0; i < std::ssize(lines) && out; i++) {
        size_t n = 0;
        char *part = file_text(text_format("%s/build-%d.tsv", out_dir, i), &n);
        if (part) {
            if (fwrite(part, 1, n, out) != n)
                rc |= 1;
        } else
            rc |= 2;
    }
    if (out && fclose(out) != 0)
        rc |= 1;
    (void)case_count;
    return rc;
}

/* (run_host: the suite's host, for what a shard runs its images with) */
const Host *run_host;

port::ChildProcess shard_spawn(const char *out_dir, const char *timeout, int k,
                               int shards, bool resume, bool isolate,
                               const char *wine, const char *program)
{
    common::vector<char *> args;
    args.push_back(text_dup("vtest"));
    args.push_back(text_dup("--internal"));
    args.push_back(text_dup("run"));
    args.push_back(text_dup("-d"));
    args.push_back(text_dup(out_dir));
    args.push_back(text_dup("--timeout"));
    args.push_back(text_dup(timeout));
    args.push_back(text_dup("--shard"));
    args.push_back(text_format("%d/%d", k, shards));
    if (wine) {
        args.push_back(text_dup("--wine"));
        args.push_back(text_dup(wine));
    }
    if (run_host && run_host->qemu) {
        args.push_back(text_dup("--qemu"));
        args.push_back(text_dup(run_host->qemu));
        args.push_back(text_dup("--qemu-sysroot"));
        args.push_back(text_dup(run_host->sysroot));
    }
    if (run_host && run_host->wasm_bits) {
        args.push_back(text_dup("--wasm"));
        args.push_back(text_dup(run_host->cpu));
        args.push_back(text_dup("--wasm-node"));
        args.push_back(text_dup(run_host->node));
        args.push_back(text_dup("--wasm-launcher"));
        args.push_back(text_dup(run_host->wasm_launcher));
        if (run_host->wasm_pthread_layout) {
            args.push_back(text_dup("--wasm-pthread-layout"));
            args.push_back(text_dup(run_host->wasm_pthread_layout));
        }
    }
    if (cores_directory()) {
        args.push_back(text_dup("--cores"));
        args.push_back(text_dup(cores_directory()));
    }
    if (resume)
        args.push_back(text_dup("--resume"));
    if (isolate)
        args.push_back(text_dup("--isolate"));
    args.push_back(text_dup("--program"));
    args.push_back(text_dup(program));
    args.push_back(nullptr);
    return spawn(args.data());
}

char *first_line_of_errors(const char *path)
{
    size_t n = 0;
    char *text = file_text(path, &n);
    if (!text)
        return text_dup("");
    /* the first line that says error, else the first line */
    char *best = text;
    for (char *line = text; line && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        if (strstr(line, "error")) {
            best = line;
            break;
        }
        line = nullptr;
        if (end)
            line = end + 1;
    }
    char *end = strchr(best, '\n');
    if (end)
        *end = 0;
    if (strlen(best) > 200)
        best[200] = 0;
    char *r = text_dup(best);
    free(text);
    return r;
}

/* the first line of each list the other lacks, for a failure's line */
char *symbols_difference(const char *want, const char *got)
{
    if (!want)
        return text_dup("no .symbols file (vtest suite --bless makes it)");
    std::array<char, 400> text{};
    int used = 0;
    const std::array<const char *, 2> kinds = {"missing", "extra"};
    const std::array<std::array<const char *, 2>, 2> lists = {
        {{want, got}, {got, want}}};
    for (size_t k = 0; k < 2; k++) {
        int shown = 0;
        for (const char *line = lists[k][0]; *line && shown < 2;) {
            const char *end = strchr(line, '\n');
            auto n = static_cast<size_t>(end - line);
            char *copy = text_format("%.*s\n", static_cast<int>(n), line);
            if (!strstr(lists[k][1], copy)) {
                int put = snprintf(
                    text.data() + used, text.size() - static_cast<size_t>(used),
                    "%s %.*s; ", kinds[k], static_cast<int>(n), line);
                if (put > 0 && static_cast<size_t>(used + put) < text.size())
                    used += put;
                shown++;
            }
            free(copy);
            line = end + 1;
        }
    }
    return text_format("symbols differ: %s", text.data());
}

struct Row {
    char *id;
    char *status;
    int code;
    double milliseconds;
};

/* ID STATUS CODE MS lines of a results file, added to rows (a later file wins) */
void rows_read(const char *path, common::vector<Row> *rows)
{
    size_t n = 0;
    char *text = file_text(path, &n);
    if (!text)
        return;
    for (char *line = text; *line;) {
        char *end = strchr(line, '\n');
        if (!end)
            break;
        *end = 0;
        Row r = {};
        r.id = strsep(&line, "\t");
        r.status = strsep(&line, "\t");
        r.code = 0;
        r.milliseconds = 0;
        if (line) {
            r.code = atoi(strsep(&line, "\t"));
            if (line)
                r.milliseconds = atof(line);
        }
        rows->push_back(r);
        line = end + 1;
    }
}

bool matches_filter(const Options &o, const char *name)
{
    return case_selected(o, name);
}

void junit_write(const Options &o, const char *suite,
                 common::vector<Case> &cases, common::vector<Outcome> &out,
                 double seconds)
{
    FILE *f = fopen(o.junit, "w");
    if (!f) {
        perror(o.junit);
        return;
    }
    int failures = 0;
    for (int i = 0; i < std::ssize(out); i++)
        failures +=
            !strcmp(out[i].kind, "fail") || !strcmp(out[i].kind, "xpass");
    fprintf(f, R"(<?xml version="1.0"?>
<testsuite name="%s" tests="%d" failures="%d" time="%.3f">
)",
            suite, static_cast<int>(cases.size()), failures, seconds);
    for (int i = 0; i < std::ssize(cases); i++) {
        fprintf(f, R"(<testcase name="%s" time="%.3f")", cases[i].name,
                out[i].milliseconds / 1000);
        if (!strcmp(out[i].kind, "pass"))
            fprintf(f, "/>\n");
        else if (!strcmp(out[i].kind, "xfail"))
            fprintf(f, "><skipped message=\"xfail: %s\"/></testcase>\n",
                    cases[i].xfail);
        else {
            fprintf(f, "><failure message=\"%s: ", out[i].stage);
            for (const char *p = out[i].detail; *p; p++)
                switch (*p) {
                case '<':
                    fputs("&lt;", f);
                    break;
                case '>':
                    fputs("&gt;", f);
                    break;
                case '&':
                    fputs("&amp;", f);
                    break;
                case '"':
                    fputs("&quot;", f);
                    break;
                default:
                    if (static_cast<unsigned char>(*p) >= 32)
                        fputc(*p, f);
                }
            fprintf(f, "\"/></testcase>\n");
        }
    }
    fprintf(f, "</testsuite>\n");
    fclose(f);
}

void usage()
{
    fprintf(stderr,
            "usage: vtest [OPTIONS] [SUITE[::ID]...]  (vtest --help)\nsuites:");
    for (const Suite *s = suite_first(); s; s = s->next)
        fprintf(stderr, " %s", s->name);
    fprintf(stderr, "\n");
}

} // namespace

/* `vtest all [-j N] [OPTIONS]`: every suite this host can run, as `vtest NAME -j 1 OPTIONS` children, N of
   them at a time (the slowest of the last run first, so that they overlap with the rest), each suite's log in
   build/vtest-all/NAME.txt and its time in NAME.time.  A suite that could run nothing here (another host's, or
   without the corpus fetch-testsuites.sh brings) is skipped, not failed: its exit status says so.  The exit status is 1 when a suite failed. */
namespace
{

struct AllSuite {
    const char *name;
    double last_time;
    char *log;
    port::ChildProcess child;
    bool running; /* (the suite process started) */
    double started;
    char *dots_file;
    long dots_read; /* how much of its progress file the parent has printed */
};

} // namespace

SuiteOutcome suite_outcome(int status, const char *last_line)
{
    if (status == exit_nothing_run)
        return SuiteOutcome::Skipped;
    if (status != 0)
        return SuiteOutcome::Failed;
    /* (a suite of another host does nothing, and says so) */
    if (strstr(last_line, "needs "))
        return SuiteOutcome::Skipped;
    return SuiteOutcome::Passed;
}

namespace
{

/* the number before WORD (" passed", " failed", ...) in the last line of TEXT that has " passed,"; 0 when there is none */
int count_in_summary(const char *text, const char *word)
{
    const char *line = nullptr;
    for (const char *p = text; (p = strstr(p, " passed,")); p++)
        line = p;
    if (!line)
        return 0;
    const char *start = line;
    while (start > text && start[-1] != '\n')
        start--;
    std::array<char, 64> key = {};
    snprintf(key.data(), key.size(), " %s", word);
    const char *at = strstr(start, key.data());
    const char *end = strchr(start, '\n');
    if (!at || (end && at > end))
        return 0;
    const char *digits = at;
    while (digits > start && digits[-1] >= '0' && digits[-1] <= '9')
        digits--;
    return atoi(digits);
}

void rule(const char *title, char fill)
{
    int width = 80;
    int length = static_cast<int>(strlen(title));
    int left = (width - length - 2) / 2;
    for (int i = 0; i < left; i++)
        putchar(fill);
    printf(" %s ", title);
    for (int i = left + length + 2; i < width; i++)
        putchar(fill);
    putchar('\n');
}

} // namespace

/* one progress character per test, filled across the whole terminal width, the count of tests so far at the end of each
   row (the reserved columns are the room for " [123456]") */
namespace
{

struct DotPrinter {
    int width = 80;
    int column = 0;
    int total = 0;
    long expected =
        0; /* the tests of the last run (0: unknown, the running count is shown instead) */
};

/* " [ 70%]" at the end of a row of dots: the share of the last run's tests done; the count while none is known */
char *row_end(const DotPrinter &p)
{
    if (p.expected > 0)
        return text_format(" [%3d%%]", static_cast<int>(std::min<long>(
                                           100, p.total * 100L / p.expected)));
    return text_format(" [%6d]", p.total);
}

void dot_print(DotPrinter *p, char symbol)
{
    fputc(symbol, stderr);
    p->column++;
    p->total++;
    if (p->column >= p->width - 9) {
        fprintf(stderr, "%s\n", row_end(*p));
        p->column = 0;
    }
}

/* the characters the suite has written since the last call */
void dots_drain(AllSuite *a, DotPrinter *p)
{
    FILE *f = fopen(a->dots_file, "rb");
    if (!f)
        return;
    fseek(f, a->dots_read, SEEK_SET);
    for (int c = 0; (c = fgetc(f)) != EOF;) {
        dot_print(p, static_cast<char>(c));
        a->dots_read++;
    }
    fclose(f);
    fflush(stderr);
}

} // namespace

int all_main(int argc, char **argv)
{
    std::array<char, 4096> self = {};
    if (port::process_executable(self.data(), self.size()) <= 0) {
        fprintf(stderr, "vtest all: cannot find my own path\n");
        return 2;
    }
    int slots = port::task_cpus_probe().granted;
    Options::Order order = Options::Order::Lpt;
    common::vector<char *> passed_on;
    const char *record_root = nullptr;
    common::vector<char *>
        only_names; /* the suites named on the command line (none: every suite) */
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--only") && i + 1 < argc)
            only_names.push_back(argv[++i]);
        else if (!strcmp(argv[i], "-j") && i + 1 < argc)
            slots = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--order") && i + 1 < argc) {
            const char *ord = argv[++i];
            if (!strcmp(ord, "canonical"))
                order = Options::Order::Canonical;
            else if (!strcmp(ord, "lpt"))
                order = Options::Order::Lpt;
            else {
                passed_on.push_back(argv[i - 1]);
                passed_on.push_back(argv[i]);
            }
        } else if (!strcmp(argv[i], "--record") && i + 1 < argc) {
            record_root = argv
                [++i]; /* (each suite's child gets a directory of its own below it) */
        } else if (!strcmp(argv[i], "-d")) {
            /* (every suite would reset the same directory) */
            fprintf(stderr, "vtest all: -d is for one suite\n");
            return 2;
        } else
            passed_on.push_back(argv[i]);
    }
    bool shares_cores = false;
    for (const char *argument : passed_on)
        shares_cores = shares_cores || !strcmp(argument, "--cores");
    slots = std::max(slots, 1);
    make_directories("build/vtest-all");
    common::vector<AllSuite> suites;
    for (const Suite *s = suite_first(); s; s = s->next) {
        bool named = false;
        for (int i = 0; i < std::ssize(only_names); i++)
            if (!strcmp(only_names[i], s->name))
                named = true;
        if (!only_names.empty() && !named)
            continue;
        if (only_names.empty() && s->probe)
            continue;
        AllSuite &a = suites.emplace_back();
        a.name = s->name;
        a.log = text_format("build/vtest-all/%s.txt", s->name);
        a.dots_file = text_format("build/vtest-all/%s.dots", s->name);
        remove(
            a.dots_file); /* (the last run's, until the suite starts its own) */
        char *times = text_format("build/vtest-all/%s.time", s->name);
        size_t length = 0;
        if (char *text = file_text(times, &length))
            a.last_time = atof(text);
    }
    std::sort(suites.begin(), suites.end(),
              [order](const AllSuite &a, const AllSuite &b) {
                  if (order == Options::Order::Lpt &&
                      a.last_time != b.last_time)
                      return a.last_time > b.last_time;
                  return strcmp(a.name, b.name) < 0;
              });
    bool usage_error = false;
    int passed = 0, skipped = 0, failed = 0, deselected = 0, next = 0,
        running_slots = 0;
    bool selecting =
        false; /* -k: a suite none of whose cases match is deselected, as pytest does, not skipped */
    for (int i = 0; i < std::ssize(passed_on); i++)
        if (!strcmp(passed_on[i], "-k") || !strcmp(passed_on[i], "-m") ||
            !strcmp(passed_on[i], "--node"))
            selecting = true;
    double total_time = 0;
    for (int i = 0; i < std::ssize(suites); i++)
        total_time += suites[i].last_time;
    DotPrinter dots;
    dots.width = terminal_width();
    int cases_passed = 0, cases_failed = 0, cases_xfail = 0, cases_dropped = 0;
    common::vector<const char *> skips;
    common::vector<int> active;
    common::vector<int> active_jobs;
    common::vector<const char *> failures;
    double t0 = port::clock_seconds();
    rule("vtest session starts", '=');
    {
        port::TaskCpus cpus = port::task_cpus_probe();
        char *model = host_cpu_model();
        std::array<char, 256> directory = {};
        if (!getcwd(directory.data(), directory.size()))
            directory[0] = 0;
        std::array<char, 128> system = {};
#ifndef _WIN32
        utsname names = {};
        if (uname(&names) == 0)
            snprintf(system.data(), system.size(), "%s %s", names.sysname,
                     names.machine);
#endif
        printf("platform %s, %s, %d CPUs granted\n", system.data(), model,
               cpus.granted);
        printf("rootdir: %s\n", directory.data());
        printf("run: %d suites at a time, order %s", slots,
               choose_text(order == Options::Order::Lpt, "slowest first",
                           "by name"));
        for (int i = 0; i < std::ssize(passed_on); i++)
            printf(" %s", passed_on[i]);
        printf("\n");
        printf("collecting ... ");
        fflush(stdout);
        /* every suite lists its tests (`vtest NAME --collect-only`, a few at a time): the total is known before the first runs */
        for (int base = 0; base < std::ssize(suites); base += slots) {
            int count = std::min(slots, static_cast<int>(suites.size()) - base);
            common::vector<port::ChildProcess> kids;
            common::vector<bool> started;
            for (int i = 0; i < count; i++) {
                AllSuite &a = suites[base + i];
                common::vector<char *> args;
                args.push_back(self.data());
                args.push_back(text_dup("--internal"));
                args.push_back(text_dup("collect"));
                args.push_back(const_cast<char *>(a.name));
                for (int k = 0; k < std::ssize(passed_on); k++)
                    args.push_back(passed_on[k]);
                args.push_back(nullptr);
                int fd = port::file_create(
                    text_format("build/vtest-all/%s.collect", a.name));
                port::ChildProcess &child = kids.emplace_back();
                started.push_back(port::process_start(self.data(), args.data(),
                                                      &child, ".", -1, fd, fd));
                if (fd >= 0)
                    port::file_close(fd);
            }
            for (int i = 0; i < count; i++) {
                port::ChildExit ignored{};
                if (started[i])
                    while (!port::process_wait(&kids[i], 20, &ignored)) {
                    }
            }
        }
        for (int i = 0; i < std::ssize(suites); i++) {
            size_t length = 0;
            char *text = file_text(
                text_format("build/vtest-all/%s.collect", suites[i].name),
                &length);
            const char *at = nullptr;
            if (text)
                at = strstr(text, " collected");
            if (!at)
                continue;
            const char *digits = at;
            while (digits > text && digits[-1] >= '0' && digits[-1] <= '9')
                digits--;
            dots.expected += atol(digits);
        }
        printf("collected %ld tests in %d suites\n", dots.expected,
               static_cast<int>(suites.size()));
        printf("running ...\n");
        fflush(stdout);
    }
    while (next < std::ssize(suites) || !active.empty()) {
        while (next < std::ssize(suites) && running_slots < slots) {
            AllSuite &a = suites[next];
            int remaining = static_cast<int>(suites.size()) - next;
            int free_slots = slots - running_slots;
            int suite_jobs = 1;
            if (remaining < free_slots)
                suite_jobs = std::max(1, free_slots / remaining);
            /* a suite that took a large share of the last run gets that share of the slots (rounded up), so that the
               few long ones, which set the length of the run, are not each held to one job */
            if (total_time > 0 && a.last_time > 0) {
                double exact = a.last_time * slots / total_time;
                int share = static_cast<int>(exact);
                if (share < exact)
                    share++;
                suite_jobs = std::max(suite_jobs, std::min(share, free_slots));
            }
            common::vector<char *> args;
            args.push_back(self.data());
            args.push_back(text_dup("--internal"));
            args.push_back(text_dup("suite"));
            args.push_back(const_cast<char *>(a.name));
            args.push_back(text_dup("-j"));
            if (shares_cores) /* (as wide as the cores that are free) */
                args.push_back(text_format("%d", slots));
            else
                args.push_back(text_format("%d", suite_jobs));
            args.push_back(text_dup("--progress-file"));
            args.push_back(a.dots_file);
            for (int i = 0; i < std::ssize(passed_on); i++)
                args.push_back(passed_on[i]);
            if (record_root) {
                args.push_back(text_dup("--record"));
                args.push_back(text_format("%s/%s", record_root, a.name));
            }
            args.push_back(nullptr);
            int fd = port::file_create(a.log);
            a.started = port::clock_seconds();
            a.running = port::process_start(self.data(), args.data(), &a.child,
                                            ".", -1, fd, fd);
            if (fd >= 0)
                port::file_close(fd);
            active.push_back(next++);
            active_jobs.push_back(suite_jobs);
            running_slots += suite_jobs;
        }
        int finished_k = -1;
        port::ChildExit how{};
#ifndef _WIN32
        if (!active.empty()) {
            int st = 0;
            pid_t done = 0;
            while (done == 0) {
                done = waitpid(-1, &st, WNOHANG);
                if (done == 0) {
                    for (int k = 0; k < std::ssize(active); k++)
                        dots_drain(&suites[active[k]], &dots);
                    usleep(5000);
                }
            }
            if (done > 0) {
                if (WIFSIGNALED(st))
                    how.signal = WTERMSIG(st);
                else
                    how.code = WEXITSTATUS(st);
                for (int k = 0; k < std::ssize(active); k++) {
                    if (suites[active[k]].running &&
                        suites[active[k]].child.pid == done) {
                        finished_k = k;
                        break;
                    }
                }
            }
        }
#endif
        for (int k = 0; k < std::ssize(active); k++) {
            AllSuite &a = suites[active[k]];
#ifndef _WIN32
            if (a.running && k != finished_k)
                continue;
#else
            if (a.running && !port::process_wait(&a.child, 2, &how))
                continue;
#endif
            dots_drain(&a, &dots);
            double t = port::clock_seconds() - a.started;
            int status = 1;
            if (a.running && how.signal)
                status = 128 + how.signal;
            else if (a.running)
                status = how.code;
            size_t length = 0;
            char *text = file_text(a.log, &length);
            const char *last = "";
            if (text && length) {
                char *end = text + length;
                while (end > text && (end[-1] == '\n' || end[-1] == ' '))
                    *--end = 0;
                last = end;
                while (last > text && last[-1] != '\n')
                    last--;
            }
            SuiteOutcome outcome = suite_outcome(status, last);
            if (outcome == SuiteOutcome::Skipped && selecting &&
                strstr(text, ": no case collected (")) {
                deselected++;
            } else if (outcome == SuiteOutcome::Failed) {
                if (status == 4)
                    usage_error = true; /* a child refused its arguments */
                failed++;
                failures.push_back(a.name);
            } else if (outcome == SuiteOutcome::Skipped) {
                skipped++;
                skips.push_back(text_format("%s: %s", a.name, last));
            } else {
                passed++;
            }
            if (text && length) {
                cases_passed += count_in_summary(text, "passed");
                cases_failed += count_in_summary(text, "failed");
                cases_xfail += count_in_summary(text, "xfail");
                cases_dropped += count_in_summary(text, "dropped");
            }
            if (FILE *f = fopen(text_format("build/vtest-all/%s.time", a.name),
                                "w")) {
                fprintf(f, "%.2f\n", t);
                fclose(f);
            }
            running_slots -= active_jobs[k];
            active[k] = active.back();
            active.pop_back();
            active_jobs[k] = active_jobs.back();
            active_jobs.pop_back();
            k--;
            /* (the suite swapped into slot k+1 is still running: it must not be taken for the one that ended) */
            finished_k = -1;
        }
    }
    double elapsed = port::clock_seconds() - t0;
    if (dots.column > 0) {
        dots.expected = dots.total; /* (the run is over: it is all of it) */
        fprintf(stderr, "%s\n", row_end(dots));
        fflush(stderr);
    }
    if (!failures.empty()) {
        printf("\n");
        rule("FAILURES", '=');
    }
    for (int i = 0; i < std::ssize(failures); i++) {
        rule(failures[i], '_');
        /* the end of its log, so a CI run shows why without the artifact */
        size_t length = 0;
        char *text = file_text(
            text_format("build/vtest-all/%s.txt", failures[i]), &length);
        if (text && length) {
            char *end = text + length;
            int lines = 0;
            char *from = end;
            while (from > text && lines < option_int("report.tail-lines")) {
                from--;
                if (*from == '\n' && from + 1 < end)
                    lines++;
            }
            /* its own "N passed, 0 failed" line says nothing about why it failed */
            for (char *line = from; line && *line;) {
                char *eol = strchr(line, '\n');
                if (eol)
                    *eol = 0;
                if (!(strstr(line, " passed, ") && strstr(line, ", 0 failed")))
                    printf("%s\n", line);
                if (!eol)
                    break;
                line = eol + 1;
            }
        } else {
            printf("(the log is empty: the suite was killed or hung)\n");
        }
    }
    if (!failures.empty() || !skips.empty()) {
        printf("\n");
        rule("short test summary", '=');
        for (int i = 0; i < std::ssize(failures); i++)
            printf("FAILED  %s\n", failures[i]);
        for (int i = 0; i < std::ssize(skips); i++)
            printf("SKIPPED %s\n",
                   skips[i]); /* name and the reason the suite gave */
    }
    printf("\n");
    char *tally = text_format("%d passed", passed);
    if (failed)
        tally = text_format("%d failed, %s", failed, tally);
    if (skipped)
        tally = text_format("%s, %d skipped", tally, skipped);
    if (deselected)
        tally = text_format("%s, %d deselected", tally, deselected);
    tally = text_format("%s in %.2fs", tally, elapsed);
    rule(tally, '=');
    printf("%d suites; cases: %d passed, %d failed, %d xfail, %d dropped\n",
           static_cast<int>(suites.size()), cases_passed, cases_failed,
           cases_xfail, cases_dropped);
    if (usage_error)
        return 4;
    if (selecting && deselected && !passed && !failed && !skipped)
        return exit_nothing_run;
    return failed != 0;
}

namespace
{
const char *running_suite_work = "build/work";
} // namespace

char *suite_work_directory()
{
    return text_dup(running_suite_work);
}

int suite_main(int argc, char **argv)
{
    run_record_command(argc,
                       argv); /* the archive records how to run this again */
    bool collect_only = !strcmp(argv[1], "collect");
    if (argc < 3) {
        usage();
        return 2;
    }
    const Suite *suite = nullptr;
    for (const Suite *s = suite_first(); s; s = s->next)
        if (!strcmp(s->name, argv[2]))
            suite = s;
    if (!suite) {
        usage();
        return 2;
    }
    Options o;
    const char *progress_mode_name = "dots";
    bool progress_verbose = false;
    o.jobs = port::task_cpus_probe().granted;
    const common::CmdlibOption *table = option_table();
    for (int i = 3; i < argc;) {
        const char *value = nullptr;
        int id = common::cmdlib_match(table, argc - i, argv + i, &value);
        if (!id) {
            for (const common::CmdlibOption *c = table; c->spelling; c++)
                if (c->metavar && !c->attached &&
                    !strcmp(argv[i], c->spelling)) {
                    fprintf(stderr, "vtest: %s needs a value\n", argv[i]);
                    return 4;
                }
            fprintf(stderr, "vtest: unknown option %s (vtest --help)\n",
                    argv[i]);
            return 4;
        }
        i++;
        if (value && i < argc && value == argv[i])
            i++; /* the operand was the next argument */
        switch (static_cast<Opt>(id)) {
        case Opt::ProgressFile:
            progress_file_set(value);
            break;
        case Opt::Jobs:
            o.jobs = atoi(value);
            break;
        case Opt::Cores:
            cores_use(value);
            break;
        case Opt::Node: {
            /* SUITE::ID names one suite's case: another suite's is not this one's, and an id is matched whole */
            const char *colons = strstr(value, "::");
            if (!colons)
                o.nodes.push_back(const_cast<char *>(value));
            else if (!strncmp(value, suite->name, strlen(suite->name)) &&
                     colons == value + strlen(suite->name)) {
                o.nodes.push_back(text_format("\x01%s", colons + 2));
                o.nodes.push_back(
                    text_format("\x01%s/%s", suite->name, colons + 2));
            }
            break;
        }
        case Opt::Markers:
            if (const char *why = marker_error(value)) {
                fprintf(stderr, "vtest: -m '%s': %s\n", value, why);
                return 4;
            }
            o.markers = const_cast<char *>(value);
            break;
        case Opt::Keyword:
            if (!o.filters.empty()) {
                fprintf(stderr, "vtest: one -k expression, as pytest's: "
                                "-k 'a or b'\n");
                return 4;
            }
            if (const char *why = select_error(value)) {
                fprintf(stderr, "vtest: -k '%s': %s\n", value, why);
                return 4;
            }
            o.filters.push_back(const_cast<char *>(value));
            break;
        case Opt::Level:
            o.level = value;
            if (value[0] != '-')
                o.level = text_format("-O%s", value);
            break;
        case Opt::Vflags: {
            char *copy = text_dup(value);
            for (char *rest = copy, *w = nullptr; (w = strsep(&rest, " \t"));)
                if (*w)
                    o.vflags.push_back(w);
            break;
        }
        case Opt::CaseTimeout:
            o.case_deadline_milliseconds = std::max(0, atoi(value));
            break;
        case Opt::Timeout:
            o.timeout_milliseconds = atoi(value);
            break;
        case Opt::OutDir:
            o.out_directory = value;
            break;
        case Opt::Record:
            o.record = value;
            break;
        case Opt::Junit:
            o.junit = value;
            break;
        case Opt::CpuMask:
            o.cpu_mask = value;
            break;
        case Opt::CpuClaim:
            o.cpu_claim = value;
            break;
        case Opt::Break:
            o.break_how = value;
            break;
        case Opt::Pie:
            o.pic = "-fPIE";
            break;
        case Opt::Pic:
            o.pic = "-fPIC";
            break;
        case Opt::Inventory:
            o.inventory = value;
            break;
        case Opt::Why:
            o.why = true;
            break;
        case Opt::Bless:
            o.bless = true;
            break;
        case Opt::MsvcRoot:
            o.msvc_root = value;
            break;
        case Opt::Target:
            if (strcmp(value, "wasm32") && strcmp(value, "wasm64")) {
                fprintf(stderr,
                        "vtest: --target takes wasm32 or wasm64, not %s\n",
                        value);
                return 2;
            }
            o.target = value;
            break;
        case Opt::Linker:
            o.linker = value;
            native_linker = value;
            break;
        case Opt::Qemu:
            if (!o.qemu_sysroot)
                o.qemu_sysroot = "/usr/aarch64-linux-gnu";
            break;
        case Opt::QemuSysroot:
            o.qemu_sysroot = value;
            break;
        case Opt::Keep:
            o.keep = true;
            break;
        case Opt::Full:
            o.full = true;
            break;
        case Opt::Isolate:
            o.isolate = true;
            break;
        case Opt::Progress:
            progress_mode_name = value;
            break;
        case Opt::Verbose:
            progress_verbose = true;
            break;
        case Opt::Compiler:
        case Opt::Program: {
            const char *name = "compiler";
            if (static_cast<Opt>(id) == Opt::Program)
                name = "program";
            if (strcmp(value, "auto") && strcmp(value, "inprocess") &&
                strcmp(value, "process")) {
                fprintf(stderr,
                        "vtest: --%s takes auto, inprocess or process, "
                        "not %s\n",
                        name, value);
                return 2;
            }
            if (static_cast<Opt>(id) == Opt::Program)
                o.program = value;
            else
                o.compiler = value;
            break;
        }
        case Opt::Set:
            break; /* (validated and kept by options_apply in main) */
        case Opt::Coverage:
            o.coverage = value;
            break;
        case Opt::Replay:
            o.replay = value;
            break;
        case Opt::Order:
            if (!strcmp(value, "canonical"))
                o.order = Options::Order::Canonical;
            else if (!strcmp(value, "lpt"))
                o.order = Options::Order::Lpt;
            else if (!strncmp(value, "seed:", 5)) {
                o.order = Options::Order::Seed;
                o.seed = strtoull(value + 5, nullptr, 10);
            } else {
                usage();
                return 2;
            }
            break;
        case Opt::Quiet:
            o.quiet = true;
            break;
        case Opt::StopFirst:
            o.first = true;
            o.max_failures = 1;
            break;
        case Opt::Report:
            if (!*value) {
                fprintf(stderr, "vtest: -r needs a value\n");
                return 4;
            }
            o.report = value;
            break;
        case Opt::NoCapture:
            break; /* pytest's no-capture: accepted, see SEP-3 */
        case Opt::Durations:
            o.durations = atoi(value);
            break;
        case Opt::MaxFail:
            o.max_failures = atoi(value);
            o.first = o.max_failures > 0;
            break;
        case Opt::Failed:
            o.failed_only = true;
            break;
        }
    }
    if (o.coverage) /* (the lists are built in order, from state the workers would share) */
        o.jobs = 1;
    if (!progress_configure(progress_mode_name, progress_verbose)) {
        fprintf(stderr,
                "vtest: --progress takes none or dots (live is not built), not "
                "%s\n",
                progress_mode_name);
        return 2;
    }
    double t0 = port::clock_seconds();
    o.failed_file =
        text_format("build/vtest-failed/%s%s%s%s.txt", suite->name, o.level,
                    choose_text(o.target != nullptr, "-", ""),
                    choose_text(o.target != nullptr, o.target, ""));
    if (o.failed_only) {
        size_t length = 0;
        char *text = file_text(o.failed_file, &length);
        for (char *rest = text; rest && (text = strsep(&rest, "\n"));)
            if (*text)
                o.failed_names.push_back(text);
    }
    Host host = {};
    host_probe(&host, argv[0], o.msvc_root, o.target, o.qemu_sysroot);
    /* a suite's scratch directory, also for the suites that run themselves: they write into it */
    if (!o.out_directory) {
        /* beside the tools: build/linux/src/vtest-out/NAME-O2 */
        std::array<char, 4096> self = {};
        ssize_t len = port::process_executable(self.data(), self.size());
        const char *base = ".";
        char *slash = nullptr;
        if (len > 0)
            slash = strrchr(self.data(), '/');
        if (slash) {
            *slash = 0;
            base = self.data();
        }
        o.out_directory =
            text_format("%s/vtest-out/%s%s", base, suite->name, o.level);
        if (o.target) /* (another target's files beside this host's) */
            o.out_directory = text_format("%s-%s", o.out_directory, o.target);
        /* (two tests of one run may be this suite at this level) */
        if (cores_directory()) {
            make_directories(text_format("%s/vtest-out", base));
            lock_until_exit(text_format("%s.lock", o.out_directory));
        }
    }
    /* the suites that run themselves mkdir only the last component: its parents must exist */
    make_directories(o.out_directory);
    {
        std::array<char, 4096> here = {};
        if (o.out_directory[0] != '/' && !strchr(o.out_directory, ':') &&
            getcwd(here.data(), here.size()))
            running_suite_work =
                text_format("%s/%s/work", here.data(), o.out_directory);
        else
            running_suite_work = text_format("%s/work", o.out_directory);
    }
    if (suite->run) {
        o.list = collect_only;
        o.why = o.why && collect_only;
        return suite->run(host, o);
    }
    char *out_dir = text_format("%s", o.out_directory);
    if (!collect_only &&
        (!port::tree_remove(out_dir) || !port::tree_make(out_dir))) {
        fprintf(stderr, "vtest: cannot make %s\n", out_dir);
        return 2;
    }
    Collected all;
    if (suite->native_c && host.wasm_bits && !host_runs_native_c(host))
        case_drop(&all, suite->name,
                  "no emscripten sysroot or no node in work/ "
                  "(src/scripts/fetch-testsuites.sh emscripten node)");
    else if (host.wasm_bits && !suite->native_c)
        case_drop(&all, suite->name,
                  "not a suite of programs built for the target (--target)");
    else if (suite->native_c && !host_runs_native_c(host))
        case_drop(
            &all, suite->name,
            "this host has no C runtime files for its Linux target (crt1.o, "
            "libc, libgcc ...)");
    else
        suite->collect(host, o, &all);
    if (suite->darwin_gap && !strcmp(host.os, "darwin"))
        for (Case &c : all.cases)
            if (!c.xfail)
                c.xfail = text_dup(suite->darwin_gap);
    /* the suite's cases are the tests of a Collector like any other suite's: one declaration of each id (a duplicate is a
       collection error), the same expansion that `--collect-only` and the run archive list */
    common::vector<Instance> instances;
    common::vector<char *> collector_dropped;
    if (all.tests)
        all.tests->expand(&instances, &collector_dropped);
    common::vector<Case> cases;
    /* (a test without axes has one instance, in declaration order: instance k is case k) */
    for (int i = 0; i < std::ssize(instances) && i < std::ssize(all.cases); i++)
        if (matches_filter(o, all.cases[i].name))
            cases.push_back(all.cases[i]);
    double collected = port::clock_seconds();
    RunRecord record;
    /* (a snapshot suite opens its archive itself, once: a second open would truncate the first's selection) */
    if (o.record && !suite->snapshot && !collect_only &&
        !cases
             .empty()) { /* (listing or an empty selection leaves an existing archive alone) */
        if (!run_record_open(&record, o.record, suite->name, o.level, o.seed)) {
            fprintf(stderr, "%s: cannot write %s/run.jsonl\n", suite->name,
                    o.record);
            return 2;
        }
        for (int i = 0; i < std::ssize(cases); i++)
            run_record_case(&record, cases[i].name);
        fflush(record.file); /* the selection is on disk before anything runs */
    }
    if (collect_only) {
        for (int i = 0; i < std::ssize(cases); i++)
            printf("%s\n", cases[i].name);
        if (o.why)
            for (int i = 0; i < std::ssize(all.dropped); i++)
                printf("dropped %s: %s\n", all.dropped[i].name,
                       all.dropped[i].why);
        fprintf(stderr, "%s: %d collected, %d dropped\n", suite->name,
                static_cast<int>(cases.size()),
                static_cast<int>(all.dropped.size()));
        if (cases.empty())
            return exit_nothing_run;
        return 0;
    }
    if (cases.empty()) {
        const char *hint = "";
        if (!all.dropped.empty())
            hint = "; `vtest collect --why` says why";
        fprintf(stderr, "%s: no case collected (%d dropped%s)\n", suite->name,
                static_cast<int>(all.dropped.size()), hint);
        return exit_nothing_run;
    }
    if (suite->snapshot)
        return snapshot_run(*suite, o, cases,
                            static_cast<int>(all.dropped.size()), t0);
    out_dir = realpath(o.out_directory, nullptr);
    /* the manifest of vtest build: ID, cwd, the arguments, "--and" between sources */
    char *manifest = text_format("%s/manifest", out_dir);
    FILE *m = fopen(manifest, "w");
    for (int i = 0; i < std::ssize(cases); i++) {
        Case &c = cases[i];
        fprintf(m, "%s\x1f%s", c.id, c.cwd);
        if (c.build == Case::Build::CompileOnly)
            fprintf(m, "\x1f--vtest-compile-only");
        if (c.build == Case::Build::LinkOnly)
            fprintf(m, "\x1f--vtest-link-only");
        if (c.needs_process)
            fprintf(m, "\x1f--vtest-native");
        if (c.timeout_milliseconds)
            fprintf(m, "\x1f--vtest-timeout\x1f%d", c.timeout_milliseconds);
        for (int s = 0; s < std::ssize(c.sources); s++) {
            if (s)
                fprintf(m, "\x1f--and");
            for (int a = 0; a < c.sources[s].argc; a++)
                fprintf(m, "\x1f%s", c.sources[s].argv[a]);
        }
        fprintf(m, "\n");
    }
    fclose(m);
    /* what a run needs beside the image: arguments, standard input, a longer limit */
    for (int i = 0; i < std::ssize(cases); i++) {
        Case &c = cases[i];
        if (!c.args.empty()) {
            char *file = text_format("%s/%s.args", out_dir, c.id);
            if (FILE *f = fopen(file, "w")) {
                for (int a = 0; a < std::ssize(c.args); a++)
                    fprintf(f, "%s\n", c.args[a]);
                fclose(f);
            }
            free(file);
        }
        if (c.stdin_text) {
            char *file = text_format("%s/%s.stdin", out_dir, c.id);
            if (FILE *f = fopen(file, "w")) {
                fputs(c.stdin_text, f);
                fclose(f);
            }
            free(file);
        }
        if (c.timeout_milliseconds) {
            char *file = text_format("%s/%s.timeout", out_dir, c.id);
            if (FILE *f = fopen(file, "w")) {
                fprintf(f, "%d", c.timeout_milliseconds);
                fclose(f);
            }
            free(file);
        }
    }
    char *jobs = text_format("%d", o.jobs);
    common::vector<char *> build_args;
    build_args.push_back(text_dup("vtest"));
    build_args.push_back(text_dup("--internal"));
    build_args.push_back(text_dup("build"));
    build_args.push_back(manifest);
    build_args.push_back(text_dup("-d"));
    build_args.push_back(out_dir);
    build_args.push_back(text_dup("-j"));
    build_args.push_back(jobs);
    if (cores_directory()) {
        build_args.push_back(text_dup("--cores"));
        build_args.push_back(text_dup(cores_directory()));
    }
    if (port::job_regions_checked) {
        build_args.push_back(text_dup("--set"));
        build_args.push_back(text_dup("regions.check=1"));
    }
    if (suite->native_c && host.wasm_bits) {
        /* wasm objects linked as wasm-ld would (wasm-target.cpp), every module run by node */
        build_args.push_back(text_dup("--wasm"));
        build_args.push_back(text_dup(host.cpu));
        if (const char *other = o.linker) {
            char *found = tool_path(other);
            if (!found)
                found = text_dup(other);
            build_args.push_back(text_dup("--linker"));
            build_args.push_back(found);
        }
        build_args.push_back(text_dup("--native-all"));
        common::vector<char *> prefix, libraries;
        wasm_link_prefix(host, suite->link_atomic, &prefix);
        /* (libc++abi: only the atomic suite's C++ case, whose thread-safe variant no test names) */
        wasm_link_libraries(host, suite->link_atomic, suite->link_atomic,
                            &libraries);
        for (char *p : prefix) {
            build_args.push_back(text_dup("--exe-pre"));
            build_args.push_back(p);
        }
        for (char *l : libraries) {
            build_args.push_back(text_dup("--link"));
            build_args.push_back(l);
        }
    } else if (suite->native_c && !strcmp(host.os, "windows")) {
        /* COFF objects linked as link.exe would, against the MSVC libraries on LIB */
        build_args.push_back(text_dup("--msvc"));
        /* (the helpers a compiler for the target calls are vccrt.lib, a default library of vlink) */
        for (const char *l : {"msvcrt.lib", "vcruntime.lib", "ucrt.lib",
                              "kernel32.lib", "legacy_stdio_definitions.lib"}) {
            build_args.push_back(text_dup("--link"));
            build_args.push_back(text_dup(l));
        }
    } else if (suite->native_c && !strcmp(host.os, "darwin")) {
        /* a Mach-O program: vlink picks the format from the objects, libSystem is -lc */
        build_args.push_back(text_dup("--link"));
        build_args.push_back(text_dup("-lc"));
    } else if (suite->native_c) {
        /* --program process: every image is a program of the system's loader, as arm64's always are */
        if (!strcmp(host.cpu, "aarch64") || !strcmp(o.program, "process")) {
            /* every case is a program of the system's loader (or qemu's), linked by vlink; --linker PROG (ld.lld) links with another linker, as the arm64 results were first taken */
            if (const char *other = o.linker) {
                char *found = tool_path(other);
                if (!found)
                    found = text_dup(other);
                build_args.push_back(text_dup("--linker"));
                build_args.push_back(found);
            }
            build_args.push_back(text_dup("--native-all"));
            build_args.push_back(text_dup("--dynamic-linker"));
            build_args.push_back(text_dup(host.dynamic_linker));
        }
        const std::array<const char *, 4> libs = {host.libgcc, host.libgcc_s,
                                                  host.libm, host.libc};
        for (const char *l : libs) {
            build_args.push_back(text_dup("--link"));
            build_args.push_back(text_dup(l));
        }
        if (suite->link_atomic && host.libatomic) {
            build_args.push_back(text_dup("--link"));
            build_args.push_back(text_dup(host.libatomic));
        }
        const std::array<const char *, 3> pre = {host.crt1, host.crti,
                                                 host.crtbegin};
        for (const char *l : pre) {
            build_args.push_back(text_dup("--exe-pre"));
            build_args.push_back(text_dup(l));
        }
        const std::array<const char *, 3> post = {host.libc_nonshared,
                                                  host.crtend, host.crtn};
        for (const char *l : post) {
            build_args.push_back(text_dup("--exe-post"));
            build_args.push_back(text_dup(l));
        }
    }
    build_args.push_back(nullptr);
    if (o.break_how && !strcmp(o.break_how, "build-crash")) {
        /* the test of the next block: the build process dies of a signal (--break build-crash) */
        build_args.clear();
        build_args.push_back(text_dup("vtest"));
        build_args.push_back(text_dup("--internal"));
        build_args.push_back(text_dup("build"));
        build_args.push_back(text_dup("--break-crash"));
        build_args.push_back(nullptr);
    }
    int rc = build_stage(o, build_args, manifest,
                         static_cast<int>(cases.size()), out_dir);
    if (rc) {
        fprintf(stderr, "vtest: build failed (exit %d)\n", rc);
        /* the build is one process for every case: nothing says which one it was on, so each case is ERROR against one
           incident (no case is NOT-RUN: whether it started is unknown) and the run ends incomplete */
        char *cause = text_format("the build process ended with %d", rc);
        std::array<char, 40> signal_evidence = {};
        if (rc > 128)
            snprintf(signal_evidence.data(), signal_evidence.size(),
                     R"j("signal":%d)j", rc - 128);
        const char *evidence = nullptr;
        if (signal_evidence[0])
            evidence = signal_evidence.data();
        if (record.file)
            run_record_incident(&record, cause, evidence);
        int incident = record.incidents;
        for (int i = 0; i < std::ssize(cases) && record.file; i++) {
            record.pending_incident = incident;
            run_record_result(&record, cases[i].name, "ERROR", "build", 0,
                              "the build process died; whether this case was "
                              "compiled is not known");
        }
        run_record_end(&record, false);
        return 2;
    }
    double built = port::clock_seconds();
    /* run: one process per shard */
    run_host = &host;
    int shards = std::max(1, std::min(o.jobs, static_cast<int>(cases.size())));
    char *timeout = text_format("%d", o.timeout_milliseconds);
    common::vector<port::ChildProcess> children;
    for (int k = 0; k < shards; k++)
        children.push_back(shard_spawn(out_dir, timeout, k, shards, false,
                                       o.isolate, host.wine, o.program));
    for (int k = 0; k < shards; k++) {
        int code = wait_for(children[k]);
        /* 3: a test damaged stdout or stderr; the shard saved its results and goes on */
        while (code == 3)
            code = wait_for(shard_spawn(out_dir, timeout, k, shards, true,
                                        o.isolate, host.wine, o.program));
        if (code)
            fprintf(stderr, "vtest: shard %d/%d ended with %d\n", k, shards,
                    code);
    }
    double ran = port::clock_seconds();
    /* judge */
    common::vector<Row> rows;
    char *path = text_format("%s/build.tsv", out_dir);
    rows_read(path, &rows);
    for (int k = 0; k < shards; k++) {
        /* a shard's file lists every test; only the positions it ran (index mod shards) are its */
        free(path);
        path = text_format("%s/results-shard%d.tsv", out_dir, k);
        if (shards == 1) /* (a lone shard writes results.tsv) */
            path = text_format("%s/results.tsv", out_dir);
        common::vector<Row> mine;
        rows_read(path, &mine);
        for (int i = k; i < std::ssize(mine) && i < std::ssize(rows);
             i += shards)
            rows[i] = mine[i];
    }
    common::vector<Outcome> outcomes;
    int pass = 0, fail = 0, xfail = 0, xpass = 0;
    for (int i = 0; i < std::ssize(cases); i++) {
        Case &c = cases[i];
        Outcome &r = outcomes.emplace_back();
        r.kind = "fail";
        r.stage = "run";
        r.detail = text_dup("");
        r.milliseconds = 0;
        Row *row = nullptr;
        if (i < std::ssize(rows) && !strcmp(rows[i].id, c.id))
            row = &rows[i];
        else {
            for (int k = 0; k < std::ssize(rows); k++)
                if (!strcmp(rows[k].id, c.id)) {
                    row = &rows[k];
                    break;
                }
        }
        bool passed = false;
        if (!row) {
            r.stage = "lost";
            r.detail = text_dup("no result: its shard ended early");
        } else {
            r.milliseconds = row->milliseconds;
            char *errfile = text_format("%s/%s.err", out_dir, c.id);
            if (!strcmp(row->status, "compile") ||
                !strcmp(row->status, "link")) {
                r.stage = row->status;
                r.detail = first_line_of_errors(errfile);
            } else if ((!strcmp(row->status, "compiled") &&
                        c.build == Case::Build::CompileOnly) ||
                       (!strcmp(row->status, "linked") &&
                        c.build == Case::Build::LinkOnly)) {
                passed = true;
            } else if (!strcmp(row->status, "unsupported")) {
                /* the host or the requested mode cannot run the case (a forced --program=inprocess of a program
                   that needs the system's loader): not a failure of the program */
                r.stage = "unsupported";
                r.detail = first_line_of_errors(errfile);
            } else if (!strcmp(row->status, "load")) {
                r.stage = "load";
                r.detail = first_line_of_errors(errfile);
            } else if (!strcmp(row->status, "timeout")) {
                r.stage = "timeout";
                r.detail = text_dup("the program ran past the limit");
            } else if (!strcmp(row->status, "signal")) {
                r.stage = "signal";
                r.detail = text_format("signal %d", row->code);
            } else if (!strcmp(row->status, "ok")) {
                char *outfile = text_format("%s/%s.out", out_dir, c.id);
                size_t got_length = 0;
                char *got = file_text(outfile, &got_length);
                if (!got)
                    got = text_dup("");
                if (!strcmp(
                        host.os,
                        "windows")) { /* the C runtime's text mode wrote "\r\n" for each "\n" */
                    size_t kept = 0;
                    for (size_t k = 0; k < got_length; k++)
                        if (got[k] != '\r' || k + 1 >= got_length ||
                            got[k + 1] != '\n')
                            got[kept++] = got[k];
                    got[kept] = 0;
                    got_length = kept;
                }
                /* (this host's own file: the x86-64 run's stays) */
                if (o.bless)
                    c.expect_path = expectation_own_path(c.expect_path);
                int code = row->code;
                /* a status is eight bits where the tests were written (a program returning -3 or 256); Windows keeps
                   all 32, except that 0xC.......-ish ones are exceptions, which stay whole */
                if (!strcmp(host.os, "windows") &&
                    (static_cast<unsigned>(code) >> 28) != 0xc)
                    code &= 0xff;
                if (code != c.expect.exit_code) {
                    r.stage = "exit";
                    r.detail = text_format("exit %d, expected %d", code,
                                           c.expect.exit_code);
                } else if (!c.output_free &&
                           (got_length != c.expect.length ||
                            memcmp(got, c.expect.output, got_length))) {
                    r.stage = "output";
                    run_record_attach(&record, c.name, "expected",
                                      c.expect.output, c.expect.length,
                                      c.expect_path);
                    run_record_attach(&record, c.name, "actual", got,
                                      got_length, c.expect_path);
                    r.detail = text_format(
                        "the output differs from %s (%zu bytes, expected %zu)",
                        c.expect_path, got_length, c.expect.length);
                    if (o.bless && expectation_write(c.expect_path, row->code,
                                                     got, got_length)) {
                        r.detail = text_format("blessed %s", c.expect_path);
                        passed = true;
                    }
                } else
                    passed = true;
                if (!passed && !strcmp(r.stage, "exit") && o.bless &&
                    row->code != c.expect.exit_code &&
                    expectation_write(c.expect_path, row->code, got,
                                      got_length)) {
                    r.detail = text_format("blessed %s", c.expect_path);
                    passed = true;
                }
                free(got);
                free(outfile);
            } else if (!strcmp(row->status, "built") ||
                       !strcmp(row->status, "native")) {
                /* the row says the image was made but not that it ran: the shard died before it wrote this case's result, so
                   the result is lost (an xfail does not cover that) */
                r.stage = "lost";
                r.detail = text_format(
                    "no result: the shard ended after building it (status %s)",
                    row->status);
            } else {
                r.stage = "run";
                r.detail = text_format("status %s", row->status);
            }
            free(errfile);
        }
        if (passed && c.symbols_path) {
            char *object = text_format("%s/%s.o", out_dir, c.id);
            const char *why = nullptr;
            char *got = object_symbols_text(object, &why);
            size_t want_length = 0;
            char *want = file_text(c.symbols_path, &want_length);
            if (!got) {
                passed = false;
                r.stage = "symbols";
                r.detail = text_dup(why);
            } else if (expect_arch && !want) {
                /* (no x86-64 symbols file: nothing is checked, and arm64 starts none) */
            } else if (!want || strcmp(got, want)) {
                if (o.bless) {
                    if (expect_arch && !strstr(c.symbols_path, expect_arch)) {
                        /* (arm64's differing symbols: NAME.aarch64.symbols, the x86-64 file stays) */
                        char *dot = strrchr(c.symbols_path, '.');
                        c.symbols_path =
                            text_format("%.*s.%s.symbols",
                                        static_cast<int>(dot - c.symbols_path),
                                        c.symbols_path, expect_arch);
                    }
                    FILE *f = fopen(c.symbols_path, "wb");
                    if (f) {
                        fputs(got, f);
                        fclose(f);
                    }
                } else {
                    passed = false;
                    r.stage = "symbols";
                    r.detail = symbols_difference(want, got);
                }
            }
            free(got);
            free(want);
            free(object);
        }
        size_t where_length = 0;
        bool uncovered = !row;
        if (!passed && c.xfail && !xfail_covers(c.xfail_stage, r.stage)) {
            uncovered = true;
            r.detail =
                text_format("%s (the xfail covers stage %s, not %s)", r.detail,
                            text_or_empty(c.xfail_stage), r.stage);
        }
        r.kind = outcome_kind(passed, c.xfail != nullptr, uncovered);
        if (!strcmp(r.kind, "fail") &&
            (!strcmp(r.stage, "signal") || !strcmp(r.stage, "timeout") ||
             !strcmp(r.stage, "lost")))
            run_record_incident(&record, r.detail,
                                fault_evidence_of(out_dir, c.id));
        char *where = file_text(text_format("%s/%s.program", out_dir, c.id),
                                &where_length);
        record.program = nullptr;
        if (where && !strcmp(where, "process"))
            record.program = "process";
        else if (where && !strcmp(where, "inprocess"))
            record.program = "inprocess";
        run_record_result(&record, c.name, outcome_label(r.kind, r.stage),
                          stage_of(r.kind, r.stage), r.milliseconds, r.detail);
        pass += !strcmp(r.kind, "pass");
        fail += !strcmp(r.kind, "fail");
        xfail += !strcmp(r.kind, "xfail");
        xpass += !strcmp(r.kind, "xpass");
        if (!o.quiet && (!o.first || fail + xpass <= o.max_failures) &&
            (!strcmp(r.kind, "fail") || !strcmp(r.kind, "xpass"))) {
            const char *label = "XPASS";
            if (!strcmp(r.kind, "fail"))
                label = "FAIL";
            printf("%s %s [%s] %s\n", label, c.name, r.stage, r.detail);
        }
    }
    double judged = port::clock_seconds();
    common::vector<char *> selected, failed_now;
    for (int i = 0; i < std::ssize(cases); i++) {
        selected.push_back(cases[i].name);
        if (!strcmp(outcomes[i].kind, "fail") ||
            !strcmp(outcomes[i].kind, "xpass"))
            failed_now.push_back(cases[i].name);
    }
    failures_record(o, selected, failed_now);
    if (o.junit)
        junit_write(o, suite->name, cases, outcomes, judged - t0);
    progress_finish();
    printf("%s%s: %d passed, %d failed, %d xfail, %d xpass, %d dropped  (%.1f "
           "s: collect %.2f, build %.2f, run %.2f, "
           "judge %.2f)\n",
           suite->name, o.level, pass, fail, xfail, xpass,
           static_cast<int>(all.dropped.size()), judged - t0, collected - t0,
           built - collected, ran - built, judged - ran);
    if (!o.keep && !fail && !xpass) {
        /* nothing to look at: the images are the bulk */
    }
    if (!run_record_end(&record, true))
        return 2;
    if (fail || xpass)
        return 1;
    return 0;
}

} // namespace vtest_suite
