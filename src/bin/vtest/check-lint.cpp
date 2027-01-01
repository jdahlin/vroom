/*
 * vtest --check lint: the style checks of .clang-tidy over src/, against a baseline
 * (doc/STYLE.md; vtest --check lint before it).
 *
 *   vtest --check lint [-j N] [--bless] [--report] [--checks A,B] [PATH...]
 *
 * PATH is a directory or a .cpp file (the pre-commit hook passes the staged ones; a count below
 * the baseline is then expected and not reported).  Runs clang-tidy, through run-clang-tidy and
 * its own thread pool, with the checked-in .clang-tidy on every file of compile_commands.json
 * under PATH (default src/), headers under src/ included, and counts the unique findings per
 * check and file.  Fails when a count is above src/scripts/cxx-lint-baseline.json (on macOS also
 * cxx-lint-baseline-macos.json): new code meets the
 * style, old code is a ratchet.  A count below it is reported so that --bless lowers it in the
 * same commit as the fix.  --bless never raises a file's count (a moved file brings its own), and
 * keeps the rows of files it did not look at.  src/test, src/headers and src/runtime are not looked at.  --report prints the totals per check, largest first.
 */
#include <algorithm>
#include <string_view>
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

/* a command's first output line, e.g. the path of a tool; null when empty */
char *first_line(const char *command)
{
    char *out = vtest_suite::command_output(command);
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
    char *command = vtest_suite::text_format(
        "command -v %s-23 /opt/homebrew/opt/llvm@23/bin/%s 2>/dev/null", name,
        name);
    char *found = first_line(command);
    free(command);
    if (found)
        return found;
    command = vtest_suite::text_format("command -v %s 2>/dev/null", name);
    found = first_line(command);
    free(command);
    return found;
}

/* the clang-tidy in the directory of the clang++ that DATABASE's first command runs: another build of clang does not
   read its module files.  Null: there is none. */
