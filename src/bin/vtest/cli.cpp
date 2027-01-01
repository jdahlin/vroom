#include "check.h"
#include "cli.h"
#include "option.h"
#include "suite.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

/* the words that were subcommands: named in the error, so that an old command line says what replaces it */
struct Retired {
    const char *word;
    const char *now;
};

constexpr std::array<Retired, 13> retired = {{
    {.word = "suite", .now = "vtest NAME"},
    {.word = "all", .now = "vtest"},
    {.word = "collect", .now = "vtest NAME --collect-only"},
    {.word = "check", .now = "vtest --check NAME"},
    {.word = "gen", .now = "vtest --gen NAME"},
    {.word = "snapshot", .now = "vtest --snapshot NAME"},
    {.word = "show", .now = "vtest --show ID"},
    {.word = "rerun", .now = "vtest --rerun ID"},
    {.word = "report", .now = "vtest --report ID"},
    {.word = "prune", .now = "vtest --prune"},
    {.word = "msvc-run", .now = "vtest --msvc-run MODE"},
    {.word = "build", .now = "(internal)"},
    {.word = "run", .now = "vtest --run NAME"},
}};

constexpr std::array<common::CmdlibOption, 47> option_rows = {
    {{.id = static_cast<int>(Opt::Keyword),
      .spelling = "-k",
      .metavar = "EXPRESSION",
      .description =
          "select cases: words, and, or, not, parentheses; a word is a "
          "case-insensitive substring of the id",
      .attached = false},
     {.id = static_cast<int>(Opt::Markers),
      .spelling = "-m",
      .metavar = "EXPRESSION",
      .description =
          "select cases by their `//% tags` the same way (exact words)",
      .attached = false},
     {.id = static_cast<int>(Opt::StopFirst),
      .spelling = "-x",
      .metavar = nullptr,
      .description = "stop at the first failure",
      .attached = false},
     {.id = static_cast<int>(Opt::MaxFail),
      .spelling = "--maxfail",
      .metavar = "N",
      .description = "stop after N failures",
      .attached = false},
     {.id = static_cast<int>(Opt::Failed),
      .spelling = "--failed",
      .metavar = nullptr,
      .description = "only the cases that failed last time (--lf)",
      .attached = false},
     {.id = static_cast<int>(Opt::Jobs),
      .spelling = "-j",
      .metavar = "N",
      .description = "jobs",
      .attached = false},
     {.id = static_cast<int>(Opt::Cores),
      .spelling = "--cores",
      .metavar = "DIR",
      .description = "share the cores of a `vtest --tests` run (it passes "
                     "this; cores.h)",
      .attached = false},
     {.id = static_cast<int>(Opt::Jobs),
      .spelling = "-n",
      .metavar = "N",
      .description = "jobs, as pytest-xdist's -n",
      .attached = false},
     {.id = static_cast<int>(Opt::Level),
      .spelling = "-O",
      .metavar = "L",
      .description = "the optimization level",
      .attached = false},
     {.id = static_cast<int>(Opt::Verbose),
      .spelling = "-v",
      .metavar = nullptr,
      .description = "a line per case",
      .attached = false},
     {.id = static_cast<int>(Opt::Quiet),
      .spelling = "-q",
      .metavar = nullptr,
      .description = "fewer lines",
      .attached = false},
     {.id = static_cast<int>(Opt::Progress),
      .spelling = "--progress",
      .metavar = "MODE",
      .description = "dots or none",
      .attached = false},
     {.id = static_cast<int>(Opt::Report),
      .spelling = "-r",
      .metavar = "LETTERS",
      .description = "short summary: f failed, s skipped, p passed, a all but "
                     "passed, A all",
      .attached = false},
     {.id = static_cast<int>(Opt::Report),
      .spelling = "-r",
      .metavar = "LETTERS",
      .description = "",
      .attached = true},
     {.id = static_cast<int>(Opt::Durations),
      .spelling = "--durations",
      .metavar = "N",
      .description = "print the N slowest cases (0: all)",
      .attached = false},
     {.id = static_cast<int>(Opt::NoCapture),
      .spelling = "-s",
      .metavar = nullptr,
      .description = "accepted: pytest's no-capture (see SEP-3)",
      .attached = false},
     {.id = static_cast<int>(Opt::Node),
      .spelling = "--node",
      .metavar = "ID",
      .description =
          "one case, PATH::ID or SUITE::ID (what the translation of those "
          "arguments passes)",
      .attached = false},
     {.id = static_cast<int>(Opt::Order),
      .spelling = "--order",
      .metavar = "ORDER",
      .description = "canonical, lpt or seed:N",
      .attached = false},
     {.id = static_cast<int>(Opt::Vflags),
      .spelling = "--vflags",
      .metavar = "FLAGS",
      .description = "flags for vcc alone",
      .attached = false},
     {.id = static_cast<int>(Opt::Program),
      .spelling = "--program",
      .metavar = "MODE",
      .description = "auto, inprocess or process: how a test program is run",
      .attached = false},
     {.id = static_cast<int>(Opt::Compiler),
      .spelling = "--compiler",
      .metavar = "MODE",
      .description = "auto, inprocess or process: how a test is compiled",
      .attached = false},
     {.id = static_cast<int>(Opt::Timeout),
      .spelling = "--timeout",
      .metavar = "MS",
      .description = "a suite's overall time",
      .attached = false},
     {.id = static_cast<int>(Opt::CaseTimeout),
      .spelling = "--case-timeout",
      .metavar = "MS",
      .description = "a case's time",
      .attached = false},
     {.id = static_cast<int>(Opt::OutDir),
      .spelling = "-d",
      .metavar = "OUTDIR",
      .description = "where build and run files go",
      .attached = false},
     {.id = static_cast<int>(Opt::Record),
      .spelling = "--record",
      .metavar = "DIR",
      .description = "write the run archive, DIR/run.jsonl",
      .attached = false},
     {.id = static_cast<int>(Opt::Junit),
      .spelling = "--junit",
      .metavar = "FILE",
      .description = "write a JUnit report",
      .attached = false},
     {.id = static_cast<int>(Opt::Replay),
      .spelling = "--replay",
      .metavar = "FILE",
      .description = "run exactly the case ids listed in FILE",
      .attached = false},
     {.id = static_cast<int>(Opt::Coverage),
      .spelling = "--coverage",
      .metavar = "FILE",
      .description = "write the coverage of the run to FILE",
      .attached = false},
     {.id = static_cast<int>(Opt::Why),
      .spelling = "--why",
      .metavar = nullptr,
      .description =
          "with --collect-only: also the dropped cases and the expansion shape",
      .attached = false},
     {.id = static_cast<int>(Opt::Inventory),
      .spelling = "--inventory",
      .metavar = "DIR",
      .description = "sema: every refusal, ranked, written to DIR",
      .attached = false},
     {.id = static_cast<int>(Opt::Bless),
      .spelling = "--bless",
      .metavar = nullptr,
      .description = "rewrite expectations",
      .attached = false},
     {.id = static_cast<int>(Opt::Keep),
      .spelling = "--keep",
      .metavar = nullptr,
      .description = "keep the build files",
      .attached = false},
     {.id = static_cast<int>(Opt::Full),
      .spelling = "--full",
      .metavar = nullptr,
      .description = "the whole corpus, not the fewest sources",
      .attached = false},
     {.id = static_cast<int>(Opt::Isolate),
      .spelling = "--isolate",
      .metavar = nullptr,
      .description = "one forked process per case",
      .attached = false},
     {.id = static_cast<int>(Opt::Pie),
      .spelling = "--pie",
      .metavar = nullptr,
      .description = "compile position-independent executables",
      .attached = false},
     {.id = static_cast<int>(Opt::Pic),
      .spelling = "--pic",
      .metavar = nullptr,
      .description = "compile position-independent code",
      .attached = false},
     {.id = static_cast<int>(Opt::CpuMask),
      .spelling = "--cpu-mask",
      .metavar = "F,G",
      .description = "pretend these CPU features are absent",
      .attached = false},
     {.id = static_cast<int>(Opt::CpuClaim),
      .spelling = "--cpu-claim",
      .metavar = "F,G",
      .description = "pretend these CPU features are present",
      .attached = false},
     {.id = static_cast<int>(Opt::Break),
      .spelling = "--break",
      .metavar = "HOW",
      .description = "test the watchdog: trap or hang",
      .attached = false},
     {.id = static_cast<int>(Opt::MsvcRoot),
      .spelling = "--msvc-root",
      .metavar = "DIR",
      .description =
          "the Windows target, run by Wine, against this msvc-wine install",
      .attached = false},
     {.id = static_cast<int>(Opt::Target),
      .spelling = "--target",
      .metavar = "NAME",
      .description = "wasm32 or wasm64: build for NAME-unknown-emscripten, "
                     "run by node (fetch-testsuites.sh emscripten node)",
      .attached = false},
     {.id = static_cast<int>(Opt::Linker),
      .spelling = "--linker",
      .metavar = "PROG",
      .description = "PROG (ld.lld, wasm-ld) links the programs, with vlink's "
                     "command line",
      .attached = false},
     {.id = static_cast<int>(Opt::Qemu),
      .spelling = "--qemu",
      .metavar = nullptr,
      .description = "arm64 Linux, run by qemu-aarch64, on another CPU",
      .attached = false},
     {.id = static_cast<int>(Opt::QemuSysroot),
      .spelling = "--qemu-sysroot",
      .metavar = "DIR",
      .description = "... with the C library in DIR (default "
                     "/usr/aarch64-linux-gnu)",
      .attached = false},
     {.id = static_cast<int>(Opt::Set),
      .spelling = "--set",
      .metavar = "KEY=VALUE",
      .description = "a registered option (listed below)",
      .attached = false},
     {.id = static_cast<int>(Opt::ProgressFile),
      .spelling = "--progress-file",
      .metavar = "FILE",
      .description = "write the dots to FILE",
      .attached = false},
     {.id = 0}}};

