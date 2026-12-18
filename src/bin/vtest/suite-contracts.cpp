/*
 * The contracts suite: what vcc must say or do for wide integers and the language modes, judged on its
 * own output (doc/PLAN-tests.md T7; the programs themselves run in the bitint suite).  Per target:
 *   bitint-constexpr:T  constexpr constraints, wide vector and switch rejections, the supported casts
 *   bitint-replay:T     wide values survive a snapshot and the declaration cache's replay: the assembly of a
 *                       batch of translation units is the one of a process per unit
 *   extint-modes:T      _ExtInt's deprecation warning in each language mode
 *   c90-modes:T         digraph paste, stdin and -D bodies, and mixed-mode batch jobs with a shared header
 * v++ is the one next to vtest, run as a process where the case needs stdin, --batch or the environment.
 */
#include "check.h"
#include "collector.h"
#include "port/fd.h"
#include "port/tree.h"
#include "regex.h"
#include <array>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>
#include "port/process.h"

namespace vtest_suite
{

namespace
{

/* the fixture: the checkout and the v++ beside this vtest */
struct ContractsContext {
    char *root = nullptr;
    char *vxx = nullptr;
};

Host suite_host;
FixtureRef<ContractsContext> workspace;

const char *workspace_up(FixtureFrame &, ContractsContext &c)
{
    c.root = text_dup(suite_host.source_root);
    std::array<char, PATH_MAX> self = {};
    ssize_t length = port::process_executable(self.data(), self.size());
    if (length > 0) {
        char *slash = strrchr(self.data(), '/');
        if (slash)
            *slash = 0;
    }
    c.vxx = text_format("%s/v++", self.data());
    return nullptr;
}

/* run a shell command: its status, its output (standard output, and standard error when with_error) */
int command_run(const char *command, bool with_error, char **output)
{
    char *quiet = text_format(" 2>%s", port::NULL_DEVICE);
    const char *redirect = quiet;
    if (with_error)
        redirect = " 2>&1";
    char *full = text_format("%s%s", command, redirect);
    free(quiet);
    FILE *p = popen(full, "r");
    free(full);
    size_t capacity = 4096, length = 0;
    char *text = static_cast<char *>(malloc(capacity));
    if (!p) {
        text[0] = 0;
        *output = text;
        return -1;
    }
    for (size_t got = 0;
         (got = fread(text + length, 1, capacity - length - 1, p)) > 0;) {
        length += got;
        if (capacity - length < 2) {
            capacity *= 2;
            text = static_cast<char *>(realloc(text, capacity));
        }
    }
    text[length] = 0;
    int status = pclose(p);
    *output = text;
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return 128 + WTERMSIG(status);
}

bool pattern_found(const char *text, const char *pattern)
{
    const char *why = nullptr;
    Regex *r = regex_compile(pattern, &why);
    return r && regex_search(r, text, strlen(text));
}

/* the line numbers of `FILE:L:C: error:` in diagnostics, as "2,3,5" */
char *error_lines(const char *diagnostics, const char *file, const char *error)
{
    char *list = text_dup("");
    char *pattern = text_format("%s:", file);
    for (const char *at = diagnostics; (at = strstr(at, pattern));
         at += strlen(pattern)) {
        char *end = nullptr;
        long line = strtol(at + strlen(pattern), &end, 10);
        if (!end || *end != ':')
            continue;
        long column = strtol(end + 1, &end, 10);
        (void)column;
        if (strncmp(end, ": ", 2) || strncmp(end + 2, error, strlen(error)))
            continue;
        const char *separator = "";
        if (list[0])
            separator = ",";
        char *next = text_format("%s%s%ld", list, separator, line);
        free(list);
        list = next;
    }
    free(pattern);
    return list;
}

int count_of(const char *text, const char *needle)
{
    int count = 0;
    for (const char *at = text; (at = strstr(at, needle)); at += strlen(needle))
        count++;
    return count;
}

char *make_directory(const char *root, const char *prefix)
{
    std::array<char, PATH_MAX> directory = {};
    snprintf(directory.data(), directory.size(), "%s/build/%s-XXXXXX", root,
             prefix);
    char *made = mkdtemp(directory.data());
    if (!made) {
        char *build = text_format("%s/build", root);
        mkdir(build, 0777);
        free(build);
        made = mkdtemp(directory.data());
    }
    if (!made)
        return nullptr;
    return text_dup(made);
}

void directory_remove(const char *directory)
{
    if (!port::tree_remove(directory))
        fprintf(stderr, "cannot remove %s\n", directory);
}

char *judge_constexpr(ContractsContext *c, const char *target)
{
    char *dir = text_format("%s/src/test/bitint", c->root);
    char *output = nullptr;
    char *command =
        text_format("%s --target=%s -std=c23 -fsyntax-only %s/constant-valid.c",
                    c->vxx, target, dir);
    if (command_run(command, true, &output))
        return text_format("constant-valid.c: %s", output);
    free(command);
    command = text_format(
        "%s --target=%s -std=c23 -fsyntax-only %s/constant-reject.c", c->vxx,
        target, dir);
    int status = command_run(command, true, &output);
    char *lines = error_lines(output, "constant-reject.c", "error:");
    if (!status || strcmp(lines, "2,3,5,6,8"))
        return text_format("constexpr constraint mismatch (lines %s): %s",
                           lines, output);
    free(command);
    command =
        text_format("%s --target=%s -std=c23 -fsyntax-only %s/vector-reject.c",
                    c->vxx, target, dir);
    status = command_run(command, true, &output);
    lines = error_lines(
        output, "vector-reject.c",
        "error: vector integer elements wider than 128 bits are not supported");
    if (!status || strcmp(lines, "2,3,4,5") ||
        count_of(output, ": error:") != 4)
        return text_format("wide vector rejection mismatch: %s", output);
    free(command);
    command =
        text_format("%s --target=%s -std=c23 -S %s/switch-large-reject.c -o %s",
                    c->vxx, target, dir, port::NULL_DEVICE);
    status = command_run(command, true, &output);
    if (!status ||
        count_of(output, "wide integer constant is not representable in this "
                         "128-bit constant-expression context") != 4)
        return text_format("unsupported contract mismatch: %s", output);
    free(command);
    for (const char *name : {"runtime-to-float.c", "runtime-from-float.c"}) {
        command = text_format("%s --target=%s -std=c23 -S %s/%s -o %s", c->vxx,
                              target, dir, name, port::NULL_DEVICE);
        if (command_run(command, true, &output))
            return text_format("%s: %s", name, output);
        free(command);
    }
    return nullptr;
}

char *judge_replay(ContractsContext *c, const char *target)
{
    char *directory = make_directory(c->root, "vtest-replay");
    if (!directory)
        return text_dup("cannot make a temporary directory");
    char *header = text_format("%s/common.h", directory);
    FILE *f = fopen(header, "wb");
    if (!f)
        return text_dup("cannot write common.h");
    for (int i = 0; i < 180; i++)
        fprintf(f,
                "constexpr unsigned _BitInt(310) item%d=((unsigned "
                "_BitInt(310))1<<200)+%d;\nstatic_assert((item%d>>200)==1);\n",
                i, i, i);
    fputs(
        "static inline float wide_fp(unsigned _BitInt(310) x) { return x; }\n"
        "static inline unsigned _BitInt(310) wide_int(double x) { return x; }\n"
        "static inline double wide_constant(void) { return (unsigned "
        "_BitInt(310))1 << 200; }\n",
        f);
    fclose(f);
    char *jobs_path = text_format("%s/jobs", directory);
    FILE *jobs = fopen(jobs_path, "wb");
    char *problem = nullptr;
    for (int i = 0; i < 8 && !problem; i++) {
        char *source = text_format("%s/tu%d.c", directory, i);
        f = fopen(source, "wb");
        fprintf(f,
                "#include \"common.h\"\nunsigned _BitInt(310) "
                "result%d=item179;\nfloat fp%d(unsigned _BitInt(310) x) { "
                "return wide_fp(x); }\n"
                "unsigned _BitInt(310) ip%d(double x) { return wide_int(x); "
                "}\ndouble cp%d(void) { return wide_constant(); }\n",
                i, i, i, i);
        fclose(f);
        char *assembly = text_format("%s/%d.s", directory, i);
        char *command = text_format("%s --target=%s -std=c23 -S %s -o %s",
                                    c->vxx, target, source, assembly);
        char *output = nullptr;
        if (command_run(command, true, &output))
            problem = text_format("tu%d: %s", i, output);
        free(command);
        if (!port::file_copy(assembly,
                             text_format("%s/%d.reference", directory, i)))
            problem = text_dup("cannot copy");
        fprintf(jobs, "-\x1f--target=%s\x1f-std=c23\x1f-S\x1f%s\x1f-o\x1f%s\n",
                target, source, assembly);
    }
    fclose(jobs);
    for (int mode = 0; mode < 2 && !problem; mode++) {
        bool replay = mode != 0;
        const char *needle = "decl cache: [1-9][0-9]* restores";
        const char *name = "snapshot";
        if (mode) {
            needle = "drcheck: [1-9][0-9]* regions compared, 0 mismatches";
            name = "replay";
        }
        const std::array<const char *, 4> names = {
            "VCC_DR", "VCC_NODC", "VCC_DRCHECK", "VCC_DR_GAIN"};
        /* (a variable prefix is not cmd's syntax: the child inherits them) */
        for (const char *variable : names) {
            if (!replay)
                unsetenv(variable);
            else if (!strcmp(variable, "VCC_DR_GAIN"))
                setenv(variable, "0", 1);
            else
                setenv(variable, "1", 1);
        }
        char *command = text_format("%s --batch %s -j 1 -C %s", c->vxx,
                                    jobs_path, directory);
        char *output = nullptr;
        if (command_run(command, true, &output))
            problem = text_format("%s: batch failed: %s", name, output);
        else if (!pattern_found(output, needle))
            problem = text_format("%s: no `%s` in %s", name, needle, output);
        for (int i = 0; i < 8 && !problem; i++) {
            if (!port::file_equal(text_format("%s/%d.s", directory, i),
                                  text_format("%s/%d.reference", directory, i)))
                problem = text_format(
                    "%s: tu%d differs from its per-process assembly", name, i);
        }
    }
    directory_remove(directory);
    return problem;
}

char *judge_extint(ContractsContext *c, const char *target)
{
    char *file = text_format("%s/src/test/extint/mode.c", c->root);
    struct Mode {
        const char *flags;
        bool quiet, fails;
    };
    static constexpr std::array<Mode, 5> modes = {
        {{.flags = "-std=c89", .quiet = false, .fails = false},
         {.flags = "-std=c11 -pedantic", .quiet = false, .fails = false},
         {.flags = "-std=c23 -pedantic-errors", .quiet = false, .fails = false},
         {.flags = "-std=c11 -Wno-deprecated-type",
          .quiet = true,
          .fails = false},
         {.flags = "-std=gnu17 -Werror=deprecated-type",
          .quiet = false,
          .fails = true}}};
    for (const Mode &m : modes) {
        char *command = text_format("%s --target=%s %s -fsyntax-only %s",
                                    c->vxx, target, m.flags, file);
        char *output = nullptr;
        int status = command_run(command, true, &output);
        if ((status != 0) != m.fails)
            return text_format("%s: exit %d: %s", m.flags, status, output);
        bool warned = strstr(output, "deprecated-type") != nullptr;
        if (warned == m.quiet)
            return text_format("%s: deprecated-type diagnostic is %s: %s",
                               m.flags, "wrong", output);
    }
    return nullptr;
}

char *judge_c90(ContractsContext *c, const char *target)
{
    struct Mode {
        const char *standard, *key;
        int digraphs, c99;
    };
    static constexpr std::array<Mode, 7> modes = {
        {{.standard = "c89", .key = "c89", .digraphs = 0, .c99 = 0},
         {.standard = "c90", .key = "c90", .digraphs = 0, .c99 = 0},
         {.standard = "iso9899:1990",
          .key = "iso9899_1990",
          .digraphs = 0,
          .c99 = 0},
         {.standard = "iso9899:199409",
          .key = "iso9899_199409",
          .digraphs = 1,
          .c99 = 0},
         {.standard = "gnu89", .key = "gnu89", .digraphs = 1, .c99 = 0},
         {.standard = "gnu90", .key = "gnu90", .digraphs = 1, .c99 = 0},
         {.standard = "c99", .key = "c99", .digraphs = 1, .c99 = 1}}};
    char *fixture = text_format("%s/src/test/c90", c->root);
    char *directory = make_directory(c->root, "vtest-c90");
    if (!directory)
        return text_dup("cannot make a temporary directory");
    char *stdin_path = text_format("%s/stdin.c", directory);
    FILE *f = fopen(stdin_path, "wb");
    fputs("#include \"modes.h\"\nTEXT(CMD(1,2))\n", f);
    fclose(f);
    char *jobs_path = text_format("%s/jobs", directory);
    char *problem = nullptr;
    for (const Mode &m : modes) {
        if (problem)
            break;
        char *flags = text_format(
            "--target=%s -std=%s -pedantic-errors -DDIGRAPHS=%d -DC99=%d",
            target, m.standard, m.digraphs, m.c99);
        char *output = nullptr;
        /* token pasting must use the language mode's token boundaries */
        char *command =
            text_format("%s %s -E -P %s/paste.c", c->vxx, flags, fixture);
        int status = command_run(command, false, &output);
        if ((status == 0) != (m.digraphs != 0))
            problem = text_format("%s: paste.c exit %d, digraphs %d",
                                  m.standard, status, m.digraphs);
        free(command);
        /* stdin and command-line macro bodies obey the same mode as files */
        if (!problem) {
            command = text_format(
                "%s %s -E -P -x c - -I %s \"-DCMD(x,y)=x %%:%%: y\" < %s",
                c->vxx, flags, fixture, stdin_path);
            status = command_run(command, true, &output);
            const char *want = "\"1 %:%: 2\"";
            if (m.digraphs)
                want = "\"12\"";
            if (status || !strstr(output, want))
                problem =
                    text_format("%s: stdin/-D digraph mismatch (want %s): %s",
                                m.standard, want, output);
            free(command);
        }
        if (!problem) {
            char *reference = text_format("%s/%s.s", directory, m.key);
            command = text_format("%s %s -S %s/modes.c -o %s", c->vxx, flags,
                                  fixture, reference);
            if (command_run(command, true, &output))
                problem = text_format("%s: modes.c: %s", m.standard, output);
            free(command);
        }
        free(flags);
    }
    /* the jobs of different modes interleaved in one process, over one cached header */
    if (!problem) {
        /* each job line needs its own flags: rewrite the file with them */
        FILE *out = fopen(jobs_path, "wb");
        for (int turn = 0; turn < 3; turn++)
            for (const Mode &m : modes)
                fprintf(out,
                        "-\x1f--target=%s\x1f-std=%s\x1f-pedantic-errors\x1f-"
                        "DDIGRAPHS=%d\x1f-DC99=%d\x1f-S\x1f%s/"
                        "modes.c\x1f-o\x1f%s/batch-%d-%s.s\n",
                        target, m.standard, m.digraphs, m.c99, fixture,
                        directory, turn, m.key);
        fclose(out);
        char *command =
            text_format("%s --batch %s -j 4 -C %s", c->vxx, jobs_path, fixture);
        char *output = nullptr;
        if (command_run(command, true, &output))
            problem = text_format("batch: %s", output);
        for (int turn = 0; turn < 3 && !problem; turn++)
            for (const Mode &m : modes) {
                if (!port::file_equal(text_format("%s/%s.s", directory, m.key),
                                      text_format("%s/batch-%d-%s.s", directory,
                                                  turn, m.key)))
                    problem =
                        text_format("mixed-mode cache mismatch: %s turn %d",
                                    m.standard, turn);
            }
    }
    directory_remove(directory);
    return problem;
}

char *judge_contract(void *, const Instance &instance)
{
    ContractsContext *c = &instance.get(workspace);
    const char *name = instance.test;
    const char *target = instance.value("target");
    if (!strcmp(name, "bitint-constexpr"))
        return judge_constexpr(c, target);
    if (!strcmp(name, "bitint-replay"))
        return judge_replay(c, target);
    if (!strcmp(name, "extint-modes"))
        return judge_extint(c, target);
    return judge_c90(c, target);
}

int run_contracts(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<ContractsContext, workspace_up>(
        "workspace", FixtureSuite);
    for (const char *family :
         {"bitint-constexpr", "bitint-replay", "extint-modes", "c90-modes"})
        collector.test(family)
            .parametrize("target", {"x86_64-linux-gnu", "aarch64-linux-gnu"})
            .uses({workspace});
    return collector_run("contracts", collector, judge_contract, nullptr, o,
                         true);
}

Suite contracts_suite = {
    .name = "contracts",
    .covers = "src/bin/vtest src/test/bitint src/test/c90 src/test/extint",
    .about = "wide-integer constraints, declaration "
             "replay, _ExtInt and C90 mode contracts",
    .run = run_contracts};
SuiteRegistration contracts_registration(&contracts_suite);

} // namespace

} // namespace vtest_suite