char *tidy_of_compiler(const char *database)
{
    static constexpr std::string_view name = "/clang++";
    const char *at = strstr(database, name.data());
    if (!at)
        return nullptr;
    const char *from = at;
    while (from > database && !strchr(" \"\n", from[-1]))
        from--;
    at += name.size();
    at += strcspn(at, " \"\n"); /* (clang++-23) */
    char *compiler =
        vtest_suite::text_format("%.*s", static_cast<int>(at - from), from);
    char *real = realpath(compiler, nullptr);
    free(compiler);
    if (!real)
        return nullptr;
    *strrchr(real, '/') = 0;
    char *tidy = vtest_suite::text_format("%s/clang-tidy", real);
    free(real);
    if (access(tidy, X_OK) == 0)
        return tidy;
    free(tidy);
    return nullptr;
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

constexpr const char *baseline_name = "src/scripts/cxx-lint-baseline.json";
#ifdef __APPLE__
/* on macOS a count may be this one's instead: the NEON paths, Apple's va_list and uint64_t and what only a Mac
   compiles; only what is above baseline_name */
constexpr const char *macos_name = "src/scripts/cxx-lint-baseline-macos.json";
#endif

bool baseline_load(const Context &c, const char *name,
                   common::vector<Entry> *out)
{
    char *path = c.path(name);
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
            Entry &e = out->emplace_back();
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

void baseline_save(const Context &c, const char *name,
                   common::vector<Entry> &entries)
{
    std::sort(entries.begin(), entries.end(), entry_less);
    char *path = c.path(name);
    FILE *f = fopen(path, "w");
    free(path);
    if (!f)
        return;
    fputs("{", f);
    for (int i = 0; i < std::ssize(entries); i++) {
        bool first_of_check =
            i == 0 || strcmp(entries[i - 1].check, entries[i].check);
        bool last_of_check = i + 1 == std::ssize(entries) ||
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

int count_of(common::vector<Entry> &table, const char *check, const char *path)
{
    for (int i = 0; i < std::ssize(table); i++)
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

bool file_exists(const char *root, const char *relative)
{
    char *path = vtest_suite::text_format("%s/%s", root, relative);
    const bool exists = access(path, F_OK) == 0;
    free(path);
    return exists;
}

/* the findings of check in files that are gone: what a moved file may bring to its new name */
int moved_findings(const char *root, const common::vector<Entry> &base,
                   const char *check)
{
    int n = 0;
    for (const Entry &e : base)
        if (!strcmp(e.check, check) && !file_exists(root, e.path))
            n += e.n;
    return n;
}

/* whether this run counted all of the file's findings: a .cpp file that was compiled, a header
   when the whole tree was (some of its findings may need a file that was not named) */
bool is_measured(const char *root, const char *relative,
                 const common::vector<char *> &files, bool whole_tree)
{
    if (!ends_with(relative, ".cpp"))
        return whole_tree;
    char *path = vtest_suite::text_format("%s/%s", root, relative);
    bool found = false;
    for (const char *file : files)
        found = found || !strcmp(file, path);
    free(path);
    return found;
}

/* what the style does not hold for: test inputs, and the headers and runtime of compiled programs */
bool is_outside_style(const char *relative)
{
    return starts_with(relative, "src/test/") ||
           starts_with(relative, "src/headers/") ||
           starts_with(relative, "src/runtime/");
}

constexpr const char *run_failed = "cxx-lint: run-clang-tidy failed";

/* run-clang-tidy's name of the one file PATH: it takes regular expressions, and v++.cpp is none */
char *file_pattern(const char *path)
{
    size_t length = strlen(path);
    auto *out = static_cast<char *>(malloc(2 * length + 3));
    size_t n = 0;
    out[n++] = '^';
    for (const char *p = path; *p; p++) {
        if (strchr("+.()[]{}*?^$|\\", *p))
            out[n++] = '\\';
        out[n++] = *p;
    }
    out[n++] = '$';
    out[n] = 0;
    return out;
}

bool path_wanted(const char *file, common::vector<char *> &paths)
{
    for (int i = 0; i < std::ssize(paths); i++) {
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
void database_files(const char *text, common::vector<char *> *files)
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
        files->push_back(s);
    }
}

/* writes the commands from FROM to END without the module maps (" @X.modmap") that were never made: a target that was
   not built has none, and clang refuses a command that names it.  DIRECTORY is where the commands run. */
void commands_write(const char *from, const char *end, const char *directory,
                    FILE *f)
{
    while (from < end) {
        const char *at = static_cast<const char *>(
            memmem(from, static_cast<size_t>(end - from), " @", 2));
        if (!at)
            break;
        const size_t length = strcspn(at + 2, " \"");
        char *map = vtest_suite::text_format("%s/%.*s", directory,
                                             static_cast<int>(length), at + 2);
        const bool missing = ends_with(map, ".modmap") && access(map, F_OK);
        free(map);
        fwrite(from, 1, static_cast<size_t>(at - from), f);
        from = at + 2 + length;
        if (!missing)
            fwrite(at, 1, 2 + length, f);
    }
    if (from < end)
        fwrite(from, 1, static_cast<size_t>(end - from), f);
}

/* the "directory" of the database's commands: they all have CMake's own */
char *database_directory(const char *database)
{
    static constexpr std::string_view key = R"("directory": ")";
    const char *at = strstr(database, key.data());
    if (!at)
        return vtest_suite::text_dup(".");
    at += key.size();
    return vtest_suite::text_format("%.*s", static_cast<int>(strcspn(at, "\"")),
                                    at);
}

/* the source of the command that goes on at `command` ("-c FILE" ends it) is a module unit */
bool compiles_module_unit(const char *command)
{
    const size_t length = strcspn(command, "\n");
    static constexpr std::string_view option = " -c ";
    const auto *at = static_cast<const char *>(
        memmem(command, length, option.data(), option.size()));
    if (!at)
        return false;
    at += option.size();
    char *path = vtest_suite::text_format(
        "%.*s", static_cast<int>(strcspn(at, " \"")), at);
    size_t size = 0;
    char *source = vtest_suite::file_text(path, &size);
    free(path);
    bool found = false;
    for (const char *line = source; line && *line && !found;) {
        found = starts_with(line, "module;") || starts_with(line, "module ") ||
                starts_with(line, "export module ");
        line = strchr(line, '\n');
        if (line)
            line++;
    }
    free(source);
    return found;
}

/* the database DATABASE without its precompiled headers, as a file of DIRECTORY; the header each stands for is
   still included as text (-Xclang -include), but for a module unit, which takes none before it and includes what it
   uses.  clang-tidy refuses the .pch of another clang (Apple's), and one that
   came from another job of CI, whose files' dates are not those it was made from. */
bool database_without_pch(const char *database, const char *directory)
{
    char *path =
        vtest_suite::text_format("%s/compile_commands.json", directory);
    FILE *f = fopen(path, "w");
    free(path);
    if (!f)
        return false;
    static constexpr std::string_view option = "-Xclang -include-pch -Xclang ";
    const char *from = database;
    char *directory_of_commands = database_directory(database);
    while (const char *at = strstr(from, option.data())) {
        commands_write(from, at, directory_of_commands, f);
        from = at + option.size();
        from += strcspn(from, " \"");
        static constexpr std::string_view as_text =
            " -Xclang -include -Xclang ";
        if (starts_with(from, as_text.data()) && compiles_module_unit(from)) {
            from += as_text.size();
            from += strcspn(from, " \"");
        }
    }
    commands_write(from, from + strlen(from), directory_of_commands, f);
    free(directory_of_commands);
    return fclose(f) == 0;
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
#ifdef __APPLE__
    char *build = vtest_suite::text_format("%s/build/src", root);
#else
    char *build = vtest_suite::text_format("%s/build/linux/src", root);
#endif
    if (build_env)
        build = vtest_suite::text_dup(build_env);
    common::vector<char *> paths;
    for (int i = 0; i < std::ssize(c.files); i++) {
        char *absolute = realpath(c.files[i], nullptr);
        if (absolute)
            paths.push_back(absolute);
    }
    const bool whole_tree = paths.empty();
    if (whole_tree)
        paths.push_back(src);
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
    common::vector<char *> all, files;
    database_files(database, &all);
    for (int i = 0; i < std::ssize(all); i++)
        if (ends_with(all[i], ".cpp") && path_wanted(all[i], paths) &&
            !(starts_with(all[i], root) &&
              is_outside_style(all[i] + strlen(root) + 1)))
            files.push_back(all[i]);
    common::vector<Entry> counts;
    if (!files.empty()) {
        char *run = tool("run-clang-tidy");
        char *tidy = tidy_of_compiler(database);
        if (!tidy)
            tidy = tool("clang-tidy");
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
        if (!database_without_pch(database, wrapper_dir))
            return 2;
        char *q_build = quoted(wrapper_dir);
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
        for (int i = 0; i < std::ssize(files); i++) {
            char *q = quoted(file_pattern(files[i]));
            command = vtest_suite::text_format("%s %s", command, q);
            free(q);
        }
        char *errors = vtest_suite::text_format("%s/stderr", wrapper_dir);
        command = vtest_suite::text_format("%s 2>'%s' || echo '%s'", command,
                                           errors, run_failed);
        /* in a file: all the paths are longer than one argument of the shell may be (128 KB on Linux) */
        char *script = vtest_suite::text_format("%s/run.sh", wrapper_dir);
        FILE *s = fopen(script, "w");
        if (!s)
            return 2;
        fprintf(s, "%s\n", command);
        fclose(s);
        char *out = vtest_suite::command_output(
            vtest_suite::text_format("sh '%s'", script));
        if (!out) {
            c.print("cxx-lint: cannot run %s", script);
            return 1;
        }
        /* each finding once: check, file, line, column */
        common::vector<char *> seen;
        int broken = 0;
        size_t src_length = strlen(src);
        for (char *rest = out, *line = nullptr; (line = strsep(&rest, "\n"));) {
            if (!strcmp(line, run_failed))
                broken++;
            /* (a file that does not compile has not been checked) */
            if (strstr(line, "[clang-diagnostic-error]")) {
                c.print("%s", line);
                broken++;
            }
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
            if (is_outside_style(relative))
                continue;
            for (char *rest2 = checks, *check = nullptr;
                 (check = strsep(&rest2, ","));)
                seen.push_back(vtest_suite::text_format("%s\t%s\t%s", check,
                                                        relative, position));
        }
        if (broken) {
            c.print("cxx-lint: clang-tidy failed on the sources: %s", errors);
            return 1;
        }
        std::sort(seen.begin(), seen.end(), string_less);
        for (int i = 0; i < std::ssize(seen); i++) {
            if (i > 0 && !strcmp(seen[i], seen[i - 1]))
                continue;
            char *tab1 = strchr(seen[i], '\t');
            char *tab2 = strchr(tab1 + 1, '\t');
            char *check = vtest_suite::text_dup(seen[i]);
            check[tab1 - seen[i]] = 0;
            char *path = vtest_suite::text_dup(tab1 + 1);
            path[tab2 - tab1 - 1] = 0;
            if (!counts.empty() && !strcmp(counts.back().check, check) &&
                !strcmp(counts.back().path, path)) {
                counts.back().n++;
            } else {
                Entry &e = counts.emplace_back();
                e.check = check;
                e.path = path;
                e.n = 1;
            }
        }
    }
    int total = 0;
    for (int i = 0; i < std::ssize(counts); i++)
        total += counts[i].n;
    if (c.report) {
        struct Total {
            int n = 0;
            const char *check = nullptr;
            int files = 0;
        };
        common::vector<Total> totals;
        for (int i = 0; i < std::ssize(counts); i++) {
            if (!totals.empty() &&
                !strcmp(totals.back().check, counts[i].check)) {
                totals.back().n += counts[i].n;
                totals.back().files++;
            } else {
                Total &t = totals.emplace_back();
                t.n = counts[i].n;
                t.check = counts[i].check;
                t.files = 1;
            }
        }
        for (;;) { /* selection by (n, check) descending */
            int best = -1;
            for (int i = 0; i < std::ssize(totals); i++) {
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
    common::vector<Entry> base;
    baseline_load(c, baseline_name, &base);
#ifdef __APPLE__
    common::vector<Entry> macos;
    const char *own_name = macos_name;
    if (c.bless) {
        common::vector<Entry> above;
        for (const Entry &e : counts)
            if (e.n > count_of(base, e.check, e.path))
                above.push_back(e);
        counts = std::move(above);
        base.clear();
        baseline_load(c, macos_name, &base);
    } else {
        baseline_load(c, macos_name, &macos);
        for (const Entry &e : macos) {
            bool found = false;
            for (Entry &known : base) {
                if (strcmp(known.check, e.check) || strcmp(known.path, e.path))
                    continue;
                known.n = std::max(known.n, e.n);
                found = true;
            }
            if (!found)
                base.push_back(e);
        }
    }
#else
    const char *own_name = baseline_name;
#endif
    if (c.bless) {
        /* counts are sorted by check */
        bool raised = false;
        int moved = 0;
        for (int i = 0; i < std::ssize(counts); i++) {
            const Entry &now = counts[i];
            if (i == 0 || strcmp(counts[i - 1].check, now.check))
                moved = moved_findings(root, base, now.check);
            const int more = now.n - count_of(base, now.check, now.path);
            if (more <= 0)
                continue;
            if (more <= moved) {
                moved -= more;
                continue;
            }
            c.print("%s: %s: %d (baseline %d): fix it, --bless only lowers",
                    now.path, now.check, now.n, now.n - more);
            raised = true;
        }
        if (raised)
            return 1;
        /* a row this run did not measure stays, unless its file is gone */
        common::vector<Entry> out;
        for (const Entry &e : base)
            if (!wanted_check(c.checks, e.check) ||
                (file_exists(root, e.path) &&
                 !is_measured(root, e.path, files, whole_tree)))
                out.push_back(e);
        for (const Entry &e : counts)
            if (count_of(out, e.check, e.path) == 0)
                out.push_back(e);
        baseline_save(c, own_name, out);
        c.print("cxx-lint: %s/%s written, %d counts", root, own_name,
                static_cast<int>(out.size()));
        return 0;
    }
    int worse = 0, better = 0;
    for (int i = 0; i < std::ssize(counts); i++) {
        if (!wanted_check(c.checks, counts[i].check))
            continue;
        int was = count_of(base, counts[i].check, counts[i].path);
        if (counts[i].n > was) {
            c.print("%s: %s: %d (baseline %d)", counts[i].path, counts[i].check,
                    counts[i].n, was);
            worse++;
        }
    }
    for (int i = 0; i < std::ssize(base); i++)
        if (wanted_check(c.checks, base[i].check) &&
            count_of(counts, base[i].check, base[i].path) < base[i].n)
            better++;
    bool named_file = false;
    for (int i = 0; i < std::ssize(c.files); i++)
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