/* tools: the option names the part and takes its operand; the rest of the line is the part's */
struct Tool {
    const char *option;
    const char *part;
    bool operand;
};

constexpr std::array<Tool, 9> tools = {{
    {.option = "--check", .part = "check", .operand = true},
    {.option = "--list-xfails", .part = "list-xfails", .operand = false},
    {.option = "--gen", .part = "gen", .operand = true},
    {.option = "--snapshot", .part = "snapshot", .operand = true},
    {.option = "--msvc-run", .part = "msvc-run", .operand = true},
    {.option = "--show", .part = "show", .operand = true},
    {.option = "--rerun", .part = "rerun", .operand = true},
    {.option = "--report", .part = "report", .operand = true},
    {.option = "--prune", .part = "prune", .operand = false},
}};

bool takes_value(const char *argument)
{
    bool found = false;
    for (const common::CmdlibOption &o : option_rows)
        if (o.spelling && o.metavar && !o.attached &&
            !strcmp(argument, o.spelling))
            found = true;
    return found;
}

/* the '=' of --name=VALUE for a long option of the table that takes a value, else null */
const char *long_option_equals(const char *argument)
{
    const auto *equals = strchr(argument, '=');
    if (strncmp(argument, "--", 2) || !equals)
        return nullptr;
    auto length = static_cast<size_t>(equals - argument);
    const char *found = nullptr;
    for (const common::CmdlibOption &o : option_rows)
        if (o.spelling && o.metavar && !o.attached &&
            strlen(o.spelling) == length &&
            !strncmp(o.spelling, argument, length))
            found = equals;
    return found;
}

