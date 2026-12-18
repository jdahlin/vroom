/*
 * vtest check lint: the style checks of .clang-tidy over src/, against a baseline
 * (doc/PLAN-cxx-style.md step C1; vtest check lint before it).
 *
 *   vtest check lint [-j N] [--bless] [--report] [--checks A,B] [PATH...]
 *
 * PATH is a directory or a .cpp file (the pre-commit hook passes the staged ones; a count below
 * the baseline is then expected and not reported).  Runs clang-tidy, through run-clang-tidy and
 * its own thread pool, with the checked-in .clang-tidy on every file of compile_commands.json
 * under PATH (default src/), headers under src/ included, and counts the unique findings per
 * check and file.  Fails when a count is above src/scripts/cxx-lint-baseline.json: new code meets the
 * style, old code is a ratchet.  A count below it is reported so that --bless lowers it in the
 * same commit as the fix.  --report prints the totals per check, largest first.
 */
#include <algorithm>
#include <limits.h>
#include <stdio.h>
#include <host/posix.h>
#include "port/sync.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct Entry {
    char *check = nullptr;
    char *path = nullptr;
    int n = 0;
};

bool entry_less(const Entry &a, const Entry &b)
{
    int c = strcmp(a.check, b.check);
    if (c)
        return c < 0;
    return strcmp(a.path, b.path) < 0;
}

bool string_less(char *a, char *b)
{
    return strcmp(a, b) < 0;
}

/* the whole standard output of a command */
char *capture(const char *command)
{
    FILE *p = popen(command, "r");
    if (!p)
        return nullptr;
    size_t n = 0, cap = 1 << 16;
    char *text = static_cast<char *>(malloc(cap));
    size_t got = 0;
    while ((got = fread(text + n, 1, cap - n - 1, p)) > 0) {
        n += got;
        if (cap - n < 2) {
            cap *= 2;
            text = static_cast<char *>(realloc(text, cap));
        }
    }
    text[n] = 0;
    pclose(p);
    return text;
}

/* a command's first output line, e.g. the path of a tool; null when empty */
char *first_line(const char *command)
{
    char *out = capture(command);
    if (!out)
        return nullptr;
    char *nl = strchr(out, '\n');
    if (nl)
        *nl = 0;
    if (!*out) {
        free(out);
        return nullptr;
    }
    return out;
}

char *tool(const char *name)
{
    char *command =
        vtest_suite::text_format("command -v %s-23 2>/dev/null", name);
    char *found = first_line(command);
    free(command);
    if (found)
        return found;
    command = vtest_suite::text_format("command -v %s 2>/dev/null", name);
    found = first_line(command);
    free(command);
    return found;
}

/* ---- the baseline: {"check": {"path": n, ...}, ...}, as Python's json.dump(indent=1) ---- */

struct JsonReader {
    const char *p;
    void space()
    {
        while (is_space(*p))
            p++;
    }
    char *string()
    {
        space();
        if (*p != '"')
            return nullptr;
        const char *start = ++p;
        while (*p && *p != '"')
            p++;
        char *s =
            static_cast<char *>(malloc(static_cast<size_t>(p - start) + 1));
        memcpy(s, start, static_cast<size_t>(p - start));
        s[p - start] = 0;
        if (*p)
            p++;
        return s;
    }
    bool accept(char c)
    {
        space();
        if (*p != c)
            return false;
        p++;
        return true;
    }
};

bool baseline_load(const Context &c, Array<Entry> *out)
{
    char *path = c.path("src/scripts/cxx-lint-baseline.json");
    size_t length = 0;
    char *text = vtest_suite::file_text(path, &length);
    free(path);
    if (!text)
        return false;
    JsonReader r{text};
    if (!r.accept('{'))
        return false;
    while (!r.accept('}')) {
        char *check = r.string();
        if (!check || !r.accept(':') || !r.accept('{'))
            return false;
        while (!r.accept('}')) {
            Entry &e = out->add();
            e.check = check;
            e.path = r.string();
            if (!e.path || !r.accept(':'))
                return false;
            r.space();
            e.n = atoi(r.p);
            while (*r.p == '-' || (*r.p >= '0' && *r.p <= '9'))
                r.p++;
            r.accept(',');
        }
        r.accept(',');
    }
    free(text);
    return true;
}

