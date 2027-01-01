/* vtest --tests: the test list's runner (test-list.h), in place of ctest. */
#include "test-list.h"
#include "cores.h"
#include "regex.h"
#include "suite.h"
#include "port/clock.h"
#include "port/fd.h"
#include "port/process.h"
#include "port/task.h"
#include "port/tree.h"
#include "common/hash-table.h"
#include <host/posix.h>
#include <algorithm>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* CTest's default when a test names no TIMEOUT */
constexpr double default_timeout = 1500;

enum class State { Waiting, Running, Done };
enum class Outcome { None, Passed, Failed, Skipped, Disabled, NotRun };

struct Test {
    char *name = nullptr;
    common::vector<char *> command;
    char *directory = nullptr;
    char *temporary = nullptr; /* its TMPDIR, removed when it ends */
    common::vector<char *> labels, environment, pass, skip_patterns, setups,
        required, locks, depends;
    double timeout = default_timeout;
    int skip_code = -1;
    bool will_fail = false, disabled = false, selected = false;
    int processors = 1;
    double cost = 0;
    /* the run */
    State state = State::Waiting;
    Outcome outcome = Outcome::None;
    const char *why = ""; /* a failure's reason beside the output */
    port::ChildProcess child;
    double started = 0, seconds = 0;
    char *log = nullptr;
    common::vector<Core> cores; /* those it holds while it runs */
};

/* stands for the directory of the run's cores in a command: a test that names it is a suite, which takes a core for
   each of its cases (cores.h), and not one for itself */
constexpr const char *cores_word = "@cores@";

/* a preset: a selection by labels (the CTest presets these replaced: most inherited vcc's exclusions) */
struct Preset {
    const char *name;
    const char *include; /* null: every label */
    const char *exclude; /* null: none */
};
constexpr const char *vcc_exclude = "^(arm64|generic|asan|tsan|musl|macos|msvc|"
                                    "gcc|packages|nightly|"
                                    "nightly-wasm)$";
constexpr std::array<Preset, 20> presets = {{
    {.name = "vcc", .include = nullptr, .exclude = vcc_exclude},
    {.name = "windows",
     .include = nullptr,
     .exclude = "^(asan|tsan|musl|macos|msvc|nightly|nightly-wasm)$"},
    {.name = "x86", .include = "x86", .exclude = vcc_exclude},
    {.name = "vtest", .include = "vtest", .exclude = vcc_exclude},
    {.name = "vir", .include = "vir", .exclude = vcc_exclude},
    {.name = "fast", .include = "fast", .exclude = vcc_exclude},
    {.name = "checks", .include = "^checks$", .exclude = vcc_exclude},
    {.name = "passes", .include = "^passes$", .exclude = vcc_exclude},
    {.name = "wasm", .include = "^wasm$", .exclude = nullptr},
    {.name = "arm64", .include = "^arm64$", .exclude = nullptr},
    {.name = "generic", .include = "^generic$", .exclude = nullptr},
    {.name = "musl", .include = "^musl$", .exclude = nullptr},
    {.name = "msvc", .include = "^msvc$", .exclude = nullptr},
    {.name = "macos", .include = "^macos$", .exclude = nullptr},
    {.name = "asan", .include = "^asan$", .exclude = nullptr},
    {.name = "tsan", .include = "^tsan$", .exclude = nullptr},
    {.name = "packages", .include = "^packages$", .exclude = nullptr},
    {.name = "gcc", .include = "^gcc$", .exclude = nullptr},
    {.name = "nightly", .include = "^nightly$", .exclude = nullptr},
    {.name = "nightly-wasm", .include = "^nightly-wasm$", .exclude = nullptr},
}};

struct Filters {
    common::vector<const char *> labels, labels_out, names, names_out;
    const char *preset = "vcc";
};

/* a CMake regular expression in regex.h's syntax: CMake's `.` matches a newline too */
char *pattern_from_cmake(const char *p)
{
    common::vector<char> out;
    while (*p) {
        if (*p == '\\' && p[1]) {
            out.push_back(*p++);
            out.push_back(*p++);
            continue;
        }
        if (*p == '[') {
            out.push_back(*p++);
            if (*p == '^')
                out.push_back(*p++);
            if (*p == ']')
                out.push_back(*p++);
            while (*p && *p != ']')
                out.push_back(*p++);
            continue;
        }
        if (*p == '.') {
            for (const char *s = "(?:.|\\n)"; *s; s++)
                out.push_back(*s);
            p++;
            continue;
        }
        out.push_back(*p++);
    }
    out.push_back(0);
    return out.data();
}

