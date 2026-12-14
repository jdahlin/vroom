/*
 * The abi suite: src/test/abi/NAME (caller.c with main and the checks, callee.c with the functions it calls and
 * the callbacks into the caller), both halves built by vcc for this host and run.  The cross-compiler runs of the
 * old bench/vcc-abi.py (each half by clang and by vcc, four combinations, compared with clang x clang) were
 * checked once: every combination printed what clang x clang printed, and that output is the checked-in
 * caller.expect.  Comments steer a half: `vcc-flags: F`, `vcc-xfail: ITEM` (or `vcc-xfail-x86: ITEM`) in
 * caller.c; a test named avx512* needs AVX-512, avx* AVX, in /proc/cpuinfo.
 */
#include "collect.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

bool cpu_has(const char *feature)
{
    FILE *f = fopen("/proc/cpuinfo", "r");
    if (!f)
        return false;
    size_t capacity = 1 << 16, length = 0;
    char *text = static_cast<char *>(malloc(capacity));
    for (size_t got = 0;
         (got = fread(text + length, 1, capacity - length - 1, f)) > 0;) {
        length += got;
        if (capacity - length < 2) {
            capacity *= 2;
            text = static_cast<char *>(realloc(text, capacity));
        }
    }
    text[length] = 0;
    fclose(f);
    char *needle = text_format(" %s", feature);
    bool found = strstr(text, needle) != nullptr;
    free(needle);
    free(text);
    return found;
}

void flags_of(const char *source, Array<char *> *flags)
{
    for (const char *at = source; (at = strstr(at, "vcc-flags:"));) {
        at += strlen("vcc-flags:");
        const char *end = strstr(at, "*/");
        if (!end)
            break;
        char *text = text_format("%.*s", static_cast<int>(end - at), at);
        char *rest = text;
        for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
            if (*w)
                flags->add() = text_dup(w);
        free(text);
    }
}

void collect_abi(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/abi", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, "", &names);
    for (int i = 0; i < n; i++) {
        const char *name = names[i];
        char *caller = text_format("%s/%s/caller.c", dir, name);
        char *callee = text_format("%s/%s/callee.c", dir, name);
        size_t length = 0;
        char *caller_source = file_text(caller, &length);
        char *callee_source = file_text(callee, &length);
        if (!caller_source || !callee_source) {
            free(caller);
            free(callee);
            continue;
        }
        const bool x86 = !strcmp(h.cpu, "x86_64");
        if (!x86 &&
            (!strncmp(name, "avx", 3) || !strcmp(name, "msabi_calls"))) {
            case_drop(out, name, "an x86-64 ABI test");
            continue;
        }
        if (!strncmp(name, "avx512", 6) && !cpu_has("avx512bw")) {
            case_drop(out, name, "this host has no AVX-512");
            continue;
        }
        if (!strncmp(name, "avx", 3) && strncmp(name, "avx512", 6) &&
            !cpu_has("avx")) {
            case_drop(out, name, "this host has no AVX");
            continue;
        }
        Array<char *> flags;
        flags.add() = text_dup("-I");
        flags.add() = text_format("%s/%s", dir, name);
        flags_of(caller_source, &flags);
        Case &c = native_case_add(h, o, out, "abi", name, caller, flags, false);
        Array<char *> second;
        c_native_flags(h, o, &second, false);
        second.add() = text_dup("-I");
        second.add() = text_format("%s/%s", dir, name);
        flags_of(callee_source, &second);
        for (int k = 0; k < o.vflags.n; k++)
            second.add() = text_dup(o.vflags.v[k]);
        second.add() = text_dup("callee.c");
        compile_add(&c, second.v, second.n);
        c.xfail = directive_text(caller_source, "vcc-xfail");
        if (!c.xfail && x86)
            c.xfail = directive_text(caller_source, "vcc-xfail-x86");
    }
}

Suite abi_suite = {.name = "abi",
                   .about = "calling-convention tests (src/test/abi), caller "
                            "and callee by vcc, run natively",
                   .collect = collect_abi,
                   .native_c = true};
SuiteRegistration abi_registration(&abi_suite);

} // namespace

} // namespace vtest_suite
