/*
 * The cxx-debug-lines suite: -g line tables of C++ (src/test/cxx/debug-lines, the old
 * src/scripts/cxx-debug-lines.py).  Each program is compiled by v++, also with -fvir-cxx=only (the
 * direct builder), at -O2 and at -O0: every line marked "// row", in the program and the headers
 * beside it, has a line-table row at -O0; a line marked "// norow" has none at -O0 or -O2 (the
 * body of a nodebug function inlined: its code is at the caller's line); llvm-dwarfdump verifies
 * the object and the object's functions are the ones its DW_TAG_subprogram entries name.  (The
 * rows of the marked lines were checked against clang++ when the programs were written.)
 * Needs llvm-dwarfdump and llvm-nm.
 */
#include "collect.h"
#include "collector.h"
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

char *dwarfdump_command = nullptr;
char *nm_command = nullptr;

struct Row {
    char *file = nullptr;
    int line = 0;
};

const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    if (slash)
        return slash + 1;
    return path;
}

/* (file name, line) of every line-table row */
void rows_read(const char *object, Array<Row> *found)
{
    char *dump = command_output(
        text_format("%s --debug-line '%s'", dwarfdump_command, object));
    Array<char *> names;
    int index = -1;
    for (char *line = dump; dump && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        int number = 0;
        const char *p = line;
        while (*p == ' ')
            p++;
        if (sscanf(line, "file_names[%d]:", &number) == 1) {
            index = number;
        } else if (!strncmp(p, "name: \"", 7) && index >= 0) {
            char *name = text_dup(p + 7);
            char *quote = strrchr(name, '"');
            if (quote)
                *quote = 0;
            while (names.n <= index)
                names.add() = nullptr;
            names.v[index] = text_dup(base_name(name));
        } else if (!strncmp(line, "0x", 2)) {
            unsigned long long address = 0;
            int row_line = 0;
            int column = 0;
            int file = 0;
            if (sscanf(line, "0x%llx %d %d %d", &address, &row_line, &column,
                       &file) == 4) {
                Row &r = found->add();
                r.line = row_line;
                if (file >= 0 && file < names.n)
                    r.file = names.v[file];
            }
        }
        if (!end)
            break;
        line = end + 1;
    }
}

bool has_row(const Array<Row> &rows, const char *file, int line)
{
    for (int i = 0; i < rows.n; i++)
        if (rows.v[i].line == line && rows.v[i].file &&
            !strcmp(rows.v[i].file, file))
            return true;
    return false;
}

/* the value of NAME ("...") in a DIE's text */
char *quoted_attribute(const char *die, const char *name)
{
    char *needle = text_format("DW_AT_%s", name);
    const char *at = strstr(die, needle);
    if (!at)
        return nullptr;
    const char *open = strstr(at, "(\"");
    if (!open)
        return nullptr;
    const char *close = strstr(open + 2, "\")");
    if (!close)
        return nullptr;
    return strndup(open + 2, static_cast<size_t>(close - open - 2));
}

struct Subprogram {
    unsigned long long offset = 0;
    char *text = nullptr;
};

/* the functions the object defines and the ones its subprograms name, where they differ */
char *undescribed(const char *object)
{
    char *dump = command_output(
        text_format("%s --debug-info '%s'", dwarfdump_command, object));
    Array<Subprogram> entries;
    for (char *die = dump; die && *die;) {
        char *next = strstr(die, "\n0x");
        char *chunk = die;
        if (next) {
            *next = 0;
            die = next + 1;
        } else {
            die = nullptr;
        }
        unsigned long long offset = 0;
        if (sscanf(chunk, "0x%llx:", &offset) == 1 &&
            strstr(chunk, "DW_TAG_subprogram")) {
            Subprogram &s = entries.add();
            s.offset = offset;
            s.text = chunk;
        }
    }
    Array<char *> described;
    for (int i = 0; i < entries.n; i++) {
        const char *entry = entries.v[i].text;
        if (!strstr(entry, "DW_AT_low_pc"))
            continue; /* (a member's declaration in its class) */
        const char *specification = strstr(entry, "DW_AT_specification");
        if (specification) {
            const char *open = strchr(specification, '(');
            unsigned long long target = 0;
            if (open)
                target = strtoull(open + 1, nullptr, 16);
            for (int k = 0; k < entries.n; k++)
                if (entries.v[k].offset == target)
                    entry = entries.v[k].text;
        }
        char *name = quoted_attribute(entry, "linkage_name");
        if (!name)
            name = quoted_attribute(entry, "name");
        if (name)
            described.add() = name;
    }
    Array<char *> defined;
    char *nm = command_output(
        text_format("%s --defined-only '%s'", nm_command, object));
    for (char *line = nm; nm && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        std::array<char *, 4> field = {};
        int count = 0;
        char *rest = line;
        for (char *word = nullptr; count < 4 && (word = strsep(&rest, " "));)
            if (*word)
                field[static_cast<size_t>(count++)] = word;
        if (count == 3 && strchr("tTW", field[1][0]) && field[2][0] != '.')
            defined.add() = field[2];
        if (!end)
            break;
        line = end + 1;
    }
    char *odd = text_dup("");
    for (int i = 0; i < defined.n; i++) {
        bool found = false;
        for (int k = 0; k < described.n; k++)
            if (!strcmp(defined.v[i], described.v[k]))
                found = true;
        if (!found)
            odd = text_format("%s%s ", odd, defined.v[i]);
    }
    for (int i = 0; i < described.n; i++) {
        bool found = false;
        for (int k = 0; k < defined.n; k++)
            if (!strcmp(defined.v[k], described.v[i]))
                found = true;
        if (!found)
            odd = text_format("%s%s ", odd, described.v[i]);
    }
    return odd;
}