void baseline_save(const Context &c, Array<Entry> &entries)
{
    std::sort(entries.v, entries.v + entries.n, entry_less);
    char *path = c.path("src/scripts/cxx-lint-baseline.json");
    FILE *f = fopen(path, "w");
    free(path);
    if (!f)
        return;
    fputs("{", f);
    for (int i = 0; i < entries.n; i++) {
        bool first_of_check =
            i == 0 || strcmp(entries[i - 1].check, entries[i].check);
        bool last_of_check = i + 1 == entries.n ||
                             strcmp(entries[i + 1].check, entries[i].check);
        if (first_of_check) {
            if (i > 0)
                fputs(",", f);
            fprintf(f, "\n \"%s\": {", entries[i].check);
        } else {
            fputs(",", f);
        }
        fprintf(f, "\n  \"%s\": %d", entries[i].path, entries[i].n);
        if (last_of_check)
            fputs("\n }", f);
    }
    fputs("\n}\n", f);
    fclose(f);
}

int count_of(Array<Entry> &table, const char *check, const char *path)
{
    for (int i = 0; i < table.n; i++)
        if (!strcmp(table[i].check, check) && !strcmp(table[i].path, path))
            return table[i].n;
    return 0;
}

/* --checks A,B: a check name equals an entry or is its prefix up to a trailing * */
bool wanted_check(const char *list, const char *check)
{
    if (!list)
        return true;
    char *copy = vtest_suite::text_dup(list);
    bool found = false;
    for (char *rest = copy, *name = nullptr; (name = strsep(&rest, ","));) {
        size_t n = strlen(name);
        if (n && name[n - 1] == '*')
            found = found || !strncmp(check, name, n - 1);
        else
            found = found || !strcmp(check, name);
    }
    free(copy);
    return found;
}

char *quoted(const char *s)
{
    return vtest_suite::text_format("'%s'", s);
}

bool path_wanted(const char *file, Array<char *> &paths)
{
    for (int i = 0; i < paths.n; i++) {
        size_t n = strlen(paths[i]);
        while (n > 1 && paths[i][n - 1] == '/')
            n--;
        if (!strcmp(file, paths[i]) ||
            (!strncmp(file, paths[i], n) && file[n] == '/'))
            return true;
    }
    return false;
}

/* the "file" values of compile_commands.json */
void database_files(const char *text, Array<char *> *files)
{
    const char *p = text;
    while ((p = strstr(p, "\"file\"")) != nullptr) {
        p += 6;
        while (*p == ' ' || *p == ':')
            p++;
        if (*p != '"')
            continue;
        const char *start = ++p;
        while (*p && *p != '"')
            p++;
        char *s =
            static_cast<char *>(malloc(static_cast<size_t>(p - start) + 1));
        memcpy(s, start, static_cast<size_t>(p - start));
        s[p - start] = 0;
        files->add() = s;
    }
}

/* the first precompiled header of the database that is not built yet, or null: clang-tidy reads these
   (-Xclang -include-pch -Xclang FILE), and without them it fails every file of the module */
char *missing_pch(const char *text)
{
    const char *p = text;
    while ((p = strstr(p, "\"-include-pch\"")) != nullptr) {
        p += 14;
        for (int quoted_strings = 0; quoted_strings < 3; quoted_strings++) {
            p = strchr(p, '"');
            if (!p)
                return nullptr;
            const char *start = ++p;
            while (*p && *p != '"')
                p++;
            if (p - start > 4 && !memcmp(p - 4, ".pch", 4)) {
                char *path = vtest_suite::text_dup(start);
                path[p - start] = 0;
                if (access(path, R_OK))
                    return path;
                break;
            }
            p++;
        }
    }
    return nullptr;
}

/* FILE:LINE:COL: warning: ... [check,check]  -> checks and position */
bool warning_line(char *line, char **file, char **position, char **checks)
{
    while (*line == ' ' || *line == '\t')
        line++;
    char *marker = strstr(line, ": warning: ");
    if (!marker)
        return false;
    size_t n = strlen(line);
    while (n && (line[n - 1] == ' ' || line[n - 1] == '\r'))
        line[--n] = 0;
    if (!n || line[n - 1] != ']')
        return false;
    char *open = strrchr(line, '[');
    if (!open || open < marker)
        return false;
    line[n - 1] = 0;
    *checks = open + 1;
    /* FILE:LINE:COL before the marker */
    *marker = 0;
    char *col = strrchr(line, ':');
    if (!col)
        return false;
    *col = 0;
    char *row = strrchr(line, ':');
    if (!row)
        return false;
    *row = 0;
    *file = line;
    *position = vtest_suite::text_format("%s:%s", row + 1, col + 1);
    return true;
}

