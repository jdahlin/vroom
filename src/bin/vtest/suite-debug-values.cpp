/*
 * The debug-values suite: the values a debugger reads from -g programs (src/test/debug-info, the old
 * src/scripts/debug-values.py).  Each program with a a PRINT comment comment is built by v++ at -O0
 * (or the levels of a LEVELS comment (-O1 -O2); C++ also through the direct VIR builder,
 * -fvir-cxx=only), linked in this process, stopped at the line marked STOP under gdb, and each name
 * (and each a WHATIS comment type) printed: the values are those of the program's .expect,
 * which are clang's (made once by the Python this replaces).  Needs gdb and an x86-64 or arm64 Linux C
 * runtime of this host (collection drops the suite without them).
 */
#include "collect.h"
#include "collector.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* the words of a comment with KEY and words in the source, null when absent */
char *marker_words(const char *source, const char *key)
{
    char *needle = text_format("/* %s ", key);
    const char *at = strstr(source, needle);
    if (!at)
        return nullptr;
    at += strlen(needle);
    const char *end = strstr(at, " */");
    if (!end)
        return nullptr;
    return strndup(at, static_cast<size_t>(end - at));
}

/* "0x1234" in a debugger's text is an address that differs between two programs */
char *addresses_masked(const char *value)
{
    char *text = static_cast<char *>(malloc(strlen(value) + 1));
    size_t used = 0;
    for (const char *p = value; *p;) {
        if (p[0] == '0' && p[1] == 'x' &&
            ((p[2] >= '0' && p[2] <= '9') || (p[2] >= 'a' && p[2] <= 'f'))) {
            p += 2;
            while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f'))
                p++;
            text[used++] = '0';
            text[used++] = 'x';
            text[used++] = '?';
            continue;
        }
        text[used++] = *p++;
    }
    text[used] = 0;
    return text;
}

/* argument: DIRECTORY, SOURCE, LINE, names, types, each ended by \x1f; the program is base.alt.obj */
char *debug_values_render(const char *base, const char *argument)
{
    std::array<char *, 5> part = {};
    char *copy = text_dup(argument);
    char *rest = copy;
    for (auto &i : part)
        i = strsep(&rest, "\x1f");
    const char *names = part[3];
    const char *types = part[4];
    char *command =
        text_format("cd '%s' && gdb -batch -nx -ex 'break %s:%s' -ex run",
                    part[0], part[1], part[2]);
    char *list = text_dup(names);
    for (char *r = list, *word = nullptr; (word = strsep(&r, " "));)
        if (*word)
            command =
                text_format("%s -ex 'echo @%s=' -ex 'output %s' -ex 'echo \\n'",
                            command, word, word);
    list = text_dup(types);
    for (char *r = list, *word = nullptr; (word = strsep(&r, " "));)
        if (*word)
            command = text_format("%s -ex 'echo @type:%s=' -ex 'whatis %s'",
                                  command, word, word);
    command = text_format("%s '%s.alt.obj' 2>/dev/null", command, base);
    char *output = command_output(command);
    /* name -> value: a line "@NAME=VALUE" (or "@NAME VALUE") */
    char *text = text_dup("");
    common::vector<char *> asked;
    list = text_dup(names);
    for (char *r = list, *word = nullptr; (word = strsep(&r, " "));)
        if (*word)
            asked.push_back(word);
    list = text_dup(types);
    for (char *r = list, *word = nullptr; (word = strsep(&r, " "));)
        if (*word)
            asked.push_back(text_format("type:%s", word));
    for (int i = 0; i < std::ssize(asked); i++) {
        char *needle = text_format("@%s=", asked[i]);
        const char *value = "(missing)";
        char *found = nullptr;
        for (char *at = output; output && (at = strstr(at, needle));) {
            if (at == output || at[-1] == '\n') {
                found = at;
                break;
            }
            at += strlen(needle);
        }
        if (found) {
            const char *start = found + strlen(needle);
            const char *end = strchr(start, '\n');
            if (!end)
                end = start + strlen(start);
            value = addresses_masked(
                strndup(start, static_cast<size_t>(end - start)));
        }
        text = text_format("%s%s %s\n", text, asked[i], value);
    }
    return text;
}

