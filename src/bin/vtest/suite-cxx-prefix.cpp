/*
 * The cxx-prefix suite: -fcxx-prefix=P (the front end stops after P, before the main file, and the
 * rest is analysed against that state) against -include P: for every program of src/test/cxx/run, with
 * P the C headers of the test runtime (src/test/cxx/prefix/system-headers.h), the same exit status,
 * diagnostics and object, byte for byte.  And src/test/cxx/prefix's NAME.cpp on NAME.h: each compiles
 * the same both ways, silently (the stop must not change what its headers declare).
 */
#include "collect.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

void flags_from_directive(const char *source, Array<char *> *flags)
{
    for (const char *directive : {"cxx-run-flags", "cxx-run-vflags"}) {
        char *text = directive_text(source, directive);
        if (!text)
            continue;
        char *rest = text;
        for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
            if (*w)
                flags->add() = text_dup(w);
        free(text);
    }
}

Probe &pair_add(Case *c, const Array<char *> &flags, const char *path,
                const char *prefix)
{
    Array<char *> first;
    Array<char *> second;
    for (int i = 0; i < flags.n; i++) {
        first.add() = flags.v[i];
        second.add() = flags.v[i];
    }
    first.add() = text_dup("-include");
    first.add() = text_dup(prefix);
    second.add() = text_format("-fcxx-prefix=%s", prefix);
    for (Array<char *> *list : {&first, &second}) {
        list->add() = text_dup("-c");
        list->add() = text_dup(path);
        list->add() = text_dup("-o");
    }
    first.add() = text_dup("@OBJECT@");
    second.add() = text_dup("@ALT_OBJECT@");
    Probe &p = probe_add(c, first.v, first.n, nullptr);
    p.alternative.argv = second.v;
    p.alternative.argc = second.n;
    p.checks = check_same_as_alternative;
    p.compare_as_elf =
        true; /* (x86-64's constant-pool labels are numbered by symbol index: .LCPI88_0 or .LCPI4_0) */
    return p;
}

void collect_cxx_prefix(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/cxx/run", h.source_root);
    char *prefix =
        text_format("%s/src/test/cxx/prefix/system-headers.h", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".cpp", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        Array<char *> own;
        flags_from_directive(source, &own);
        bool hosted = false;
        for (int k = 0; k < own.n; k++)
            hosted |= !strcmp(own[k], "-fexceptions");
        Case &c = case_add(out, "cxx-prefix", names[i], path, o, true, false);
        c.cwd = text_dup(h.source_root);
        Array<char *> flags;
        flags.add() = text_dup("v++");
        Array<char *> common;
        cxx_run_flags(h, o, hosted, &common);
        for (int k = 0; k < common.n; k++)
            flags.add() = common[k];
        flags.add() = text_dup("-O1");
        for (int k = 0; k < own.n; k++)
            flags.add() = own[k];
        pair_add(&c, flags, path, prefix);
        free(source);
    }
    char *cases = text_format("%s/src/test/cxx/prefix", h.source_root);
    n = directory_names(cases, ".cpp", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", cases, names[i]);
        char *header = text_dup(path);
        strcpy(header + strlen(header) - 3, "h");
        Case &c = case_add(out, "cxx-prefix", names[i], path, o, true, false);
        c.cwd = text_dup(h.source_root);
        c.id = text_format("cxx-prefix__case-%s", names[i]);
        Array<char *> flags;
        flags.add() = text_dup("v++");
        Array<char *> common;
        cxx_run_flags(h, o, false, &common);
        for (int k = 0; k < common.n; k++)
            flags.add() = common[k];
        pair_add(&c, flags, path, header).checks |= check_exit_matches_errors;
    }
}

Suite cxx_prefix_suite = {.name = "cxx-prefix",
                          .about =
                              "-fcxx-prefix= against -include over "
                              "src/test/cxx/run: status, diagnostics, object",
                          .collect = collect_cxx_prefix,
                          .snapshot = true};
SuiteRegistration cxx_prefix_registration(&cxx_prefix_suite);

} // namespace

} // namespace vtest_suite