bool suite_named(const char *name, size_t length)
{
    bool found = false;
    for (const Suite *s = suite_first(); s; s = s->next)
        if (strlen(s->name) == length && !strncmp(s->name, name, length))
            found = true;
    return found;
}

/* PATH, as a path from the checkout (an absolute one under the working directory, "./", a trailing "/" cut) */
char *path_normalize(const char *path)
{
    std::array<char, 4096> cwd = {};
    char *text = text_dup(path);
    if (text[0] == '/' && getcwd(cwd.data(), cwd.size())) {
        size_t length = strlen(cwd.data());
        if (!strncmp(text, cwd.data(), length) && text[length] == '/')
            text += length + 1;
    }
    while (!strncmp(text, "./", 2))
        text += 2;
    size_t end = strlen(text);
    while (end > 1 && text[end - 1] == '/')
        text[--end] = 0;
    return text;
}

bool path_inside(const char *inner, const char *outer)
{
    size_t length = strlen(outer);
    return !strncmp(inner, outer, length) &&
           (inner[length] == 0 || inner[length] == '/');
}

/* the suites whose `covers` has a directory that contains PATH or lies inside it: added to `suites` (no suite twice);
   how many suites matched */
int paths_select(const char *path, common::vector<char *> *suites)
{
    int matched = 0;
    /* the programs a suite built are in OUT/vtest-out/NAME[-O<level>]/: that path selects NAME */
    if (const char *out = strstr(path, "vtest-out/")) {
        const char *name = out + strlen("vtest-out/");
        size_t length = strcspn(name, "/");
        std::array<char, 128> base = {};
        snprintf(base.data(), base.size(), "%.*s",
                 static_cast<int>(std::min<size_t>(length, base.size() - 1)),
                 name);
        char *level = strstr(base.data(), "-O");
        if (level && level[2] >= '0' && level[2] <= '9' && level[3] == 0)
            *level = 0;
        if (suite_named(base.data(), strlen(base.data()))) {
            suites->push_back(text_dup(base.data()));
            return 1;
        }
    }
    for (const Suite *s = suite_first(); s; s = s->next) {
        char *list = text_dup(s->covers);
        bool covers = false;
        for (char *directory = strtok(list, " "); directory;
             directory = strtok(nullptr, " "))
            if (path_inside(path, directory) || path_inside(directory, path))
                covers = true;
        if (!covers)
            continue;
        matched++;
        bool known = false;
        for (const char *suite : *suites)
            if (!strcmp(suite, s->name))
                known = true;
        if (!known)
            suites->push_back(text_dup(s->name));
    }
    return matched;
}