void collect_debug_values(const Host &h, const Options &o, Collected *out)
{
    if (!tool_exists("gdb") || strcmp(h.os, "linux") != 0 || h.qemu ||
        !host_has_native_runtime(h))
        return;
    char *directory = text_format("%s/src/test/debug-info", h.source_root);
    Collector collector;
    for (const char *suffix : {".c", ".cpp"}) {
        char **names = nullptr;
        int n = directory_names(directory, suffix, &names);
        for (int i = 0; i < n; i++) {
            char *path = text_format("%s/%s", directory, names[i]);
            size_t length = 0;
            char *source = file_text(path, &length);
            char *printed = nullptr;
            if (source)
                printed = marker_words(source, "PRINT");
            if (!printed)
                continue;
            int stop = 0;
            int line = 1;
            for (const char *p = source; *p && !stop; p++) {
                if (*p == '\n')
                    line++;
                if (!strncmp(p, "/* STOP */", 10))
                    stop = line;
            }
            char *types = marker_words(source, "WHATIS");
            char *levels = marker_words(source, "LEVELS");
            if (!levels)
                levels = text_dup("-O0");
            bool cxx = !strcmp(suffix, ".cpp");
            char *argument = text_format(
                "%s\x1f%s\x1f%d\x1f%s\x1f%s", directory, names[i], stop,
                printed, choose_text(types != nullptr, types, ""));
            char *expect = text_format("%s.expect", path);
            /* what clang's arm64 program prints where it is not x86-64's */
            if (char *own = text_format("%s.%s.expect", path, h.cpu);
                file_exists(own))
                expect = own;
            for (char *r = levels, *level = nullptr;
                 (level = strsep(&r, " "));) {
                if (!*level)
                    continue;
                for (int direct = 0; direct < 1 + cxx; direct++) {
                    Test &test =
                        collector
                            .test(text_format(
                                "%s %s%s", names[i], level,
                                choose_text(direct != 0, " direct", "")))
                            .source(path)
                            .directory(directory);
                    common::vector<char *> compile;
                    for (const char *a : {"v++", "-g"})
                        compile.push_back(text_dup(a));
                    compile.push_back(text_dup(level));
                    compile.push_back(text_dup("-w"));
                    if (!cxx) {
                        compile.push_back(text_dup("-isystem"));
                        compile.push_back(
                            text_format("%s/freestanding", h.headers));
                    }
                    if (direct)
                        compile.push_back(text_dup("-fvir-cxx=only"));
                    for (const char *a : {"-c"})
                        compile.push_back(text_dup(a));
                    compile.push_back(text_dup(names[i]));
                    compile.push_back(text_dup("-o"));
                    compile.push_back(text_dup("@OBJECT@"));
                    test.probe({.argv = {}, .expectation = ""});
                    for (char *a : compile)
                        test.probe_argument(a);
                    common::vector<char *> link;
                    for (const char *a : {"vlink", "-no-pie", "--eh-frame-hdr",
                                          "--dynamic-linker", h.dynamic_linker})
                        link.push_back(text_dup(a));
                    for (const char *a : {h.crt1, h.crti, h.crtbegin})
                        link.push_back(text_dup(a));
                    link.push_back(text_dup("@OBJECT@"));
                    if (cxx && h.libstdcxx)
                        link.push_back(text_dup(h.libstdcxx));
                    for (const char *a : {h.libgcc, h.libgcc_s, h.libm, h.libc,
                                          h.libc_nonshared, h.crtend, h.crtn})
                        link.push_back(text_dup(a));
                    link.push_back(text_dup("-o"));
                    link.push_back(text_dup("@ALT_OBJECT@"));
                    test.probe({.argv = {},
                                .expectation = "",
                                .checks = check_silent,
                                .link = true});
                    for (char *a : link)
                        test.probe_argument(a);
                    test.probe({.argv = {"v++"},
                                .format = ProbeFormat::Rendered,
                                .expectation = expect,
                                .render_argument = argument,
                                .render = debug_values_render});
                }
            }
        }
    }
    collector_cases("debug-values", collector, h, o, out);
}

Suite debug_values_suite = {
    .name = "debug-values",
    .covers = "src/test/debug-info",
    .about = "the values gdb prints from -g programs are clang's (needs gdb)",
    .collect = collect_debug_values,
    .snapshot = true};
SuiteRegistration debug_values_registration(&debug_values_suite);

} // namespace

} // namespace vtest_suite