Regex *pattern_compile(const char *pattern, const char *what)
{
    const char *why = nullptr;
    Regex *r = regex_compile(pattern_from_cmake(pattern), &why);
    if (!r) {
        fprintf(stderr, "vtest: %s %s: %s\n", what, pattern, why);
        exit(4);
    }
    return r;
}

bool text_matches(const char *pattern, const char *text, const char *what)
{
    return regex_search(pattern_compile(pattern, what), text, strlen(text));
}

/* the first of the test's labels that the pattern matches; null: none */
const char *label_matching(const Test &t, const char *pattern)
{
    for (const char *label : t.labels)
        if (text_matches(pattern, label, "label pattern"))
            return label;
    return nullptr;
}

/* a value's \\, \n and \t (test-list.cmake) */
char *unescape(const char *s, size_t n)
{
    char *out = static_cast<char *>(malloc(n + 1));
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '\\' && i + 1 < n) {
            i++;
            c = s[i];
            if (c == 'n')
                c = '\n';
            else if (c == 't')
                c = '\t';
        }
        out[k++] = c;
    }
    out[k] = 0;
    return out;
}

double number(const char *s)
{
    return strtod(s, nullptr);
}

bool truth(const char *s)
{
    return !strcmp(s, "1") || !strcmp(s, "ON") || !strcmp(s, "TRUE") ||
           !strcmp(s, "YES") || !strcmp(s, "Y") || !strcmp(s, "on") ||
           !strcmp(s, "true");
}

void property_set(Test *t, const char *key, char *value)
{
    if (!strcmp(key, "command"))
        t->command.push_back(value);
    else if (!strcmp(key, "WORKING_DIRECTORY"))
        t->directory = value;
    else if (!strcmp(key, "LABELS"))
        t->labels.push_back(value);
    else if (!strcmp(key, "ENVIRONMENT"))
        t->environment.push_back(value);
    else if (!strcmp(key, "PASS_REGULAR_EXPRESSION"))
        t->pass.push_back(value);
    else if (!strcmp(key, "SKIP_REGULAR_EXPRESSION"))
        t->skip_patterns.push_back(value);
    else if (!strcmp(key, "FIXTURES_SETUP"))
        t->setups.push_back(value);
    else if (!strcmp(key, "FIXTURES_REQUIRED"))
        t->required.push_back(value);
    else if (!strcmp(key, "RESOURCE_LOCK"))
        t->locks.push_back(value);
    else if (!strcmp(key, "DEPENDS"))
        t->depends.push_back(value);
    else if (!strcmp(key, "TIMEOUT"))
        t->timeout = number(value);
    else if (!strcmp(key, "SKIP_RETURN_CODE"))
        t->skip_code = atoi(value);
    else if (!strcmp(key, "WILL_FAIL"))
        t->will_fail = truth(value);
    else if (!strcmp(key, "DISABLED"))
        t->disabled = truth(value);
    else if (!strcmp(key, "PROCESSORS"))
        t->processors = atoi(value);
    else if (!strcmp(key, "COST"))
        t->cost = number(value);
    else {
        fprintf(stderr, "vtest: the test list has a property %s\n", key);
        exit(4);
    }
}

bool list_read(const char *path, common::vector<Test> *tests)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return false;
    Test *t = nullptr;
    for (char *line = text; line < text + length;) {
        char *end = strchr(line, '\n');
        if (!end)
            end = text + length;
        char *next = end + 1;
        if (end > line && end[-1] == '\r') /* (CMake writes CRLF on Windows) */
            end--;
        char *tab = static_cast<char *>(
            memchr(line, '\t', static_cast<size_t>(end - line)));
        if (*line != '#' && tab) {
            *tab = 0;
            char *value = unescape(tab + 1, static_cast<size_t>(end - tab - 1));
            if (!strcmp(line, "test")) {
                t = &tests->emplace_back();
                t->name = value;
            } else if (t)
                property_set(t, line, value);
        }
        line = next;
    }
    return true;
}

