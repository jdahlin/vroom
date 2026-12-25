/*
 * The abi suite: src/test/abi/NAME (caller.c with main and the checks, callee.c with the functions it calls and
 * the callbacks into the caller), both halves built by vcc for this host and run.  The cross-compiler runs of the
 * old src/scripts/vcc-abi.py (each half by clang and by vcc, four combinations, compared with clang x clang) were
 * checked once: every combination printed what clang x clang printed, and that output is the checked-in
 * caller.expect.  Comments steer a half: `vcc-flags: F`, `vcc-xfail: ITEM` (or `vcc-xfail-x86: ITEM`) in
 * caller.c; a test named avx512* needs AVX-512, avx* AVX, in /proc/cpuinfo.
 */
#include "collect.h"
#include "collector.h"
#include "directive.h"
#include "host-cpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

bool cpu_has(const char *feature)
{
    return host_cpu_has_features(feature);
}

void flags_of(const char *source, common::vector<char *> *flags)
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
                flags->push_back(text_dup(w));
        free(text);
    }
}

void collect_abi(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/abi", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, "", &names);
    Collector collector;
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
            collector.drop(text_format("%s: an x86-64 ABI test", name));
            continue;
        }
        if (!strncmp(name, "avx512", 6) && !cpu_has("avx512bw")) {
            collector.drop(text_format("%s: this host has no AVX-512", name));
            continue;
        }
        if (!strncmp(name, "avx", 3) && strncmp(name, "avx512", 6) &&
            !cpu_has("avx")) {
            collector.drop(text_format("%s: this host has no AVX", name));
            continue;
        }
        DirectiveSpec caller_spec, callee_spec;
        char *directive_error = nullptr;
        if (!directives_parse(caller_source, caller, &caller_spec,
                              &directive_error) ||
            !directives_parse(callee_source, callee, &callee_spec,
                              &directive_error)) {
            fprintf(stderr, "vtest: collection error: %s\n", directive_error);
            exit(2);
        }
        if (char *unmet = directive_unmet(caller_spec, h, o)) {
            collector.drop(text_format("%s: %s", name, unmet));
            continue;
        }
        common::vector<char *> flags;
        flags.push_back(text_dup("-I"));
        flags.push_back(text_format("%s/%s", dir, name));
        flags_of(caller_source, &flags);
        directive_row_flags(caller_spec, 0, &flags);
        Test &test = collector.test(name).source(caller).native({});
        for (char *tag : caller_spec.tags)
            test.tag(tag);
        for (char *f : flags)
            test.native_flag(f);
        common::vector<char *> second;
        second.push_back(text_dup("-I"));
        second.push_back(text_format("%s/%s", dir, name));
        flags_of(callee_source, &second);
        directive_row_flags(callee_spec, 0, &second);
        test.native_source(second, "callee.c");
        char *xfail = directive_text(caller_source, "vcc-xfail");
        if (!xfail && x86)
            xfail = directive_text(caller_source, "vcc-xfail-x86");
        if (!xfail)
            if (const char *bug = directive_xfail(caller_spec, h, o))
                xfail = text_dup(bug);
        if (xfail)
            test.xfail(xfail);
    }
    collector_cases("abi", collector, h, o, out);
}

Suite abi_suite = {.name = "abi",
                   .covers =
                       "src/arch/a64 src/codegen src/frontend/c src/test/abi",
                   .about = "calling-convention tests (src/test/abi), caller "
                            "and callee by vcc, run natively",
                   .collect = collect_abi,
                   .native_c = true};
SuiteRegistration abi_registration(&abi_suite);

} // namespace

} // namespace vtest_suite
