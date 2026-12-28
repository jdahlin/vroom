/*
 * vtest --check syntax-audit: what the type system does not tell about the C++ front end's syntax
 * views.
 *
 *   vtest --check syntax-audit [-j N] [--casts] [FILE...]
 *
 * clang-tidy's query-based custom checks (src/frontend/cplusplus/syntax-audit.clang-tidy) over
 * every file of the front end: an element's index() as a condition, and a child read by its
 * position or a node's raw elements in sema2's rules/.
 * And, without clang-tidy too, every reinterpret_cast and const_cast says why it is safe: a
 * comment starting with the cast's name ("reinterpret_cast: ...") on its line or the four above.
 * --casts runs only that.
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

constexpr const char *front = "src/frontend/cplusplus/";
constexpr const char *queries =
    "src/frontend/cplusplus/syntax-audit.clang-tidy";
constexpr int reach = 4;

struct Finding {
    char *path = nullptr;
    int line = 0;
    char *message = nullptr;
};

/* the comment above or on the line says "NAME: why" */
bool explained(const char *lines_start, const char *lines_end, const char *name)
{
    size_t n = strlen(name);
    for (const char *p = lines_start; p + 1 < lines_end; p++) {
        if (!((p[0] == '/' && p[1] == '*') || (p[0] == '/' && p[1] == '/')))
            continue;
        const char *q = skip_space(p + 2, lines_end);
        if (static_cast<size_t>(lines_end - q) > n + 2 && !memcmp(q, name, n) &&
            q[n] == ':' && q[n + 1] == ' ' && !is_space(q[n + 2]))
            return true;
    }
    return false;
}

int unexplained_casts(Context &c, const SourceFile &f)
{
    char *code = mask_code(f.text, f.size, ' ', 0, false);
    int found = 0;
    /* line starts of both texts */
    common::vector<size_t> starts;
    starts.push_back(0);
    for (size_t i = 0; i < f.size; i++)
        if (f.text[i] == '\n')
            starts.push_back(i + 1);
    for (int row = 0; row < std::ssize(starts); row++) {
        size_t from = starts[row];
        size_t to = f.size;
        if (row + 1 < std::ssize(starts))
            to = starts[row + 1] - 1;
        for (size_t i = from; i < to; i++) {
            if (i > from && is_word(code[i - 1]))
                continue;
            const char *name = nullptr;
            size_t n = 0;
            if (!strncmp(code + i, "reinterpret_cast", 16)) {
                name = "reinterpret_cast";
                n = 16;
            } else if (!strncmp(code + i, "const_cast", 10)) {
                name = "const_cast";
                n = 10;
            }
            if (!name)
                continue;
            size_t j = i + n;
            while (j < to && is_space(code[j]))
                j++;
            if (j >= to || code[j] != '<')
                continue;
            int first = std::max(row - reach, 0);
            if (!explained(f.text + starts[first], f.text + to, name)) {
                c.print("%s:%d: %s without a comment \"%s: why it is safe\"",
                        f.path, row + 1, name, name);
                found++;
            }
            i = j;
        }
    }
    free(code);
    return found;
}

struct Job {
    char *path = nullptr;
    common::vector<Finding> found;
};

struct Settings {
    char *tidy = nullptr;
    char *config = nullptr;
    const char *flags = nullptr;
    common::vector<Job> *jobs = nullptr;
};

Settings settings;

void audit(void *, size_t index)
{
    Job &job = (*settings.jobs)[static_cast<int>(index)];
    char *command = vtest_suite::text_format(
        "%s --experimental-custom-checks --quiet --config-file='%s' '%s' -- %s "
        "2>&1 || echo '%s:0:0: error: clang-tidy failed'",
        settings.tidy, settings.config, job.path, settings.flags, job.path);
    char *out = vtest_suite::command_output(command);
    free(command);
    if (!out)
        return;
    for (char *rest = out, *line = nullptr; (line = strsep(&rest, "\n"));) {
        char *w = strstr(line, ": warning: ");
        size_t skip = 11;
        if (!w) {
            w = strstr(line, ": error: ");
            skip = 9;
        }
        if (!w)
            continue;
        char *message = w + skip;
        *w = 0;
        char *col = strrchr(line, ':');
        if (!col)
            continue;
        *col = 0;
        char *row = strrchr(line, ':');
        if (!row)
            continue;
        *row = 0;
        Finding &f = job.found.emplace_back();
        f.path = vtest_suite::text_dup(line);
        f.line = atoi(row + 1);
        f.message = vtest_suite::text_dup(message);
    }
    free(out);
}

