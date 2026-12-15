/*
 * vtest check lambda-escape: no lambda that captures by reference outlives its scope
 * (rule 15 of doc/RESEARCH-cxx-style.md; vtest check lambda-escape before it).
 *
 * clang's own warnings see a closure returned directly, not one a template keeps, so
 * clang-query matches on the instantiated types (src/frontend/cplusplus/lambda-escape.query)
 * over every file of the C++ front end: a member, a static, placement new, a cast to void * or
 * char *, or a return of a closure that captures by reference.  One clang-query per file, on
 * the task pool.
 *
 *   vtest check lambda-escape [-j N] [FILE...]
 *   vtest check lambda-escape-cases       src/test/cxx/lambda-escape/cases.cpp: each
 *                                         `// escapes: KIND` line is found, nothing else
 */
#include <algorithm>
#include <array>
#include <stdio.h>
#include <host/posix.h>
#include "port/sync.h"
#include "port/task.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct Found {
    char *path = nullptr;
    int line = 0;
    char *kind = nullptr;
};

bool found_less(const Found &a, const Found &b)
{
    int c = strcmp(a.path, b.path);
    if (c)
        return c < 0;
    if (a.line != b.line)
        return a.line < b.line;
    return strcmp(a.kind, b.kind) < 0;
}

bool found_equal(const Found &a, const Found &b)
{
    return !strcmp(a.path, b.path) && a.line == b.line &&
           !strcmp(a.kind, b.kind);
}

struct Job {
    char *path = nullptr;
    Array<Found> found;
    char *error = nullptr;
};

struct Settings {
    char *tool = nullptr;
    char *query = nullptr;
    const char *flags = nullptr;
    Array<Job> *jobs = nullptr;
};

Settings settings;

char *clang_query()
{
    static constexpr std::array<const char *, 4> commands = {
        "command -v clang-query", "command -v clang-query-23",
        "ls /usr/lib/llvm-23/bin/clang-query", "false"};
    for (const char *command : commands) {
        FILE *p = popen(command, "r");
        if (!p)
            continue;
        std::array<char, 512> buffer = {};
        char *got = fgets(buffer.data(), static_cast<int>(buffer.size()), p);
        pclose(p);
        if (got) {
            buffer[strcspn(buffer.data(), "\n")] = 0;
            return vtest_suite::text_dup(buffer.data());
        }
    }
    return nullptr;
}

/* `FILE:LINE:COL: note: "KIND" binds here` lines of the output */
void parse_binds(char *out, Array<Found> *found)
{
    for (char *rest = out, *line = nullptr; (line = strsep(&rest, "\n"));) {
        size_t n = strlen(line);
        static constexpr const char *tail = "\" binds here";
        static constexpr size_t tail_length = 12;
        if (n < tail_length || strcmp(line + n - tail_length, tail))
            continue;
        char *note = strstr(line, ": note: \"");
        if (!note)
            continue;
        char *kind = note + 9;
        line[n - tail_length] = 0;
        *note = 0;
        char *col = strrchr(line, ':');
        if (!col)
            continue;
        *col = 0;
        char *row = strrchr(line, ':');
        if (!row)
            continue;
        *row = 0;
        Found &f = found->add();
        char *real = realpath(line, nullptr);
        f.path = real;
        if (!real)
            f.path = vtest_suite::text_dup(line);
        f.line = atoi(row + 1);
        f.kind = vtest_suite::text_dup(kind);
    }
}

/* the errors of a clang-query run: lines of its standard error that say "error" */
char *error_lines(const char *text)
{
    char *copy = vtest_suite::text_dup(text);
    char *result = vtest_suite::text_dup("");
    int count = 0;
    for (char *rest = copy, *line = nullptr;
         (line = strsep(&rest, "\n")) && count < 5;) {
        if (!strcasestr(line, "error"))
            continue;
        char *next = vtest_suite::text_format("%s%s\n", result, line);
        free(result);
        result = next;
        count++;
    }
    free(copy);
    return result;
}