Test *test_named(common::vector<Test> &tests, const char *name)
{
    for (Test &t : tests)
        if (!strcmp(t.name, name))
            return &t;
    return nullptr;
}

/* the word in the list; null: it is not there */
const char *find_word(const common::vector<char *> &list, const char *word)
{
    for (const char *w : list)
        if (!strcmp(w, word))
            return w;
    return nullptr;
}

const Preset &preset_named(const char *name)
{
    for (const Preset &p : presets)
        if (!strcmp(p.name, name))
            return p;
    fprintf(stderr, "vtest: no preset %s; the presets:", name);
    for (const Preset &p : presets)
        fprintf(stderr, " %s", p.name);
    fputc('\n', stderr);
    exit(4);
}

void select_tests(common::vector<Test> &tests, const Filters &f)
{
    const Preset *preset = &preset_named(f.preset);
    for (Test &t : tests) {
        bool in = true;
        if (preset->include && !label_matching(t, preset->include))
            in = false;
        if (preset->exclude && label_matching(t, preset->exclude))
            in = false;
        for (const char *p : f.labels)
            if (!label_matching(t, p))
                in = false;
        for (const char *p : f.labels_out)
            if (label_matching(t, p))
                in = false;
        for (const char *p : f.names)
            if (!text_matches(p, t.name, "-R"))
                in = false;
        for (const char *p : f.names_out)
            if (text_matches(p, t.name, "-E"))
                in = false;
        t.selected = in;
    }
    /* a selected test brings the setups of the fixtures it requires, as CTest does */
    for (bool grew = true; grew;) {
        grew = false;
        for (Test &t : tests) {
            if (!t.selected)
                continue;
            for (const char *fixture : t.required)
                for (Test &s : tests)
                    if (!s.selected && find_word(s.setups, fixture)) {
                        s.selected = true;
                        grew = true;
                    }
        }
    }
}

/* every selected setup of a fixture this test requires, and every selected test it DEPENDS on, has run */
enum class Readiness { Wait, Ready, Blocked };
Readiness readiness(common::vector<Test> &tests, const Test &t)
{
    for (const char *fixture : t.required)
        for (const Test &s : tests) {
            if (!s.selected || !find_word(s.setups, fixture))
                continue;
            if (s.state != State::Done)
                return Readiness::Wait;
            if (s.outcome != Outcome::Passed)
                return Readiness::Blocked;
        }
    for (const char *name : t.depends) {
        const Test *d = test_named(tests, name);
        if (d && d->selected && d->state != State::Done)
            return Readiness::Wait;
    }
    return Readiness::Ready;
}

/* a running test that holds one of this test's locks; null: none */
const Test *lock_holder(common::vector<Test> &tests, const Test &t)
{
    for (const Test &r : tests)
        if (r.state == State::Running)
            for (const char *lock : t.locks)
                if (find_word(r.locks, lock))
                    return &r;
    return nullptr;
}

bool is_suite(const Test &t)
{
    for (const char *argument : t.command)
        if (strstr(argument, cores_word))
            return true;
    return false;
}

int suites_running(const common::vector<Test> &tests)
{
    int count = 0;
    for (const Test &t : tests)
        if (t.state == State::Running && is_suite(t))
            count++;
    return count;
}

/* an argument with the cores' directory in the place of cores_word */
char *argument_with_cores(const char *argument, const char *cores)
{
    char *text = text_dup(argument);
    while (char *at = strstr(text, cores_word)) {
        char *next = text_format("%.*s%s%s", static_cast<int>(at - text), text,
                                 cores, at + strlen(cores_word));
        free(text);
        text = next;
    }
    return text;
}

void cores_give_back(Test *t)
{
    for (Core &core : t->cores)
        core_release(&core);
    t->cores.clear();
}

/* the cores the test needs to start, which it then holds: as many as it has PROCESSORS.  A suite holds none, but one
   has to be free, or it would only wait. */
bool cores_take(Test *t, int jobs)
{
    if (is_suite(*t)) {
        Core core;
        const bool is_free = core_try_take(&core);
        core_release(&core);
        return is_free;
    }
    const int wanted = std::clamp(t->processors, 1, jobs);
    while (std::ssize(t->cores) < wanted) {
        Core core;
        if (!core_try_take(&core)) {
            cores_give_back(t);
            return false;
        }
        t->cores.push_back(core);
    }
    return true;
}