/* a plain clang-tidy can be an old one, without custom checks */
char *find_tidy()
{
    static constexpr std::array<const char *, 5> commands = {
        "command -v clang-tidy-23",
        "ls /usr/lib/llvm-23/bin/clang-tidy 2>/dev/null",
        "ls /opt/homebrew/opt/llvm@23/bin/clang-tidy 2>/dev/null",
        "command -v clang-tidy-22", "command -v clang-tidy"};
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

/* the module file of vir, which lowering imports, by the clang++ beside `tidy`: clang-tidy reads no other's */
char *vir_module(const char *root, const char *tidy, const char *flags)
{
    char *directory = realpath(tidy, nullptr);
    if (!directory)
        return nullptr;
    if (char *slash = strrchr(directory, '/'))
        *slash = 0;
    char *module = vtest_suite::text_format("%s/build/syntax-audit.pcm", root);
    unlink(module);
    char *command = vtest_suite::text_format(
        "'%s/clang++' %s '%s/src/vir/vir.cppm' --precompile -o '%s' 2>&1",
        directory, flags, root, module);
    /* (-x c++ is the sources': an interface unit has a language of its own) */
    if (char *language = strstr(command, "-x c++ "))
        memcpy(language, "       ", 7);
    free(vtest_suite::command_output(command));
    free(command);
    free(directory);
    if (access(module, 0) != 0)
        return nullptr;
    return module;
}

bool string_less(char *a, char *b)
{
    return strcmp(a, b) < 0;
}

int run_audit(Context &c)
{
    char *root = realpath(c.root, nullptr);
    bool casts_only = false;
    common::vector<char *> named;
    for (int i = 0; i < std::ssize(c.files); i++) {
        if (!strcmp(c.files[i], "--casts"))
            casts_only = true;
        else
            named.push_back(c.files[i]);
    }
    /* the casts: every .cpp, .h, .inc of the front end, or the named files */
    int cast_files = 0, unexplained = 0;
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        bool wanted = false;
        if (!named.empty()) {
            for (int k = 0; k < std::ssize(named); k++)
                wanted = wanted || !strcmp(named[k], f.path);
        } else {
            wanted = (starts_with(f.path, "src/frontend/cplusplus/") ||
                      starts_with(f.path, "src/include/frontend/cplusplus/")) &&
                     (ends_with(f.path, ".cpp") || ends_with(f.path, ".h") ||
                      ends_with(f.path, ".inc"));
        }
        if (!wanted)
            continue;
        cast_files++;
        unexplained += unexplained_casts(c, f);
    }
    c.print("cxx-syntax-audit: casts: %d files, %d finding(s)", cast_files,
            unexplained);
    if (casts_only)
        return verdict(unexplained > 0);
    settings.tidy = find_tidy();
    if (!settings.tidy) {
        c.print("cxx-syntax-audit: views skipped (no clang-tidy)");
        return verdict(unexplained > 0);
    }
    settings.config = vtest_suite::text_format("%s/%s", root, queries);
    if (access(settings.config, 0) != 0) {
        c.print("cxx-syntax-audit: no %s", queries);
        return verdict(true);
    }
    char *flags = vtest_suite::text_format(
        "-x c++ -std=gnu++23 -fno-exceptions -fno-rtti -D_GNU_SOURCE "
        "-I'%s/src/include' "
        "-I'%s/src/include/host-posix' '-DVCC_INCDIR=\"/x\"' -Wno-everything",
        root, root);
    static constexpr std::array<const char *, 2> generated = {
        "build/linux/src/generated/include", "build/src/generated/include"};
    for (const char *g : generated) {
        char *dir = vtest_suite::text_format("%s/%s", root, g);
        if (access(dir, 0) == 0)
            flags = vtest_suite::text_format("%s -I'%s'", flags, dir);
    }
    char *module = vir_module(root, settings.tidy, flags);
    if (!module) {
        c.print("cxx-syntax-audit: src/vir/vir.cppm did not compile");
        return verdict(true);
    }
    settings.flags =
        vtest_suite::text_format("%s -fmodule-file=vir='%s'", flags, module);
    /* the files: not the parser's infrastructure (its own .cpp files) */
    common::vector<char *> paths;
    if (!named.empty()) {
        for (int i = 0; i < std::ssize(named); i++)
            paths.push_back(named[i]);
    } else {
        for (int i = 0; i < std::ssize(c.tree); i++) {
            const char *p = c.tree[i].path;
            if (!starts_with(p, front) || !ends_with(p, ".cpp"))
                continue;
            const char *rel = p + strlen(front);
            if (starts_with(rel, "parser/") && !strchr(rel + 7, '/'))
                continue;
            paths.push_back(c.tree[i].path);
        }
        std::sort(paths.begin(), paths.end(), string_less);
    }
    common::vector<Job> jobs;
    for (int i = 0; i < std::ssize(paths); i++) {
        Job &j = jobs.emplace_back();
        j.path = vtest_suite::text_format("%s/%s", root, paths[i]);
        if (paths[i][0] == '/')
            j.path = vtest_suite::text_dup(paths[i]);
    }
    settings.jobs = &jobs;
    int width = c.jobs;
    if (width <= 0)
        width = static_cast<int>(port::online_cpus());
    port::task_budget_set(width);
    port::task_parallel_for(jobs.size(), width, audit, nullptr, 0);
    int bad = 0;
    size_t root_length = strlen(root);
    for (const Job &job : jobs) {
        for (const Finding &f : job.found) {
            const char *shown = f.path;
            if (!strncmp(shown, root, root_length) && shown[root_length] == '/')
                shown += root_length + 1;
            c.print("%s:%d: %s", shown, f.line, f.message);
            bad++;
        }
    }
    c.print("cxx-syntax-audit: %d files, %d finding(s)",
            static_cast<int>(paths.size()), bad);
    return verdict(bad + unexplained > 0);
}

Check syntax_audit = {.name = "syntax-audit",
                      .about = "the syntax views: positional reads, index() as "
                               "a condition, cast comments",
                      .run = run_audit,
                      .in_all = false};
CheckRegistration syntax_audit_registration(&syntax_audit);

} // namespace

} // namespace vtest_check