/* the case names a test input PATH stands for: a file's stem, or every source's stem below a directory (pytest's
   `path`); nothing for a path outside src/test (a source directory selects the suites that cover it, whole) */
void path_nodes(const char *path, common::vector<char *> *nodes)
{
    if (strncmp(path, "src/test/", 9))
        return;
    struct stat st = {};
    if (stat(path, &st)) {
        fprintf(stderr, "vtest: no such test input '%s'\n", path);
        exit(4);
    }
    static constexpr std::array<const char *, 5> suffixes = {
        ".c", ".cpp", ".vir", ".s", ".S"};
    common::vector<char *> files;
    if (S_ISDIR(st.st_mode))
        files_below(path, suffixes.data(), static_cast<int>(suffixes.size()),
                    &files);
    else
        files.push_back(text_dup(path));
    if (S_ISDIR(st.st_mode)) { /* (a case may be a directory: abi) */
        const char *last = strrchr(path, '/');
        nodes->push_back(text_dup(last + 1));
    }
    for (char *file : files) {
        const char *base = strrchr(file, '/');
        if (base)
            base++;
        else
            base = file;
        char *stem = text_dup(base);
        nodes->push_back(
            text_dup(stem)); /* (some suites name a case by its file name) */
        char *dot = strrchr(stem, '.');
        if (dot)
            *dot = 0;
        nodes->push_back(stem);
    }
}

