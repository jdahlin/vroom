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

/* options that take the next argument as their value: it is never a suite name */
constexpr std::array<const char *, 26> value_options = {
    "-j",          "-n",         "-O",
    "-k",          "--vflags",   "--order",
    "--program",   "--compiler", "--record",
    "--junit",     "-d",         "--cpu-mask",
    "--cpu-claim", "--break",    "--msvc-root",
    "--timeout",   "--coverage", "--case-timeout",
    "--progress",  "--set",      "--replay",
    "--node",      "--maxfail",  "-m",
    "--durations", "-r"};

/* tools: the option names the part and takes its operand; the rest of the line is the part's */
struct Tool {
    const char *option;
    const char *part;
    bool operand;
};

constexpr std::array<Tool, 8> tools = {{
    {.option = "--check", .part = "check", .operand = true},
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
    bool value = false;
    for (const char *option : value_options)
        if (!strcmp(argument, option))
            value = true;
    return value;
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
int paths_select(const char *path, char **suites, int *suite_count)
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
            suites[(*suite_count)++] = text_dup(base.data());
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
        for (int i = 0; i < *suite_count; i++)
            if (!strcmp(suites[i], s->name))
                known = true;
        if (!known)
            suites[(*suite_count)++] = text_dup(s->name);
    }
    return matched;
}

/* the case names a test input PATH stands for: a file's stem, or every source's stem below a directory (pytest's
   `path`); nothing for a path outside src/test (a source directory selects the suites that cover it, whole) */
void path_nodes(const char *path, Array<char *> *nodes)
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
    Array<char *> files;
    if (S_ISDIR(st.st_mode))
        files_below(path, suffixes.data(), static_cast<int>(suffixes.size()),
                    &files);
    else
        files.add() = text_dup(path);
    if (S_ISDIR(st.st_mode)) { /* (a case may be a directory: abi) */
        const char *last = strrchr(path, '/');
        nodes->add() = text_dup(last + 1);
    }
    for (char *file : files) {
        const char *base = strrchr(file, '/');
        if (base)
            base++;
        else
            base = file;
        char *stem = text_dup(base);
        nodes->add() =
            text_dup(stem); /* (some suites name a case by its file name) */
        char *dot = strrchr(stem, '.');
        if (dot)
            *dot = 0;
        nodes->add() = stem;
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
        "selecting and running\n"
        "  -k EXPRESSION       pytest's: words, and, or, not, parentheses; a "
        "word is "
        "a case-insensitive substring of the id\n"
        "  -m EXPRESSION       the same over markers (`//% tags`)   "
        "--maxfail N   stop after N failures\n"
        "  -x                  stop at the first failure          --lf     "
        "only what failed last time\n"
        "  -j N, -n N          jobs                               -O L     the "
        "optimization level\n"
        "  -v, -q              a line per case / fewer lines      "
        "--progress=dots|none\n"
        "  --collect-only, --co  list a suite's cases, run nothing (one "
        "SUITE)\n"
        "  --vflags F  --program auto|inprocess|process  --compiler "
        "auto|inprocess|process\n"
        "  --junit FILE  --record DIR  --bless  --keep  --isolate  --timeout "
        "MS  -d OUTDIR\n"
        "\n"
        "  --set KEY=VALUE     a registered option (below)\n"
        "\n"
        "tools\n"
        "  --check NAME|all    the source checks             --gen NAME "
        "[--check]   the generators\n"
        "  --snapshot NAME     record clang's answers        --msvc-run "
        "emit|judge  the MSVC job\n"
        "  --show ID  --rerun ID  --report ID  --prune        the run archive\n"
        "  --run NAME  --list-runs                            named runs\n"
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

char **vector_make(int capacity)
{
    return static_cast<char **>(
        calloc(static_cast<size_t>(capacity) + 2, sizeof(char *)));
}

} // namespace