int run_lint(Context &c)
{
    char *root = realpath(c.root, nullptr);
    if (!root)
        return 2;
    char *src = vtest_suite::text_format("%s/src", root);
    const char *build_env = getenv("VCC_BUILD");
    char *build = vtest_suite::text_format("%s/build/linux/src", root);
    if (build_env)
        build = vtest_suite::text_dup(build_env);
    Array<char *> paths;
    for (int i = 0; i < c.files.n; i++) {
        char *absolute = realpath(c.files[i], nullptr);
        if (absolute)
            paths.add() = absolute;
    }
    if (!paths.n)
        paths.add() = src;
    char *database_path =
        vtest_suite::text_format("%s/compile_commands.json", build);
    size_t length = 0;
    char *database = vtest_suite::file_text(database_path, &length);
    if (!database) {
        c.print("cxx-lint: no %s: cmake --build --preset vcc --target "
                "compile-commands (in src/)",
                database_path);
        return 1;
    }
    if (char *pch = missing_pch(database)) {
        c.print("cxx-lint: %s is not built: cmake --build --preset vcc (in "
                "src/), the target compile-commands alone does not make "
                "the precompiled headers",
                pch);
        return 1;
    }
    Array<char *> all, files;
    database_files(database, &all);
    for (int i = 0; i < all.n; i++)
        if (ends_with(all[i], ".cpp") && path_wanted(all[i], paths))
            files.add() = all[i];
    Array<Entry> counts;
    if (files.n) {
        char *run = tool("run-clang-tidy");
        char *tidy = tool("clang-tidy");
        if (!run || !tidy) {
            c.print("cxx-lint: run-clang-tidy or clang-tidy not found");
            return 1;
        }
        /* clang-tidy with the custom checks on (run-clang-tidy cannot pass the flag) */
        char *wrapper_dir = vtest_suite::text_format("%s/build/cxx-lint", root);
        mkdir(wrapper_dir, 0777);
        char *wrapper = vtest_suite::text_format("%s/clang-tidy", wrapper_dir);
        FILE *w = fopen(wrapper, "w");
        if (!w)
            return 2;
        fprintf(w, "#!/bin/sh\nexec %s --experimental-custom-checks \"$@\"\n",
                tidy);
        fclose(w);
        chmod(wrapper, 0755);
        int jobs = c.jobs;
        if (jobs <= 0)
            jobs = static_cast<int>(port::online_cpus());
        char *q_build = quoted(build);
        char *q_wrapper = quoted(wrapper);
        char *config = vtest_suite::text_format("%s/.clang-tidy", root);
        char *q_config = quoted(config);
        char *command = vtest_suite::text_format(
            "cd '%s' && %s -p %s -j %d -quiet -clang-tidy-binary %s "
            "-header-filter '.*' -config-file %s -allow-no-checks",
            root, run, q_build, jobs, q_wrapper, q_config);
        if (c.checks) {
            char *list = vtest_suite::text_dup(c.checks);
            char *selected = vtest_suite::text_dup("-checks=-*");
            for (char *rest = list, *name = nullptr;
                 (name = strsep(&rest, ","));) {
                if (starts_with(name, "vcc-"))
                    continue;
                char *next = vtest_suite::text_format("%s,%s", selected, name);
                free(selected);
                selected = next;
            }
            command = vtest_suite::text_format("%s '%s'", command, selected);
        }
        for (int i = 0; i < files.n; i++) {
            char *q = quoted(files[i]);
            command = vtest_suite::text_format("%s %s", command, q);
            free(q);
        }
        command = vtest_suite::text_format("%s 2>&1", command);
        char *out = capture(command);
        if (!out)
            return 2;
        /* a header newer than the precompiled header (clang-format rewrote
           one after the build): clang-tidy fails every file and its
           leftover diagnostics are bogus counts */
        if (strstr(out, "has been modified since the precompiled header")) {
            c.print("cxx-lint: a header changed after the precompiled headers "
                    "were built: cmake --build --preset vcc (in src/), then "
                    "run again");
            return 1;
        }
        /* each finding once: check, file, line, column */
        Array<char *> seen;
        size_t src_length = strlen(src);
        for (char *rest = out, *line = nullptr; (line = strsep(&rest, "\n"));) {
            char *file = nullptr, *position = nullptr, *checks = nullptr;
            if (!warning_line(line, &file, &position, &checks))
                continue;
            char *joined = file;
            if (file[0] != '/')
                joined = vtest_suite::text_format("%s/%s", src, file);
            char *real = realpath(joined, nullptr);
            if (!real || strncmp(real, src, src_length) ||
                real[src_length] != '/')
                continue; /* a system or generated header */
            const char *relative = real + strlen(root) + 1;
            for (char *rest2 = checks, *check = nullptr;
                 (check = strsep(&rest2, ","));)
                seen.add() = vtest_suite::text_format("%s\t%s\t%s", check,
                                                      relative, position);
        }
        std::sort(seen.v, seen.v + seen.n, string_less);
        for (int i = 0; i < seen.n; i++) {
            if (i > 0 && !strcmp(seen[i], seen[i - 1]))
                continue;
            char *tab1 = strchr(seen[i], '\t');
            char *tab2 = strchr(tab1 + 1, '\t');
            char *check = vtest_suite::text_dup(seen[i]);
            check[tab1 - seen[i]] = 0;
            char *path = vtest_suite::text_dup(tab1 + 1);
            path[tab2 - tab1 - 1] = 0;
            if (counts.n && !strcmp(counts[counts.n - 1].check, check) &&
                !strcmp(counts[counts.n - 1].path, path)) {
                counts[counts.n - 1].n++;
            } else {
                Entry &e = counts.add();
                e.check = check;
                e.path = path;
                e.n = 1;
            }
        }
    }
    int total = 0;
    for (int i = 0; i < counts.n; i++)
        total += counts[i].n;
    if (c.report) {
        struct Total {
            int n = 0;
            const char *check = nullptr;
            int files = 0;
        };
        Array<Total> totals;
        for (int i = 0; i < counts.n; i++) {
            if (totals.n &&
                !strcmp(totals[totals.n - 1].check, counts[i].check)) {
                totals[totals.n - 1].n += counts[i].n;
                totals[totals.n - 1].files++;
            } else {
                Total &t = totals.add();
                t.n = counts[i].n;
                t.check = counts[i].check;
                t.files = 1;
            }
        }
        for (;;) { /* selection by (n, check) descending */
            int best = -1;
            for (int i = 0; i < totals.n; i++) {
                if (totals[i].n < 0)
                    continue;
                if (best < 0 || totals[i].n > totals[best].n ||
                    (totals[i].n == totals[best].n &&
                     strcmp(totals[i].check, totals[best].check) > 0))
                    best = i;
            }
            if (best < 0)
                break;
            c.print("%8d %s (%d files)", totals[best].n, totals[best].check,
                    totals[best].files);
            totals[best].n = -1;
        }
        c.print("%8d in all", total);
    }
    Array<Entry> base;
    baseline_load(c, &base);
    if (c.bless) {
        Array<Entry> out;
        if (c.checks) {
            for (int i = 0; i < base.n; i++)
                if (!wanted_check(c.checks, base[i].check))
                    out.add() = base[i];
        }
        for (int i = 0; i < counts.n; i++)
            out.add() = counts[i];
        baseline_save(c, out);
        c.print("cxx-lint: %s/src/scripts/cxx-lint-baseline.json written, %d "
                "findings",
                root, total);
        return 0;
    }
    int worse = 0, better = 0;
    for (int i = 0; i < counts.n; i++) {
        if (!wanted_check(c.checks, counts[i].check))
            continue;
        int was = count_of(base, counts[i].check, counts[i].path);
        if (counts[i].n > was) {
            c.print("%s: %s: %d (baseline %d)", counts[i].path, counts[i].check,
                    counts[i].n, was);
            worse++;
        }
    }
    for (int i = 0; i < base.n; i++)
        if (wanted_check(c.checks, base[i].check) &&
            count_of(counts, base[i].check, base[i].path) < base[i].n)
            better++;
    bool named_file = false;
    for (int i = 0; i < c.files.n; i++)
        named_file = named_file || ends_with(c.files[i], ".cpp");
    if (better && !named_file)
        c.print("cxx-lint: %d counts below the baseline: --bless lowers them",
                better);
    if (worse) {
        c.print("cxx-lint: %d counts above the baseline", worse);
        return 1;
    }
    c.print("cxx-lint: %d findings, none above the baseline", total);
    return 0;
}

Check lint = {
    .name = "lint",
    .about =
        "clang-tidy's style checks against src/scripts/cxx-lint-baseline.json",
    .run = run_lint,
    .in_all = false};
CheckRegistration lint_registration(&lint);

} // namespace

} // namespace vtest_check
