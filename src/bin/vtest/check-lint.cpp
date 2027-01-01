/*
 * vtest --check lint: the style checks of .clang-tidy over src/ (doc/STYLE.md).
 *
 *   vtest --check lint [-j N] [--checks A,B] [PATH...]
 *
 * PATH is a directory or a .cpp file (the pre-commit hook passes the staged ones).  Runs clang-tidy, through
 * run-clang-tidy and its own thread pool, with the checked-in .clang-tidy on every file of compile_commands.json under
 * PATH (default src/), headers under src/ included, and prints each finding once.  One finding fails: there is no
 * baseline.  src/test, src/headers and src/runtime are not looked at.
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
bool warning_line(char *line, char **file, char **position, char **message,
                  char **checks)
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
    *open = 0;
    *message = marker + strlen(": warning: ");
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
    if (paths.empty())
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
    common::vector<char *> findings;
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
            char *file = nullptr, *position = nullptr, *message = nullptr,
                 *checks = nullptr;
            if (!warning_line(line, &file, &position, &message, &checks))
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
                if (wanted_check(c.checks, check))
                    findings.push_back(vtest_suite::text_format(
                        "%s:%s: %s[%s]", relative, position, message, check));
        }
        if (broken) {
            c.print("cxx-lint: clang-tidy failed on the sources: %s", errors);
            return 1;
        }
    }
    /* (a header's finding comes once for each file that includes it) */
    std::sort(findings.begin(), findings.end(), string_less);
    int total = 0;
    for (int i = 0; i < std::ssize(findings); i++) {
        if (i > 0 && !strcmp(findings[i], findings[i - 1]))
            continue;
        c.print("%s", findings[i]);
        total++;
    }
    c.print("cxx-lint: %d findings", total);
    return total > 0;
}

Check lint = {.name = "lint",
              .about = "clang-tidy's style checks: every finding fails",
              .run = run_lint,
              .in_all = false};
CheckRegistration lint_registration(&lint);

} // namespace

} // namespace vtest_check