char **cli_translate(int argc, char **argv, int *new_argc, int *exit_code)
{
    *exit_code = 0;
    if (argc > 1 && !strcmp(argv[1], "--internal")) {
        /* a part of vtest started by vtest: the vector without the marker */
        char **result = vector_make(argc);
        result[0] = argv[0];
        for (int i = 2; i < argc; i++)
            result[i - 1] = argv[i];
        *new_argc = argc - 1;
        return result;
    }
    if (argc > 1 &&
        (!strcmp(argv[1], "--run") || !strcmp(argv[1], "--list-runs"))) {
        *new_argc = argc;
        return argv;
    }
    int registered = 0;
    for (const Suite *s = suite_first(); s; s = s->next)
        registered++;
    /* every suite named or selected by a path is `--only NAME` in the vector of `all` */
    char **result = vector_make(3 * argc + 2 * (argc + registered) + 16);
    char **suites = vector_make(argc + registered);
    char **rest = vector_make(2 * argc); /* (--verify-each is two entries) */
    int suite_count = 0, rest_count = 0;
    Array<char *> nodes; /* PATH, PATH::ID and SUITE::ID: pytest node ids */
    bool collect_only = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) {
            usage_print(stdout);
            *new_argc = 0;
            return nullptr;
        }
        for (const Tool &tool : tools) {
            if (suite_count ||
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
            if (rest_count || collect_only) {
                fprintf(stderr,
                        "vtest: options before %s are not used by it: put "
                        "them after it (vtest --help)\n",
                        a);
                *exit_code = 4;
                return nullptr;
            }
            result[0] = argv[0];
            result[1] = const_cast<char *>(tool.part);
            int n = 2;
            for (int k = i + 1; k < argc;
                 k++) /* the rest of the line is the tool's */
                result[n++] = argv[k];
            *new_argc = n;
            return result;
        }
        if (!strcmp(a, "--collect-only") || !strcmp(a, "--co")) {
            collect_only = true;
        } else if (!strcmp(a, "--verify-each")) {
            /* the checks policy: VIR's verifier and the allocation check around every pass (CI's `checks` job) */
            rest[rest_count++] = const_cast<char *>("--vflags");
            rest[rest_count++] = const_cast<char *>("-fvir-verify -fvir-check");
        } else if (!strcmp(a, "--lf")) {
            rest[rest_count++] = const_cast<char *>("--failed");
        } else if (!strcmp(a, "-n") && i + 1 < argc) {
            rest[rest_count++] = const_cast<char *>("-j");
            rest[rest_count++] = argv[++i];
        } else if (a[0] == '-') {
            rest[rest_count++] = argv[i];
            if (takes_value(a) && i + 1 < argc)
                rest[rest_count++] = argv[++i];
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
                int matched = paths_select(path, suites, &suite_count);
                Array<char *> found;
                path_nodes(
                    path,
                    &found); /* (a missing test input is refused here, also for PATH::ID) */
                if (colons)
                    nodes.add() = text_dup(colons + 2);
                else
                    for (char *node : found)
                        nodes.add() = node;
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
                nodes.add() = text_dup(a);
            suites[suite_count] = argv[i];
            suites[suite_count][length] =
                0; /* (the argument is ours: SUITE::TEXT is cut at the colons) */
            suite_count++;
        }
    }
    result[0] = argv[0];
    int n = 1;
    if (collect_only && suite_count != 1) {
        fprintf(stderr, "vtest: --collect-only lists one SUITE\n");
        *exit_code = 4;
        return nullptr;
    }
    /* (a directory of test inputs names thousands of cases) */
    result = static_cast<char **>(
        realloc(result, (static_cast<size_t>(2 * (suite_count + nodes.n) +
                                             rest_count + 32 + n) *
                         sizeof(char *))));
    if (suite_count == 0) {
        result[n++] = const_cast<char *>("all");
    } else if (suite_count == 1) {
        result[n++] = const_cast<char *>("suite");
        if (collect_only)
            result[n - 1] = const_cast<char *>("collect");
        result[n++] = suites[0];
    } else {
        result[n++] = const_cast<char *>("all");
        for (int i = 0; i < suite_count; i++) {
            result[n++] = const_cast<char *>("--only");
            result[n++] = suites[i];
        }
    }
    for (const char *node : nodes) {
        result[n++] = const_cast<char *>("--node");
        result[n++] = const_cast<char *>(node);
    }
    for (int i = 0; i < rest_count; i++)
        result[n++] = rest[i];
    *new_argc = n;
    return result;
}

} // namespace vtest_suite