void usage_print(FILE *out)
{
    fputs(
        "usage: vtest [OPTIONS] [SUITE[::TEXT]...]\n"
        "\n"
        "  no SUITE            every suite this host can run: collects, runs, "
        "prints dots (-v: a line per case)\n"
        "  SUITE               one suite; SUITE::ID only that case (and its "
        "[parameter] rows)\n"
        "  PATH                a directory or file of the checkout: the suites "
        "that "
        "cover it; under src/test only its files' cases; PATH::ID one case\n"
        "\n"
        "  --collect-only, --co  list a suite's cases, run nothing (one "
        "SUITE)\n"
        "  --lf                  as --failed\n"
        "  --verify-each         the checks policy: VIR's verifier around "
        "every pass\n"
        "\n"
        "options (a long one also as --name=VALUE)\n",
        out);
    for (const common::CmdlibOption &o : option_rows) {
        if (!o.spelling || o.attached)
            continue;
        std::array<char, 48> head = {};
        snprintf(head.data(), head.size(), "%s", o.spelling);
        if (o.metavar)
            snprintf(head.data(), head.size(), "%s %s", o.spelling, o.metavar);
        fprintf(out, "  %-26s %s\n", head.data(), o.description);
    }
    fputs(
        "\ntools\n"
        "  --check NAME|all    the source checks             --gen NAME "
        "[--check]   the generators\n"
        "  --snapshot NAME     record clang's answers        --msvc-run "
        "emit|judge  the MSVC job\n"
        "  --list-xfails [TEXT...]                            the expected "
        "failures, by issue, path or target\n"
        "  --show ID  --rerun ID  --report ID  --prune        the run archive\n"
        "  --run NAME  --list-runs                            named runs\n"
        "  --tests [--preset NAME] [-L RE] [-R RE] ...        the test list "
        "(src/tests.cmake)\n"
        "\n"
        "suites:",
        out);
    for (const Suite *s = suite_first(); s; s = s->next)
        if (!s->probe)
            fprintf(out, " %s", s->name);
    fputs("\noptions (--set KEY=VALUE):\n", out);
    for (const OptionSpec *o = option_first(); o; o = o->next)
        fprintf(out, "  %-24s %s (default %s)\n", o->key, o->about, o->initial);
}

/* the vector's storage, a null pointer after its *new_argc arguments */
char **vector_end(common::vector<char *> &arguments, int *new_argc)
{
    *new_argc = static_cast<int>(arguments.size());
    arguments.push_back(nullptr);
    return arguments.data();
}

} // namespace

const common::CmdlibOption *option_table()
{
    return option_rows.data();
}