/* argument: the source's path; the marked lines are read from it and the headers beside it that it includes */
void marked_lines(const char *source, const char *mark, Array<Row> *found)
{
    size_t length = 0;
    char *text = file_text(source, &length);
    if (!text)
        return;
    char *directory = text_dup(source);
    *strrchr(directory, '/') = 0;
    Array<char *> paths;
    paths.add() = text_dup(source);
    char **headers = nullptr;
    int count = directory_names(directory, ".h", &headers);
    for (int i = 0; i < count; i++)
        if (strstr(text, text_format("\"%s\"", headers[i])))
            paths.add() = text_format("%s/%s", directory, headers[i]);
    char *ending = text_format("// %s", mark);
    size_t ending_length = strlen(ending);
    for (int i = 0; i < paths.n; i++) {
        char *file = file_text(paths.v[i], &length);
        int number = 0;
        for (char *line = file; file && *line;) {
            number++;
            char *end = strchr(line, '\n');
            size_t n = strlen(line);
            if (end)
                n = static_cast<size_t>(end - line);
            while (n && (line[n - 1] == ' ' || line[n - 1] == '\t' ||
                         line[n - 1] == '\r'))
                n--;
            if (n >= ending_length &&
                !strncmp(line + n - ending_length, ending, ending_length)) {
                Row &r = found->add();
                r.file = text_dup(base_name(paths.v[i]));
                r.line = number;
            }
            if (!end)
                break;
            line = end + 1;
        }
    }
}

bool debug_lines_verify(const char *base, const char *source, char **detail)
{
    const char *at_o0 = text_format("%s.obj", base);
    const char *at_o2 = text_format("%s.alt.obj", base);
    Array<Row> wanted;
    Array<Row> unwanted;
    marked_lines(source, "row", &wanted);
    marked_lines(source, "norow", &unwanted);
    Array<Row> rows2;
    Array<Row> rows0;
    rows_read(at_o2, &rows2);
    rows_read(at_o0, &rows0);
    for (int i = 0; i < unwanted.n; i++) {
        if (has_row(rows2, unwanted.v[i].file, unwanted.v[i].line) ||
            has_row(rows0, unwanted.v[i].file, unwanted.v[i].line)) {
            *detail = text_format("a row for %s:%d (marked norow)",
                                  unwanted.v[i].file, unwanted.v[i].line);
            return false;
        }
    }
    for (int i = 0; i < wanted.n; i++) {
        if (!has_row(rows0, wanted.v[i].file, wanted.v[i].line)) {
            *detail = text_format("no row for %s:%d at -O0", wanted.v[i].file,
                                  wanted.v[i].line);
            return false;
        }
    }
    char *odd = undescribed(at_o0);
    if (*odd) {
        *detail = text_format("functions and subprograms differ: %s", odd);
        return false;
    }
    char *verify = command_output(
        text_format("%s --verify '%s' 2>&1 || echo 'verify failed'",
                    dwarfdump_command, at_o0));
    if (!verify || strstr(verify, "verify failed")) {
        *detail = text_dup("llvm-dwarfdump --verify");
        return false;
    }
    return true;
}

void collect_cxx_debug_lines(const Host &h, const Options &o, Collected *out)
{
    dwarfdump_command = tool_path("llvm-dwarfdump");
    nm_command = tool_path("llvm-nm");
    if (!dwarfdump_command || !nm_command)
        return;
    char *directory = text_format("%s/src/test/cxx/debug-lines", h.source_root);
    char **names = nullptr;
    int n = directory_names(directory, ".cpp", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", directory, names[i]);
        for (int direct = 0; direct < 2; direct++) {
            Test &test =
                collector
                    .test(text_format("%s%s", names[i],
                                      choose_text(direct != 0, " direct", "")))
                    .source(path)
                    .directory(directory);
            for (int level = 0; level < 2; level++) {
                if (level)
                    test.probe({.argv = {},
                                .expectation = "",
                                .render_argument = path,
                                .verify = debug_lines_verify});
                else
                    test.probe({.argv = {}, .expectation = ""});
                test.probe_argument("v++");
                if (direct)
                    test.probe_argument("-fvir-cxx=only");
                test.probe_argument("-g");
                test.probe_argument(choose_text(level != 0, "-O0", "-O2"));
                test.probe_argument("-c");
                test.probe_argument(names[i]);
                test.probe_argument("-o");
                test.probe_argument(
                    choose_text(level != 0, "@OBJECT@", "@ALT_OBJECT@"));
            }
        }
    }
    collector_cases("cxx-debug-lines", collector, h, o, out);
}

Suite cxx_debug_lines_suite = {
    .name = "cxx-debug-lines",
    .covers = "src/frontend/cplusplus src/test/cxx/debug-lines",
    .about = "C++ -g line tables: marked lines have rows, functions are "
             "described (needs llvm-dwarfdump)",
    .collect = collect_cxx_debug_lines,
    .snapshot = true};
SuiteRegistration cxx_debug_lines_registration(&cxx_debug_lines_suite);

} // namespace

} // namespace vtest_suite