void query_file(Job &job, const char *flags)
{
    char *errors_path = vtest_suite::text_format("/tmp/vtest-lambda-%d-%p.err",
                                                 static_cast<int>(getpid()),
                                                 static_cast<void *>(&job));
    char *command =
        vtest_suite::text_format("%s -f '%s' '%s' -- %s 2>'%s'", settings.tool,
                                 settings.query, job.path, flags, errors_path);
    FILE *p = popen(command, "r");
    free(command);
    if (!p) {
        job.error = vtest_suite::text_dup("cannot run clang-query");
        return;
    }
    size_t n = 0, cap = 1 << 14;
    char *out = static_cast<char *>(malloc(cap));
    size_t got = 0;
    while ((got = fread(out + n, 1, cap - n - 1, p)) > 0) {
        n += got;
        if (cap - n < 2) {
            cap *= 2;
            out = static_cast<char *>(realloc(out, cap));
        }
    }
    out[n] = 0;
    int status = pclose(p);
    size_t length = 0;
    char *errors = vtest_suite::file_text(errors_path, &length);
    unlink(errors_path);
    free(errors_path);
    if (!errors)
        errors = vtest_suite::text_dup("");
    char *lines = error_lines(errors);
    if (status != 0 || *lines) {
        job.error = lines;
        if (!*lines)
            job.error = errors;
        free(out);
        return;
    }
    parse_binds(out, &job.found);
    free(lines);
    free(errors);
}

void run_job(void *, size_t index)
{
    query_file((*settings.jobs)[static_cast<int>(index)], settings.flags);
}

char *front_flags(Context &c, const char *root, const char *generated)
{
    (void)c;
    return vtest_suite::text_format(
        "-x c++ -std=gnu++23 -fno-exceptions -fno-rtti -D_GNU_SOURCE "
        "-I'%s/src/include' "
        "-I'%s/src/include/host-posix' '-DVCC_INCDIR=\"/x\"' -w -I'%s'",
        root, root, generated);
}

void collect_cpp(Context &c, const char *prefix, Array<char *> *paths)
{
    for (int i = 0; i < c.tree.n; i++)
        if (starts_with(c.tree[i].path, prefix) &&
            ends_with(c.tree[i].path, ".cpp"))
            paths->add() = c.tree[i].path;
}

int run_lambda_escape(Context &c)
{
    char *root = realpath(c.root, nullptr);
    settings.tool = clang_query();
    if (!settings.tool) {
        c.print("cxx-lambda-escape: FAIL (no clang-query)");
        return 1;
    }
    char *generated =
        vtest_suite::text_format("%s/build/linux/src/generated/include", root);
    if (access(generated, 0) != 0) {
        free(generated);
        generated =
            vtest_suite::text_format("%s/build/src/generated/include", root);
    }
    if (access(generated, 0) != 0) {
        c.print("cxx-lambda-escape: no generated headers (cmake --build "
                "--preset vcc)");
        return 1;
    }
    settings.query = vtest_suite::text_format(
        "%s/src/frontend/cplusplus/lambda-escape.query", root);
    settings.flags = front_flags(c, root, generated);
    Array<char *> paths;
    if (c.files.n) {
        for (int i = 0; i < c.files.n; i++)
            paths.add() = c.files[i];
    } else {
        collect_cpp(c, "src/frontend/cplusplus/", &paths);
    }
    Array<Job> jobs;
    for (int i = 0; i < paths.n; i++) {
        Job &j = jobs.add();
        char *absolute = vtest_suite::text_format("%s/%s", root, paths[i]);
        j.path = absolute;
        if (paths[i][0] == '/')
            j.path = vtest_suite::text_dup(paths[i]);
    }
    settings.jobs = &jobs;
    int width = c.jobs;
    if (width <= 0)
        width = static_cast<int>(port::online_cpus());
    port::task_budget_set(width);
    port::task_parallel_for(static_cast<size_t>(jobs.n), width, run_job,
                            nullptr, 0);
    Array<Found> all;
    int broken = 0;
    for (int i = 0; i < jobs.n; i++) {
        for (int k = 0; k < jobs[i].found.n; k++)
            all.add() = jobs[i].found[k];
        if (jobs[i].error) {
            broken++;
            c.print("%s: does not parse:\n%s", paths[i], jobs[i].error);
        }
    }
    std::sort(all.v, all.v + all.n, found_less);
    Found *end = std::unique(all.v, all.v + all.n, found_equal);
    all.n = static_cast<int>(end - all.v);
    size_t root_length = strlen(root);
    for (int i = 0; i < all.n; i++) {
        const char *shown = all[i].path;
        if (!strncmp(shown, root, root_length) && shown[root_length] == '/')
            shown += root_length + 1;
        c.print("%s:%d: a lambda that captures by reference escapes (%s)",
                shown, all[i].line, all[i].kind);
    }
    c.print("cxx-lambda-escape: %d files, %d finding(s)", jobs.n, all.n);
    return verdict(all.n > 0 || broken > 0);
}