char **cli_translate(int argc, char **argv, int *new_argc, int *exit_code)
{
    *exit_code = 0;
    if (argc > 1 && !strcmp(argv[1], "--internal")) {
        /* a part of vtest started by vtest: the vector without the marker */
        common::vector<char *> result;
        result.push_back(argv[0]);
        for (int i = 2; i < argc; i++)
            result.push_back(argv[i]);
        return vector_end(result, new_argc);
    }
    if (argc > 1 &&
        (!strcmp(argv[1], "--run") || !strcmp(argv[1], "--list-runs") ||
         !strcmp(argv[1], "--tests"))) {
        *new_argc = argc;
        return argv;
    }
    /* every suite named or selected by a path is `--only NAME` in the vector of `all` */
    common::vector<char *> result, suites, rest;
    result.push_back(argv[0]);
    common::vector<char *>
        nodes; /* PATH, PATH::ID and SUITE::ID: pytest node ids */
    bool collect_only = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) {
            usage_print(stdout);
            *new_argc = 0;
            return nullptr;
        }
        for (const Tool &tool : tools) {
            if (!suites.empty() ||
                strcmp(
                    a,
                    tool.option)) /* (`NAME --check` is the suite's own option) */
                continue;
            if (tool.operand && i + 1 >= argc) {
                fprintf(stderr, "vtest: %s needs an operand (vtest --help)\n",
                        a);
                *exit_code = 4;
                return nullptr;
            }
            if (!rest.empty() || collect_only) {
                fprintf(stderr,
                        "vtest: options before %s are not used by it: put "
                        "them after it (vtest --help)\n",
                        a);
                *exit_code = 4;
                return nullptr;
            }
            result.push_back(const_cast<char *>(tool.part));
            for (int k = i + 1; k < argc;
                 k++) /* the rest of the line is the tool's */
                result.push_back(argv[k]);
            return vector_end(result, new_argc);
        }
        if (!strcmp(a, "--collect-only") || !strcmp(a, "--co")) {
            collect_only = true;
        } else if (!strcmp(a, "--verify-each")) {
            /* the checks policy: VIR's verifier and the allocation check around every pass (CI's `checks` job) */
            rest.push_back(const_cast<char *>("--vflags"));
            rest.push_back(const_cast<char *>("-fvir-verify -fvir-check"));
        } else if (!strcmp(a, "--lf")) {
            rest.push_back(const_cast<char *>("--failed"));
        } else if (!strcmp(a, "-n") && i + 1 < argc) {
            rest.push_back(const_cast<char *>("-j"));
            rest.push_back(argv[++i]);
        } else if (const char *equals = long_option_equals(a)) {
            /* --name=VALUE is --name VALUE: everything after this sees the one form */
            rest.push_back(
                text_format("%.*s", static_cast<int>(equals - a), a));
            rest.push_back(const_cast<char *>(equals + 1));
        } else if (a[0] == '-') {
            rest.push_back(argv[i]);
            if (takes_value(a) && i + 1 < argc)
                rest.push_back(argv[++i]);
        } else {
            const char *colons = strstr(a, "::");
            size_t length = strlen(a);
            if (colons)
                length = static_cast<size_t>(colons - a);
            if (!suite_named(a, length) && strchr(a, '/')) {
                /* a directory or file of the checkout: the suites that cover it, and for a test input the cases
                   of its files (PATH::ID: that id alone) */
                char *path_text = text_dup(a);
                if (colons)
                    path_text[length] = 0;
                char *path = path_normalize(path_text);
                int matched = paths_select(path, &suites);
                common::vector<char *> found;
                path_nodes(
                    path,
                    &found); /* (a missing test input is refused here, also for PATH::ID) */
                if (colons)
                    nodes.push_back(text_dup(colons + 2));
                else
                    for (char *node : found)
                        nodes.push_back(node);
                if (matched == 0) {
                    fprintf(stderr, "vtest: no suite covers '%s'\n", a);
                    *exit_code = 4;
                    return nullptr;
                }
                continue;
            }
            if (!suite_named(a, length)) {
                for (const Retired &old : retired) {
                    if (!strcmp(a, old.word)) {
                        fprintf(stderr,
                                "vtest: there are no subcommands: `vtest %s` "
                                "is now `%s` (vtest --help)\n",
                                a, old.now);
                        *exit_code = 4;
                        return nullptr;
                    }
                }
                fprintf(
                    stderr,
                    "vtest: no suite named '%.*s' (vtest --help lists them)\n",
                    static_cast<int>(length), a);
                *exit_code = 4;
                return nullptr;
            }
            if (colons) /* (bound to its suite: the suite process keeps only its own) */
                nodes.push_back(text_dup(a));
            argv[i][length] =
                0; /* (the argument is ours: SUITE::TEXT is cut at the colons) */
            suites.push_back(argv[i]);
        }
    }
    if (collect_only && suites.size() != 1) {
        fprintf(stderr, "vtest: --collect-only lists one SUITE\n");
        *exit_code = 4;
        return nullptr;
    }
    if (suites.empty()) {
        result.push_back(const_cast<char *>("all"));
    } else if (suites.size() == 1) {
        result.push_back(const_cast<char *>("suite"));
        if (collect_only)
            result.back() = const_cast<char *>("collect");
        result.push_back(suites[0]);
    } else {
        result.push_back(const_cast<char *>("all"));
        for (char *suite : suites) {
            result.push_back(const_cast<char *>("--only"));
            result.push_back(suite);
        }
    }
    for (const char *node : nodes) {
        result.push_back(const_cast<char *>("--node"));
        result.push_back(const_cast<char *>(node));
    }
    result.append_range(rest);
    return vector_end(result, new_argc);
}

} // namespace vtest_suite