const char *null_device()
{
#ifdef _WIN32
    return "NUL";
#else
    return "/dev/null";
#endif
}

/* NAME=VALUE in this process's environment while the child starts; the old values come back after */
struct Saved {
    char *name = nullptr;
    char *value = nullptr; /* null: it was not set */
};

/* why the last process_start failed */
const char *start_error()
{
#ifdef _WIN32
    return text_format("Windows error %lu", GetLastError());
#else
    return strerror(errno);
#endif
}

/* the program to start: on Windows `DIR/v++` is DIR/v++.exe, as CTest found it */
const char *program_path(const char *command)
{
#ifdef _WIN32
    const char *exe = text_format("%s.exe", command);
    int fd = port::file_open_read(exe);
    if (fd >= 0) {
        port::file_close(fd);
        return exe;
    }
#endif
    return command;
}

/* The files below the directories the tests run in, by path.  A run that ends with more of them wrote
   where the sources are.  (Hidden ones are an editor's or git's; tests may write to build/, and
   work/ holds what they fetch.) */
struct SourceFiles {
    common::vector<char *> paths;
    common::Owned<common::unordered_set<common::StringKey>> known;
};

bool is_directory(const char *path)
{
    port::FileStat st = {};
    return !port::path_stat_link(path, &st) &&
           port::mode_is_directory(st.st_mode);
}

void source_files_read(const char *directory, SourceFiles *files)
{
    port::DirList names(directory);
    while (const char *name = names.next()) {
        if (name[0] == '.' || !strcmp(name, "build") || !strcmp(name, "work") ||
            !strcmp(name, "__pycache__"))
            continue;
        char *path = text_format("%s/%s", directory, name);
        const common::StringKey key =
            common::string_key(path, static_cast<uint32_t>(strlen(path)));
        if (files->known.contains(key)) {
            free(path);
            continue;
        }
        files->known.insert(key);
        files->paths.push_back(path);
        if (is_directory(path))
            source_files_read(path, files);
    }
}

/* the directories the selected tests run in, once each */
common::vector<const char *> run_directories(const common::vector<Test> &tests)
{
    common::vector<const char *> directories;
    for (const Test &t : tests) {
        if (!t.selected)
            continue;
        const char *directory = t.directory;
        if (!directory)
            directory = ".";
        bool known = false;
        for (const char *d : directories)
            known = known || !strcmp(d, directory);
        if (!known)
            directories.push_back(directory);
    }
    return directories;
}

/* the files the run added, each named: how many */
int leftovers_report(const common::vector<const char *> &directories,
                     const SourceFiles &before)
{
    SourceFiles after;
    int count = 0;
    for (const char *directory : directories)
        source_files_read(directory, &after);
    for (const char *path : after.paths) {
        if (before.known.contains(
                common::string_key(path, static_cast<uint32_t>(strlen(path)))))
            continue;
        count++;
        printf("left behind: %s\n", path);
    }
    return count;
}

/* the test's temporary directory, for whatever it does not remove itself (it may be killed) */
void temporary_remove(Test &t)
{
    if (t.temporary && !port::tree_remove(t.temporary))
        fprintf(stderr, "vtest: cannot remove %s\n", t.temporary);
}