int run_cases(Context &c)
{
    char *root = realpath(c.root, nullptr);
    settings.tool = clang_query();
    if (!settings.tool) {
        c.print("cxx-lambda-escape selftest: FAIL (no clang-query)");
        return 1;
    }
    settings.query = vtest_suite::text_format(
        "%s/src/frontend/cplusplus/lambda-escape.query", root);
    char *cases = vtest_suite::text_format(
        "%s/src/test/cxx/lambda-escape/cases.cpp", root);
    size_t length = 0;
    char *text = vtest_suite::file_text(cases, &length);
    if (!text)
        return 2;
    Array<Found> want;
    char *real = realpath(cases, nullptr);
    int number = 0;
    for (char *rest = text, *line = nullptr; (line = strsep(&rest, "\n"));) {
        number++;
        char *mark = strstr(line, "// escapes: ");
        if (!mark)
            continue;
        char *kind = mark + 12;
        bool word = *kind != 0;
        for (char *k = kind; *k; k++)
            word = word && is_word(*k);
        if (!word)
            continue;
        Found &f = want.add();
        f.path = real;
        f.line = number;
        f.kind = kind;
    }
    Job job;
    job.path = cases;
    query_file(job, "-x c++ -std=gnu++23 -nostdinc++ -w");
    if (job.error) {
        c.print("%s", job.error);
        return 1;
    }
    std::sort(want.v, want.v + want.n, found_less);
    std::sort(job.found.v, job.found.v + job.found.n, found_less);
    Found *end =
        std::unique(job.found.v, job.found.v + job.found.n, found_equal);
    job.found.n = static_cast<int>(end - job.found.v);
    int bad = 0;
    for (int i = 0; i < want.n; i++) {
        bool seen = false;
        for (int k = 0; k < job.found.n; k++)
            seen = seen || found_equal(want[i], job.found[k]);
        if (!seen) {
            c.print("cases.cpp:%d: missed: %s", want[i].line, want[i].kind);
            bad++;
        }
    }
    for (int k = 0; k < job.found.n; k++) {
        bool expected = false;
        for (int i = 0; i < want.n; i++)
            expected = expected || found_equal(want[i], job.found[k]);
        if (!expected) {
            c.print("cases.cpp:%d: not expected: %s", job.found[k].line,
                    job.found[k].kind);
            bad++;
        }
    }
    const char *state = "ok";
    if (bad)
        state = "FAIL";
    c.print("cxx-lambda-escape selftest: %d cases, %s", want.n, state);
    return verdict(bad > 0);
}

Check lambda_escape = {
    .name = "lambda-escape",
    .about = "no lambda that captures by reference escapes (clang-query)",
    .run = run_lambda_escape,
    .in_all = false};
CheckRegistration lambda_escape_registration(&lambda_escape);
Check lambda_cases = {
    .name = "lambda-escape-cases",
    .about = "clang-query's lambda-escape matchers against their cases",
    .run = run_cases,
    .in_all = false};
CheckRegistration lambda_cases_registration(&lambda_cases);

} // namespace

} // namespace vtest_check
