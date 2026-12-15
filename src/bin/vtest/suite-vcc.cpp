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
#include <array>
#include <stdio.h>
#if defined(__x86_64__)
#include <cpuid.h>
#endif
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

/* does the host satisfy one requirement word; the reason it does not */
static bool host_cpu_has(const char *feature, bool *known)
{
    struct Bit {
        const char *name;
        unsigned leaf, reg, bit; /* reg: 1 EBX, 2 ECX of the leaf */
    };
    static const std::array<Bit, 7> bits = {{
        {.name = "avx2", .leaf = 7, .reg = 1, .bit = 5},
        {.name = "avx512f", .leaf = 7, .reg = 1, .bit = 16},
        {.name = "avx512dq", .leaf = 7, .reg = 1, .bit = 17},
        {.name = "avx512bw", .leaf = 7, .reg = 1, .bit = 30},
        {.name = "avx512vl", .leaf = 7, .reg = 1, .bit = 31},
        {.name = "avx512vnni", .leaf = 7, .reg = 2, .bit = 11},
        {.name = "f16c", .leaf = 1, .reg = 2, .bit = 29},
    }};
    *known = false;
    for (const Bit &b : bits) {
        if (strcmp(b.name, feature))
            continue;
        *known = true;
#if defined(__x86_64__)
        std::array<unsigned, 4> r = {};
        __cpuid_count(b.leaf, 0, r[0], r[1], r[2], r[3]);
        return r[b.reg] >> b.bit & 1;
#endif
    }
    return false;
}

static bool requirement_met(const Host &h, const char *word, const char **why)
{
    if (!strncmp(word, "cpu-has=", 8)) {
        bool known = false;
        *why = "the CPU lacks a feature the test's expected output assumes";
        return host_cpu_has(word + 8, &known);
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
                for (int k = 0; k < o.vflags.n; k++)
                    if (!strcmp(o.vflags.v[k], skip)) {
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
            case_drop(out, stem, why);
            continue;
        }
        Case &c = case_add(out, "vcc", stem, path, o);
        Array<char *> flags;
        c_native_flags(h, o, &flags, hosted);
        if (needs_system_intrinsics) {
            flags.add() = text_dup("-isystem");
            flags.add() = text_dup(h.intrinsics_include);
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
                    flags.add() = text_dup(w);
            free(text);
        }
        for (int k = 0; k < o.vflags.n; k++)
            flags.add() = text_dup(o.vflags.v[k]);
        flags.add() = text_dup(path);
        compile_add(&c, flags.v, flags.n);
        runtime_source_add(h, &c);
        c.xfail = directive_text(source, "vcc-xfail");
        if (!c.xfail &&
            !strcmp(h.os,
                    "darwin")) /* a gap of the arm64-apple-macos target only */
            c.xfail = directive_text(source, "vcc-xfail-darwin");
        if (c.xfail) { /* vcc-xfail-levels: 123: the known failure is at those -O levels only */
            if (char *levels = directive_text(source, "vcc-xfail-levels")) {
                if (!strchr(levels, o.level[strlen(o.level) - 1]))
                    c.xfail = nullptr;
                free(levels);
            }
        }
        case_settings_read(&c, source);
        free(source);
        free(path);
    }
    free(dir);
}

static Suite vcc_suite = {
    .name = "vcc",
    .about = "our own regression tests (src/test/vcc), built and run natively",
    .collect = collect_vcc,
    .native_c = true};
static SuiteRegistration vcc_registration(&vcc_suite);

} // namespace vtest_suite
