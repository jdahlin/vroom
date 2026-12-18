/*
 * The pic suite: GOT and TLS use per code model (src/test/pic), as clang -c gives it: for every
 * C and C++ file, under each of -fno-pic, -fPIE, -fPIC, -fpie, -fpic and the default (and the
 * -fvisibility=, -fvisibility-inlines-hidden and -ftls-model= variants of the files that name
 * them), the GOT and TLS relocations and the type, binding and visibility of the symbols
 * (snapshot-elf.cpp) must be NAME.expect's, which came from clang's objects.  const-reloc.c
 * also keeps the section and write permission of each data symbol (const-reloc.sections): an
 * absolute pointer in .rodata prevents a PIE link.
 */
#include "collect.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

void words_split(Array<char *> *out, const char *text)
{
    char *copy = text_dup(text);
    char *rest = copy;
    for (char *w = nullptr; (w = strsep(&rest, " "));)
        if (*w)
            out->add() = text_dup(w);
}

void collect_pic(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/pic", h.source_root);
    const std::array<const char *, 4> visibilities = {"hidden", "protected",
                                                      "default", "internal"};
    const std::array<const char *, 3> bases = {"-fPIC", "-fPIE", "-fno-pic"};
    const std::array<const char *, 4> tls_models = {
        "global-dynamic", "local-dynamic", "initial-exec", "local-exec"};
    for (int pass = 0; pass < 2; pass++) {
        char **names = nullptr;
        const char *suffix = ".c";
        if (pass)
            suffix = ".cpp";
        int n = directory_names(dir, suffix, &names);
        for (int i = 0; i < n; i++) {
            bool cxx = pass != 0;
            char *path = text_format("%s/%s", dir, names[i]);
            Case &c = case_add(out, "pic", names[i], path, o, true);
            for (char *p = c.id; *p; p++)
                if (*p == '.')
                    *p = '_';
            Array<char *> modes;
            for (const char *m :
                 {"-fno-pic", "-fPIE", "-fPIC", "-fpie", "-fpic", ""})
                modes.add() = text_dup(m);
            if (strstr(names[i], "tls")) {
                for (const char *b : {"-fPIC", "-fno-pic"})
                    for (const char *m : tls_models)
                        modes.add() = text_format("%s -ftls-model=%s", b, m);
            } else if (cxx || !strncmp(names[i], "visibility", 10)) {
                for (const char *b : bases)
                    for (const char *v : visibilities)
                        modes.add() = text_format("%s -fvisibility=%s", b, v);
                if (cxx) {
                    for (const char *b : {"-fPIC", "-fno-pic"})
                        for (const char *v :
                             {"", " -fvisibility=hidden",
                              " -fno-visibility-inlines-hidden"})
                            modes.add() = text_format(
                                "%s -fvisibility-inlines-hidden%s", b, v);
                }
            }
            for (int m = 0; m < modes.n; m++) {
                Array<char *> argv;
                argv.add() = text_dup("v++");
                if (cxx) {
                    argv.add() = text_dup("-x");
                    argv.add() = text_dup("c++");
                }
                argv.add() = text_dup("--target=aarch64-linux-gnu");
                if (cxx)
                    argv.add() = text_dup("-O0");
                else
                    argv.add() = text_dup("-O2");
                argv.add() = text_dup("-c");
                argv.add() = text_dup(names[i]);
                words_split(&argv, modes[m]);
                if (cxx)
                    argv.add() = text_dup("-std=c++20");
                argv.add() = text_dup("-o");
                argv.add() = text_dup("@OBJECT@");
                Probe &p = probe_add(&c, argv.v, argv.n, c.expect_path);
                p.format = ProbeFormat::ElfSummary;
                p.output_file = text_dup("@OBJECT@");
                if (*modes[m])
                    p.section = text_dup(modes[m]);
                else
                    p.section = text_dup("(default)");
            }
        }
    }
    /* the section of each data symbol of const-reloc.c: both targets, each model, with and without -fdata-sections */
    char *source = text_format("%s/const-reloc.c", dir);
    char *expect = text_format("%s/const-reloc.sections", dir);
    Case &c = case_add(out, "pic", "const-reloc.c/sections", source, o, true);
    c.id = text_dup("pic__const-reloc_sections");
    c.expect_path = expect;
    for (const char *target : {"aarch64-linux-gnu", "x86_64-linux-gnu"})
        for (const char *model : {"-fno-pic", "-fPIE", "-fPIC"})
            for (int data = 0; data < 2; data++) {
                Array<char *> argv;
                argv.add() = text_dup("v++");
                argv.add() = text_format("--target=%s", target);
                argv.add() = text_dup("-O2");
                argv.add() = text_dup(model);
                if (data)
                    argv.add() = text_dup("-fdata-sections");
                argv.add() = text_dup("-c");
                argv.add() = text_dup("const-reloc.c");
                argv.add() = text_dup("-o");
                argv.add() = text_dup("@OBJECT@");
                Probe &p = probe_add(&c, argv.v, argv.n, expect);
                p.format = ProbeFormat::ObjectSections;
                p.output_file = text_dup("@OBJECT@");
                p.section = text_format("%s %s %d", target, model, data);
            }
    free(dir);
}

Suite pic_suite = {
    .name = "pic",
    .covers = "src/ld src/test/pic",
    .about =
        "GOT and TLS relocations and symbols per code model (src/test/pic)",
    .collect = collect_pic,
    .snapshot = true};
SuiteRegistration pic_registration(&pic_suite);

} // namespace

} // namespace vtest_suite