bool start(Test &t, const char *log_dir, const char *temporary_dir)
{
    common::vector<Saved> saved;
    common::vector<const char *> environment;
    t.temporary = text_format("%s/%s", temporary_dir, t.name);
    if (port::tree_make(t.temporary))
        for (const char *name : {"TMPDIR", "TMP", "TEMP"})
            environment.push_back(text_format("%s=%s", name, t.temporary));
    environment.push_back("PYTHONDONTWRITEBYTECODE=1"); /* (no __pycache__) */
    for (const char *entry : t.environment) /* (last: the test's own win) */
        environment.push_back(entry);
    for (const char *entry : environment) {
        const char *eq = strchr(entry, '=');
        if (!eq)
            continue;
        Saved &s = saved.emplace_back();
        s.name = text_format("%.*s", static_cast<int>(eq - entry), entry);
        const char *old = getenv(s.name);
        if (old)
            s.value = text_dup(old);
        setenv(s.name, eq + 1, 1);
    }
    t.log = text_format("%s/%s.log", log_dir, t.name);
    int out = port::file_create(t.log);
    int in = port::file_open_read(null_device());
    /* argv[0] is the program as started, as CTest gave it: a program that
       starts itself again (process-test, vtest's workers) uses it */
    const char *program = program_path(t.command[0]);
    common::vector<char *> argv;
    for (const char *a : t.command)
        argv.push_back(argument_with_cores(a, cores_directory()));
    argv[0] = const_cast<char *>(program);
    argv.push_back(nullptr);
    bool ok = false;
    if (out < 0)
        t.why = text_format("cannot create %s: %s", t.log, strerror(errno));
    else if (!port::process_start(program, argv.data(), &t.child, t.directory,
                                  in, out, out))
        t.why = text_format("could not start %s (%s)", program, start_error());
    else
        ok = true;
    port::file_close(out);
    port::file_close(in);
    for (size_t i = saved.size();
         i-- > 0;) { /* (a name set twice: the first is the old) */
        const Saved &s = saved[i];
        if (s.value)
            setenv(s.name, s.value, 1);
        else
            unsetenv(s.name);
    }
    t.started = port::wall_seconds();
    return ok;
}

void judge(Test &t, const port::ChildExit &how, bool timed_out)
{
    size_t length = 0;
    char *output = file_text(t.log, &length);
    if (!output)
        output = text_dup("");
    t.seconds = port::wall_seconds() - t.started;
    t.state = State::Done;
    if (timed_out) {
        t.outcome = Outcome::Failed;
        t.why = text_format("timed out after %g s", t.timeout);
        return;
    }
    if (how.signal) {
        t.outcome = Outcome::Failed;
        t.why = text_format("ended by signal %d", how.signal);
        return;
    }
    if (t.skip_code >= 0 && how.code == t.skip_code) {
        t.outcome = Outcome::Skipped;
        return;
    }
    for (const char *p : t.skip_patterns)
        if (text_matches(p, output, "SKIP_REGULAR_EXPRESSION")) {
            t.outcome = Outcome::Skipped;
            return;
        }
    bool passed = how.code == 0;
    if (!t.pass.empty()) {
        passed = false;
        for (const char *p : t.pass)
            if (text_matches(p, output, "PASS_REGULAR_EXPRESSION"))
                passed = true;
        if (!passed)
            t.why = "no PASS_REGULAR_EXPRESSION matched the output";
    } else if (!passed)
        t.why = text_format("exit status %d", how.code);
    if (t.will_fail) {
        passed = !passed;
        if (!passed)
            t.why = "WILL_FAIL, and it passed";
    }
    t.outcome = Outcome::Failed;
    if (passed)
        t.outcome = Outcome::Passed;
}

const char *outcome_name(Outcome o)
{
    switch (o) {
    case Outcome::Passed:
        return "Passed";
    case Outcome::Failed:
        return "***Failed";
    case Outcome::Skipped:
        return "Skipped";
    case Outcome::Disabled:
        return "Disabled";
    case Outcome::NotRun:
        return "***Not run";
    case Outcome::None:
        break;
    }
    return "";
}

void report(const Test &t, int done, int total, bool verbose)
{
    printf("%4d/%-4d %-50s %s %.2f s", done, total, t.name,
           outcome_name(t.outcome), t.seconds);
    if (t.outcome == Outcome::Failed || t.outcome == Outcome::NotRun)
        printf(" (%s)", t.why);
    putchar('\n');
    bool show = verbose || t.outcome == Outcome::Failed;
    if (show && t.log) {
        size_t length = 0;
        char *output = file_text(t.log, &length);
        if (output && length) {
            fwrite(output, 1, length, stdout);
            if (output[length - 1] != '\n')
                putchar('\n');
        }
    }
    fflush(stdout);
}

int usage(FILE *out, int code)
{
    fputs("usage: vtest --tests [--preset NAME] [-L RE] [-LE RE] [-R RE] "
          "[-E RE] [-j N] [-N] [-V] [--list FILE] [--out DIR]\n"
          "  the tests of src/tests.cmake (vtest-tests.list beside vtest); "
          "--preset vcc by default\n"
          "  -L/-LE: a label matches / none does; -R/-E: the name matches / "
          "does not; each may repeat\n"
          "  -j N: the cores the tests and the suites' cases share (default: "
          "all)\n"
          "  -N: list the selection; -V: every test's output (a failure's "
          "always); --out: where the logs go\n"
          "  presets:",
          out);
    for (const Preset &p : presets)
        fprintf(out, " %s", p.name);
    fputc('\n', out);
    return code;
}

} // namespace

