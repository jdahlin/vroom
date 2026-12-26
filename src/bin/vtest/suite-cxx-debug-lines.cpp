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
void rows_read(const char *object, common::vector<Row> *found)
{
    char *dump = command_output(
        text_format("%s --debug-line '%s'", dwarfdump_command, object));
    common::vector<char *> names;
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
            while (std::ssize(names) <= index)
                names.push_back(nullptr);
            names[index] = text_dup(base_name(name));
        } else if (!strncmp(line, "0x", 2)) {
            unsigned long long address = 0;
            int row_line = 0;
            int column = 0;
            int file = 0;
            if (sscanf(line, "0x%llx %d %d %d", &address, &row_line, &column,
                       &file) == 4) {
                Row &r = found->emplace_back();
                r.line = row_line;
                if (file >= 0 && file < std::ssize(names))
                    r.file = names[file];
            }
        }
        if (!end)
            break;
        line = end + 1;
    }
}

bool has_row(const common::vector<Row> &rows, const char *file, int line)
{
    for (int i = 0; i < std::ssize(rows); i++)
        if (rows[i].line == line && rows[i].file && !strcmp(rows[i].file, file))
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
    common::vector<Subprogram> entries;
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
            Subprogram &s = entries.emplace_back();
            s.offset = offset;
            s.text = chunk;
        }
    }
    common::vector<char *> described;
    for (int i = 0; i < std::ssize(entries); i++) {
        const char *entry = entries[i].text;
        if (!strstr(entry, "DW_AT_low_pc"))
            continue; /* (a member's declaration in its class) */
        const char *specification = strstr(entry, "DW_AT_specification");
        if (specification) {
            const char *open = strchr(specification, '(');
            unsigned long long target = 0;
            if (open)
                target = strtoull(open + 1, nullptr, 16);
            for (int k = 0; k < std::ssize(entries); k++)
                if (entries[k].offset == target)
                    entry = entries[k].text;
        }
        char *name = quoted_attribute(entry, "linkage_name");
        if (!name)
            name = quoted_attribute(entry, "name");
        if (name)
            described.push_back(name);
    }
    common::vector<char *> defined;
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
            defined.push_back(field[2]);
        if (!end)
            break;
        line = end + 1;
    }
    char *odd = text_dup("");
    for (int i = 0; i < std::ssize(defined); i++) {
        bool found = false;
        for (int k = 0; k < std::ssize(described); k++)
            if (!strcmp(defined[i], described[k]))
                found = true;
        if (!found)
            odd = text_format("%s%s ", odd, defined[i]);
    }
    for (int i = 0; i < std::ssize(described); i++) {
        bool found = false;
        for (int k = 0; k < std::ssize(defined); k++)
            if (!strcmp(defined[k], described[i]))
                found = true;
        if (!found)
            odd = text_format("%s%s ", odd, described[i]);
    }
    return odd;
}

/* argument: the source's path; the marked lines are read from it and the headers beside it that it includes */
void marked_lines(const char *source, const char *mark,
                  common::vector<Row> *found)
{
    size_t length = 0;
    char *text = file_text(source, &length);
    if (!text)
        return;
    char *directory = text_dup(source);
    *strrchr(directory, '/') = 0;
    common::vector<char *> paths;
    paths.push_back(text_dup(source));
    char **headers = nullptr;
    int count = directory_names(directory, ".h", &headers);
    for (int i = 0; i < count; i++)
        if (strstr(text, text_format("\"%s\"", headers[i])))
            paths.push_back(text_format("%s/%s", directory, headers[i]));
    char *ending = text_format("// %s", mark);
    size_t ending_length = strlen(ending);
    for (int i = 0; i < std::ssize(paths); i++) {
        char *file = file_text(paths[i], &length);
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
                Row &r = found->emplace_back();
                r.file = text_dup(base_name(paths[i]));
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
    common::vector<Row> wanted;
    common::vector<Row> unwanted;
    marked_lines(source, "row", &wanted);
    marked_lines(source, "norow", &unwanted);
    common::vector<Row> rows2;
    common::vector<Row> rows0;
    rows_read(at_o2, &rows2);
    rows_read(at_o0, &rows0);
    for (int i = 0; i < std::ssize(unwanted); i++) {
        if (has_row(rows2, unwanted[i].file, unwanted[i].line) ||
            has_row(rows0, unwanted[i].file, unwanted[i].line)) {
            *detail = text_format("a row for %s:%d (marked norow)",
                                  unwanted[i].file, unwanted[i].line);
            return false;
        }
    }
    for (int i = 0; i < std::ssize(wanted); i++) {
        if (!has_row(rows0, wanted[i].file, wanted[i].line)) {
            *detail = text_format("no row for %s:%d at -O0", wanted[i].file,
                                  wanted[i].line);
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
    .snapshot = true,
    .darwin_gap = "T-darwin-vtest: line rows of the Mach-O object"};
SuiteRegistration cxx_debug_lines_registration(&cxx_debug_lines_suite);

} // namespace

} // namespace vtest_suite
