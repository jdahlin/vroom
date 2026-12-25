/*
 * The vcc suite: our own regression tests, src/test/vcc (its .c files), built for and run
 * on this host.  A test exits 0 (or abort()s) and prints what its NAME.expect says.
 * Comments steer a test:
 *   vcc-flags: F...        extra compiler flags
 *   vcc-stdin: TEXT        standard input (\n and \t escapes);  vcc-args: WORDS  argv[1...]
 *   vcc-timeout: SECONDS   a longer limit for compile and run (times VCC_TIMEOUT_SCALE)
 *   vcc-xfail: ITEM        a known bug (TODO.md): a failure counts as xfail, a pass is an error
 *   vcc-xfail-darwin: ITEM the same on a macOS host only
 *   vcc-xfail-levels: 123  the xfail holds at those -O levels only
 *   vcc-skip-vflags: F     not collected when --vflags has F
 *   vcc-requires: R...     cpu=x86_64, cpu-has=avx2|avx512f|avx512bw|avx512dq|avx512vl|avx512vnni|f16c (the host CPU's feature: the .expect is of a run that took every gated half), os=linux, tool=NAME, el1 (never met), hosted (the system's libc headers, not rt/include)
 */
#include "collect.h"
#include "collector.h"
#include "directive.h"
#include "host-cpu.h"
#include <array>
#include <algorithm>
#include <stdio.h>
#if defined(__x86_64__)
#include <cpuid.h>
#endif
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

static bool requirement_met(const Host &h, const char *word, const char **why)
{
    if (!strncmp(word, "cpu-has=", 8)) {
        *why = "the CPU lacks a feature the test's expected output assumes";
        return host_cpu_has_features(word + 8);
    }
    if (!strncmp(word, "cpu=", 4)) {
        *why = "another CPU";
        return !strcmp(word + 4, h.cpu);
    }
    if (!strncmp(word, "os=", 3)) {
        *why = "another OS";
        return !strcmp(word + 3, h.os);
    }
    if (!strcmp(
            word,
            "el1")) { /* privileged system registers: only the old bare-metal runner (qemu-system) could run it */
        *why = "needs EL1 (no Linux process can)";
        return false;
    }
    if (!strcmp(word, "hosted")) { /* the system's own libc headers (glibc's) */
        *why = "no system C headers";
        return file_exists("/usr/include/stdio.h");
    }
    if (!strncmp(word, "tool=", 5)) {
        *why = "a tool is missing";
        return tool_exists(word + 5);
    }
    *why = "unknown requirement";
    return false;
}

static void collect_vcc(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/vcc", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".c", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - 2] = 0;
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        const char *why = nullptr;
        bool keep = true, hosted = false;
        if (char *r = directive_text(source, "vcc-requires")) {
            char *rest = r;
            for (char *w = nullptr; keep && (w = strsep(&rest, " \t\n"));)
                if (*w && !requirement_met(h, w, &why))
                    keep = false;
                else
                    hosted |= !strcmp(w, "hosted");
            free(r);
        }
        /* the x86 intrinsics headers (vcc ships only the few MinGW's windows.h reaches) come from a system's
           clang or gcc install, found by the host probe; without one the test is not collected */
        bool needs_system_intrinsics = false;
        for (const char *at = source; (at = strstr(at, "#include <"));
             at += 9) {
            const char *name = at + 10 - 1;
            const char *end = strchr(name, '>');
            if (!end || end - name < 8 || strncmp(end - 8, "intrin.h", 8))
                continue;
            needs_system_intrinsics = true;
        }
        if (keep) {
            if (char *skip = directive_text(source, "vcc-skip-vflags")) {
                for (int k = 0; k < std::ssize(o.vflags); k++)
                    if (!strcmp(o.vflags[k], skip)) {
                        keep = false;
                        why = "the vflags exclude it";
                    }
                free(skip);
            }
        }
        if (keep && needs_system_intrinsics && !h.intrinsics_include) {
            keep = false;
            why = "needs the x86 intrinsics headers";
        }
        if (!keep) {
            collector.drop(text_format("%s: %s", stem, why));
            continue;
        }
        common::vector<char *> flags;
        c_native_flags(h, o, &flags, hosted);
        if (needs_system_intrinsics) {
            flags.push_back(text_dup("-isystem"));
            flags.push_back(text_dup(h.intrinsics_include));
        }
        /* the test's own flags last: its -O wins */
        for (const char *at = source; (at = strstr(at, "vcc-flags:"));) {
            at += strlen("vcc-flags:");
            const char *end = strstr(at, "*/");
            if (!end)
                break;
            char *text = text_format("%.*s", static_cast<int>(end - at), at);
            char *rest = text;
            for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
                if (*w)
                    flags.push_back(text_dup(w));
            free(text);
        }
        /* the `//%` directives (directive.h): requires, flags and xfail of the file, a case per parametrize row */
        DirectiveSpec spec;
        char *directive_error = nullptr;
        if (!directives_parse(source, path, &spec, &directive_error)) {
            fprintf(stderr, "vtest: collection error: %s\n", directive_error);
            exit(2);
        }
        if (char *unmet = directive_unmet(spec, h, o)) {
            collector.drop(text_format("%s: %s", stem, unmet));
            continue;
        }
        const int rows = std::max(spec.rows(), 1);
        for (int row = 0; row < rows; row++) {
            common::vector<char *> row_flags;
            for (char *f : flags)
                row_flags.push_back(f);
            directive_row_flags(spec, row, &row_flags);
            for (int k = 0; k < std::ssize(o.vflags); k++)
                row_flags.push_back(text_dup(o.vflags[k]));
            row_flags.push_back(text_dup(path));
            Test &test = collector
                             .test(text_format("%s%s", stem,
                                               directive_row_suffix(spec, row)))
                             .source(path)
                             .compile(row_flags)
                             .with_runtime()
                             .settings_from_source();
            for (char *tag : spec.tags)
                test.tag(tag);
            const char *bug = directive_xfail(spec, h, o);
            char *xfail = directive_text(source, "vcc-xfail");
            if (!xfail && bug)
                xfail = text_dup(bug);
            if (!xfail &&
                !strcmp(
                    h.os,
                    "darwin")) /* a gap of the arm64-apple-macos target only */
                xfail = directive_text(source, "vcc-xfail-darwin");
            if (xfail) { /* vcc-xfail-levels: 123: the known failure is at those -O levels only */
                if (char *levels = directive_text(source, "vcc-xfail-levels")) {
                    if (!strchr(levels, o.level[strlen(o.level) - 1]))
                        xfail = nullptr;
                    free(levels);
                }
            }
            if (xfail)
                test.xfail(xfail);
        }
        free(source);
    }
    collector_cases("vcc", collector, h, o, out);
    free(dir);
}

static Suite vcc_suite = {
    .name = "vcc",
    .covers = "src/arch/a64 src/codegen src/frontend/c src/test/vcc",
    .about = "our own regression tests (src/test/vcc), built and run natively",
    .collect = collect_vcc,
    .native_c = true};
static SuiteRegistration vcc_registration(&vcc_suite);

} // namespace vtest_suite