int test_list_main(int argc, char **argv)
{
    Filters f;
    const char *list = nullptr;
    const char *out_dir =
        nullptr;  /* the tests' logs; null: vtest-tests-out beside the list */
    int jobs = 0; /* 0: every core */
    bool list_only = false, verbose = false;
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        const char *operand = nullptr;
        if (i + 1 < argc)
            operand = argv[i + 1];
        bool takes = true;
        if (!strcmp(a, "--preset") && operand)
            f.preset = operand;
        else if (!strcmp(a, "-L") && operand)
            f.labels.push_back(operand);
        else if (!strcmp(a, "-LE") && operand)
            f.labels_out.push_back(operand);
        else if (!strcmp(a, "-R") && operand)
            f.names.push_back(operand);
        else if (!strcmp(a, "-E") && operand)
            f.names_out.push_back(operand);
        else if (!strcmp(a, "-j") && operand)
            jobs = atoi(operand);
        else if (!strcmp(a, "--list") && operand)
            list = operand;
        else if (!strcmp(a, "--out") && operand)
            out_dir = operand;
        else {
            takes = false;
            if (!strcmp(a, "-N"))
                list_only = true;
            else if (!strcmp(a, "-V"))
                verbose = true;
            else if (!strcmp(a, "-h") || !strcmp(a, "--help"))
                return usage(stdout, 0);
            else {
                fprintf(stderr, "vtest --tests: %s?\n", a);
                return usage(stderr, 4);
            }
        }
        if (takes)
            i++;
    }
    if (jobs < 1)
        jobs = port::task_cpus_probe().granted;
    std::array<char, 4096> self = {};
    if (!list) {
        if (port::process_executable(self.data(), self.size()) <= 0) {
            fputs("vtest: where am I? (--list FILE)\n", stderr);
            return 4;
        }
        char *slash = strrchr(self.data(), '/');
        if (slash)
            *slash = 0;
        list = text_format("%s/vtest-tests.list", self.data());
    }
    common::vector<Test> tests;
    if (!list_read(list, &tests)) {
        fprintf(stderr,
                "vtest: no test list %s (it is written by configuring: cmake "
                "--preset vcc)\n",
                list);
        return 4;
    }
    select_tests(tests, f);
    int total = 0;
    for (const Test &t : tests)
        if (t.selected)
            total++;
    if (list_only) {
        for (const Test &t : tests)
            if (t.selected) {
                printf("%s", t.name);
                if (t.disabled)
                    printf(" (disabled)");
                putchar('\n');
            }
        printf("%d tests\n", total);
        return 0;
    }
    if (!total) { /* (a selection of nothing is a mistake in it, not a pass) */
        fprintf(stderr, "vtest: no test selected (%s)\n", f.preset);
        return 8;
    }
    char *log_dir = nullptr;
    if (out_dir)
        log_dir = text_dup(out_dir);
    else {
        log_dir = text_dup(list);
        char *slash = strrchr(log_dir, '/');
        if (slash)
            *slash = 0;
        log_dir = text_format("%s/vtest-tests-out", log_dir);
    }
    port::tree_make(log_dir);
    /* absolute: a test may run elsewhere.  What a killed run left goes first. */
    std::array<char, 4096> here = {};
    if (log_dir[0] != '/' && !strchr(log_dir, ':') &&
        getcwd(here.data(), here.size()))
        log_dir = text_format("%s/%s", here.data(), log_dir);
    const char *temporary_dir = text_format("%s/tmp", log_dir);
    port::tree_remove(temporary_dir);
    const common::vector<const char *> directories = run_directories(tests);
    SourceFiles before;
    for (const char *directory : directories)
        source_files_read(directory, &before);

    const char *cores = text_format("%s/cores", log_dir);
    if (!cores_make(cores, jobs)) {
        fprintf(stderr, "vtest: cannot make %s\n", cores);
        return 4;
    }
    cores_use(cores);
    /* a suite reads its cases before it takes cores for them: the next one starts when cores are still free after that */
    constexpr double suite_start_seconds = 0.2;
    double suite_started = 0;
    /* more of them at once would only take cores from the costlier ones, which started first */
    const int most_suites = 2 * jobs;

    int done = 0, running = 0;
    while (done < total) {
        /* start what is ready, costliest first, while cores are free */
        for (bool started = true; started;) {
            started = false;
            common::vector<Test *> ready;
            for (Test &t : tests) {
                if (!t.selected || t.state != State::Waiting)
                    continue;
                if (t.disabled) {
                    t.state = State::Done;
                    t.outcome = Outcome::Disabled;
                    report(t, ++done, total, verbose);
                    continue;
                }
                Readiness r = readiness(tests, t);
                if (r == Readiness::Blocked) {
                    t.state = State::Done;
                    t.outcome = Outcome::NotRun;
                    t.why = "a fixture's setup failed";
                    report(t, ++done, total, verbose);
                    continue;
                }
                if (r == Readiness::Ready && !lock_holder(tests, t))
                    ready.push_back(&t);
            }
            std::sort(ready.begin(), ready.end(),
                      [](const Test *a, const Test *b) {
                          if (a->cost != b->cost)
                              return a->cost > b->cost;
                          return a < b; /* (the list's order) */
                      });
            for (Test *t : ready) {
                const bool is_wide = is_suite(*t);
                if (is_wide && (suites_running(tests) >= most_suites ||
                                port::wall_seconds() - suite_started <
                                    suite_start_seconds))
                    continue;
                if (!cores_take(t, jobs))
                    continue;
                started = true;
                if (!start(*t, log_dir, temporary_dir)) {
                    temporary_remove(*t);
                    cores_give_back(t);
                    t->state = State::Done;
                    t->outcome = Outcome::NotRun;
                    report(*t, ++done, total, verbose);
                    break;
                }
                if (is_wide)
                    suite_started = port::wall_seconds();
                t->state = State::Running;
                running++;
                break;
            }
        }
        if (!running) {
            if (done < total) /* (a DEPENDS cycle) */
                for (Test &t : tests)
                    if (t.selected && t.state == State::Waiting) {
                        t.state = State::Done;
                        t.outcome = Outcome::NotRun;
                        t.why = "waits on itself through DEPENDS";
                        report(t, ++done, total, verbose);
                    }
            break;
        }
        /* collect what ended; with nothing ended, wait a little on the first that runs */
        bool ended = false;
        Test *first = nullptr;
        for (Test &t : tests) {
            if (t.state != State::Running)
                continue;
            if (!first)
                first = &t;
            port::ChildExit how;
            bool timed_out = false;
            if (!port::process_wait(&t.child, 0, &how)) {
                if (port::wall_seconds() - t.started < t.timeout)
                    continue;
                port::process_kill(&t.child);
                timed_out = true;
            }
            judge(t, how, timed_out);
            temporary_remove(t);
            cores_give_back(&t);
            running--;
            ended = true;
            report(t, ++done, total, verbose);
        }
        if (!ended && first) {
            port::ChildExit how;
            if (port::process_wait(&first->child, 5, &how)) {
                judge(*first, how, false);
                temporary_remove(*first);
                cores_give_back(first);
                running--;
                report(*first, ++done, total, verbose);
            }
        }
    }

    port::tree_remove(temporary_dir);
    const int left = leftovers_report(directories, before);
    int failed = 0, passed = 0, skipped = 0;
    for (const Test &t : tests) {
        if (!t.selected)
            continue;
        if (t.outcome == Outcome::Failed || t.outcome == Outcome::NotRun)
            failed++;
        else if (t.outcome == Outcome::Passed)
            passed++;
        else
            skipped++;
    }
    printf("\n%d passed, %d failed, %d skipped or disabled, of %d tests (%s)\n",
           passed, failed, skipped, total, f.preset);
    if (failed) {
        printf("failed:\n");
        for (const Test &t : tests)
            if (t.selected &&
                (t.outcome == Outcome::Failed || t.outcome == Outcome::NotRun))
                printf("  %s (%s; log %s)\n", t.name, t.why,
                       choose_text(t.log != nullptr, t.log, "none"));
    }
    if (left)
        printf("%d files or directories left among the sources by the tests\n",
               left);
    if (failed || left)
        return 8;
    return 0;
}

} // namespace vtest_suite
