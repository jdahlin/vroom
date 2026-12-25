/*
 * vtest --check syntax-audit: what the type system does not tell about the C++ front end's syntax
 * views (vtest --check syntax-audit before it).
 *
 *   vtest --check syntax-audit [-j N] [--casts] [--bless] [FILE...]
 *
 * clang-tidy's query-based custom checks (src/frontend/cplusplus/syntax-audit.clang-tidy) over
 * every file of the front end: an element's index() as a condition, a child read by its position
 * or a node's raw elements in sema2's rules/ (any), and a child read by its
 * position in the mangler (any) and in sema/ (held per file against
 * src/scripts/cxx-syntax-audit.baseline: a file may read fewer, never more; --bless rewrites it).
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
constexpr int reach = 4;
constexpr const char *positional = "a child read by its position";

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
        "2>&1",
        settings.tidy, settings.config, job.path, settings.flags);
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

char *find_tidy()
{
    static constexpr std::array<const char *, 4> commands = {
        "command -v clang-tidy", "command -v clang-tidy-23",
        "command -v clang-tidy-22", "ls /usr/lib/llvm-23/bin/clang-tidy"};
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

struct Held {
    char *file = nullptr; /* relative to the front end */
    int lines = 0;
};

bool held_less(const Held &a, const Held &b)
{
    return strcmp(a.file, b.file) < 0;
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
    settings.config = vtest_suite::text_format(
        "%s/src/frontend/cplusplus/syntax-audit.clang-tidy", root);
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
    settings.flags = flags;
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
    common::vector<Held> held;
    common::vector<char *> seen_lines; /* "file line": a line counts once */
    size_t root_length = strlen(root);
    size_t front_length = strlen(front);
    for (int i = 0; i < std::ssize(jobs); i++) {
        for (int k = 0; k < std::ssize(jobs[i].found); k++) {
            Finding &f = jobs[i].found[k];
            const char *shown = f.path;
            if (!strncmp(shown, root, root_length) && shown[root_length] == '/')
                shown += root_length + 1;
            const char *rel = nullptr;
            if (!strncmp(shown, front, front_length))
                rel = shown + front_length;
            if (rel && starts_with(rel, "sema/") &&
                strstr(f.message, positional)) {
                char *key = vtest_suite::text_format("%s %d", rel, f.line);
                bool dup = false;
                for (int m = 0; m < std::ssize(seen_lines) && !dup; m++)
                    dup = !strcmp(seen_lines[m], key);
                if (dup)
                    continue;
                seen_lines.push_back(key);
                bool have = false;
                for (int m = 0; m < std::ssize(held) && !have; m++) {
                    if (!strcmp(held[m].file, rel)) {
                        held[m].lines++;
                        have = true;
                    }
                }
                if (!have) {
                    Held &h = held.emplace_back();
                    h.file = vtest_suite::text_dup(rel);
                    h.lines = 1;
                }
            } else {
                c.print("%s:%d: %s", shown, f.line, f.message);
                bad++;
            }
        }
    }
    int total = 0;
    for (int i = 0; i < std::ssize(held); i++)
        total += held[i].lines;
    char *baseline_path = c.path("src/scripts/cxx-syntax-audit.baseline");
    if (c.bless) {
        std::sort(held.begin(), held.end(), held_less);
        FILE *out = fopen(baseline_path, "w");
        if (!out)
            return 2;
        fputs(
            "# sema/ files and their lines that read a syntax child by "
            "position\n"
            "# (vtest --check syntax-audit --bless); a file may go down, never "
            "up\n",
            out);
        for (int i = 0; i < std::ssize(held); i++)
            fprintf(out, "%d %s\n", held[i].lines, held[i].file);
        fclose(out);
        c.print("cxx-syntax-audit: baseline: %d files, %d lines",
                static_cast<int>(held.size()), total);
    } else {
        common::vector<char *> base;
        baseline_read(c, "cxx-syntax-audit", &base);
        int base_total = 0;
        common::vector<char *> checked;
        for (int i = 0; i < std::ssize(paths); i++)
            if (starts_with(paths[i], front))
                checked.push_back(paths[i] + strlen(front));
        std::sort(checked.begin(), checked.end(), string_less);
        for (int i = 0; i < std::ssize(checked); i++) {
            int now = 0, was = 0;
            for (int m = 0; m < std::ssize(held); m++)
                if (!strcmp(held[m].file, checked[i]))
                    now = held[m].lines;
            for (int m = 0; m < std::ssize(base); m++) {
                char *space = strchr(base[m], ' ');
                if (space && !strcmp(space + 1, checked[i]))
                    was = atoi(base[m]);
            }
            base_total += was;
            if (now > was) {
                c.print("src/frontend/cplusplus/%s: %d line(s) read a child by "
                        "position, "
                        "baseline %d: read it through the node's view "
                        "(syntax-views.inc)",
                        checked[i], now, was);
                bad++;
            } else if (now < was) {
                c.print("src/frontend/cplusplus/%s: %d positional line(s), "
                        "baseline %d: "
                        "--bless",
                        checked[i], now, was);
            }
        }
        c.print(
            "cxx-syntax-audit: sema/ positional reads: %d lines (baseline %d)",
            total, base_total);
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
