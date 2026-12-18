/*
 * The debug-coverage suite: how much of its function each variable has a location for, at -g -O2
 * (doc/PLAN-debuginfo.md D5e; src/test/debug-coverage, the unit-test half of the old
 * src/scripts/debug-coverage.py).  No debugger: llvm-dwarfdump reads the objects.  A test says in
 * "// COVER arch: name=percent ..." lines the least part of the function f's bytes each variable
 * is located for; a variable with less, or missing, fails (name=missing: a known gap, which fails
 * once it is described).  Raise a floor when vcc gets better.
 */
#include "collect.h"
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

struct Located {
    char *name = nullptr;
    int percent = 0;
};

/* the DIE lines up to the next "0x...:" line */
char *die_value(const char *die, const char *attribute_name,
                unsigned long long *number)
{
    char *needle = text_format("DW_AT_%s", attribute_name);
    const char *at = strstr(die, needle);
    if (!at)
        return nullptr;
    const char *open = strchr(at, '(');
    if (!open)
        return nullptr;
    if (number)
        *number = strtoull(open + 1, nullptr, 16);
    return const_cast<char *>(open + 1);
}

/* the variables of f and the percent of f's bytes each is located for */
void coverage(const char *object, Array<Located> *found)
{
    char *dump = command_output(
        text_format("%s --debug-info '%s'", dwarfdump_command, object));
    unsigned long long size = 0;
    for (char *die = dump; die && *die;) {
        char *next = strstr(die, "\n0x");
        char *chunk = die;
        if (next) {
            *next = 0;
            die = next + 1;
        } else {
            die = nullptr;
        }
        if (strncmp(chunk, "0x", 2))
            continue;
        const char *tag = strstr(chunk, "DW_TAG_");
        if (!tag)
            continue;
        if (!strncmp(tag, "DW_TAG_subprogram", 17)) {
            char *name = die_value(chunk, "name", nullptr);
            if (name && !strncmp(name, "\"f\")", 4)) {
                unsigned long long low = 0;
                unsigned long long high = 0;
                die_value(chunk, "low_pc", &low);
                die_value(chunk, "high_pc", &high);
                size = high - low;
            }
        } else if ((!strncmp(tag, "DW_TAG_variable", 15) ||
                    !strncmp(tag, "DW_TAG_formal_parameter", 23)) &&
                   size) {
            char *name = die_value(chunk, "name", nullptr);
            if (!name || *name != '"')
                continue;
            const char *close = strchr(name + 1, '"');
            if (!close)
                continue;
            unsigned long long covered = 0;
            bool any = false;
            for (const char *r = chunk; (r = strchr(r, '['));) {
                unsigned long long low = 0;
                unsigned long long high = 0;
                if (sscanf(r, "[0x%llx, 0x%llx)", &low, &high) == 2) {
                    covered += high - low;
                    any = true;
                }
                r++;
            }
            if (!any && (strstr(chunk, "DW_AT_location") ||
                         strstr(chunk, "DW_AT_const_value")))
                covered = size;
            Located &l = found->add();
            l.name = strndup(name + 1, static_cast<size_t>(close - name - 1));
            l.percent = static_cast<int>(100 * covered / size);
        }
    }
}

bool coverage_verify(const char *base, const char *wanted, char **detail)
{
    Array<Located> got;
    coverage(text_format("%s.obj", base), &got);
    char *copy = text_dup(wanted);
    char *failures = text_dup("");
    for (char *r = copy, *item = nullptr; (item = strsep(&r, " "));) {
        char *equals = strchr(item, '=');
        if (!equals)
            continue;
        *equals = 0;
        const char *floor = equals + 1;
        int have = -1;
        for (int i = 0; i < got.n; i++)
            if (!strcmp(got.v[i].name, item))
                have = got.v[i].percent;
        if (!strcmp(floor, "missing")) {
            if (have >= 0)
                failures =
                    text_format("%s%s: now described (%d): give it a floor; ",
                                failures, item, have);
        } else if (have < atoi(floor)) {
            if (have < 0)
                failures = text_format("%s%s: missing, at least %s; ", failures,
                                       item, floor);
            else
                failures = text_format("%s%s: %d, at least %s; ", failures,
                                       item, have, floor);
        }
    }
    if (*failures) {
        *detail = failures;
        return false;
    }
    return true;
}

void collect_debug_coverage(const Host &h, const Options &o, Collected *out)
{
    dwarfdump_command = tool_path("llvm-dwarfdump");
    if (!dwarfdump_command)
        return;
    char *directory = text_format("%s/src/test/debug-coverage", h.source_root);
    char **names = nullptr;
    int n = directory_names(directory, ".c", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", directory, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        if (!source)
            continue;
        for (char *line = source; line && *line;) {
            char *end = strchr(line, '\n');
            if (end)
                *end = 0;
            if (!strncmp(line, "// COVER ", 9)) {
                char *colon = strchr(line + 9, ':');
                if (colon) {
                    *colon = 0;
                    const char *arch = line + 9;
                    const char *target = "x86_64-linux-gnu";
                    if (!strcmp(arch, "aarch64"))
                        target = "aarch64-linux-gnu";
                    Case &c = case_add(out, "debug-coverage",
                                       text_format("%s %s", names[i], arch),
                                       path, o, true);
                    c.cwd = directory;
                    for (char *q = c.id; *q; q++)
                        if (*q == '.' || *q == ' ')
                            *q = '_';
                    Array<char *> argv;
                    argv.add() = text_dup("v++");
                    argv.add() = text_format("--target=%s", target);
                    for (const char *a : {"-g", "-O2", "-w", "-c"})
                        argv.add() = text_dup(a);
                    argv.add() = text_dup(names[i]);
                    argv.add() = text_dup("-o");
                    argv.add() = text_dup("@OBJECT@");
                    Probe &p = probe_add(&c, argv.v, argv.n, nullptr);
                    p.verify = coverage_verify;
                    p.render_argument = text_dup(colon + 2);
                }
            }
            if (!end)
                break;
            line = end + 1;
        }
    }
}

Suite debug_coverage_suite = {.name = "debug-coverage",
                              .covers = "src/test/debug-coverage",
                              .about =
                                  "how much of f each variable has a location "
                                  "for, -g -O2 (needs llvm-dwarfdump)",
                              .collect = collect_debug_coverage,
                              .snapshot = true};
SuiteRegistration debug_coverage_registration(&debug_coverage_suite);

} // namespace

} // namespace vtest_suite
