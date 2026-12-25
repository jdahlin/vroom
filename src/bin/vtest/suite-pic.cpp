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
#include "collector.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

void words_split(common::vector<char *> *out, const char *text)
{
    char *copy = text_dup(text);
    char *rest = copy;
    for (char *w = nullptr; (w = strsep(&rest, " "));)
        if (*w)
            out->push_back(text_dup(w));
}

void collect_pic(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/pic", h.source_root);
    Collector collector;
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
            Test &test = collector.test(names[i]).source(path);
            common::vector<char *> modes;
            for (const char *m :
                 {"-fno-pic", "-fPIE", "-fPIC", "-fpie", "-fpic", ""})
                modes.push_back(text_dup(m));
            if (strstr(names[i], "tls")) {
                for (const char *b : {"-fPIC", "-fno-pic"})
                    for (const char *m : tls_models)
                        modes.push_back(text_format("%s -ftls-model=%s", b, m));
            } else if (cxx || !strncmp(names[i], "visibility", 10)) {
                for (const char *b : bases)
                    for (const char *v : visibilities)
                        modes.push_back(
                            text_format("%s -fvisibility=%s", b, v));
                if (cxx) {
                    for (const char *b : {"-fPIC", "-fno-pic"})
                        for (const char *v :
                             {"", " -fvisibility=hidden",
                              " -fno-visibility-inlines-hidden"})
                            modes.push_back(text_format(
                                "%s -fvisibility-inlines-hidden%s", b, v));
                }
            }
            for (int m = 0; m < std::ssize(modes); m++) {
                common::vector<char *> argv;
                if (cxx) {
                    argv.push_back(text_dup("-x"));
                    argv.push_back(text_dup("c++"));
                }
                argv.push_back(text_dup("--target=aarch64-linux-gnu"));
                if (cxx)
                    argv.push_back(text_dup("-O0"));
                else
                    argv.push_back(text_dup("-O2"));
                argv.push_back(text_dup("-c"));
                argv.push_back(text_dup(names[i]));
                words_split(&argv, modes[m]);
                if (cxx)
                    argv.push_back(text_dup("-std=c++20"));
                argv.push_back(text_dup("-o"));
                argv.push_back(text_dup("@OBJECT@"));
                const char *section = modes[m];
                if (!*section)
                    section = "(default)";
                test.probe({.argv = {},
                            .format = ProbeFormat::ElfSummary,
                            .output_file = "@OBJECT@",
                            .section = section});
                test.probe_argument("v++");
                for (char *a : argv)
                    test.probe_argument(a);
            }
        }
    }
    /* the section of each data symbol of const-reloc.c: both targets, each model, with and without -fdata-sections */
    char *source = text_format("%s/const-reloc.c", dir);
    char *expect = text_format("%s/const-reloc.sections", dir);
    Test &sections = collector.test("const-reloc.c/sections")
                         .source(source)
                         .expectation(expect);
    for (const char *target : {"aarch64-linux-gnu", "x86_64-linux-gnu"})
        for (const char *model : {"-fno-pic", "-fPIE", "-fPIC"})
            for (int data = 0; data < 2; data++) {
                common::vector<char *> argv;
                argv.push_back(text_dup("v++"));
                argv.push_back(text_format("--target=%s", target));
                argv.push_back(text_dup("-O2"));
                argv.push_back(text_dup(model));
                if (data)
                    argv.push_back(text_dup("-fdata-sections"));
                for (const char *a : {"-c", "const-reloc.c", "-o", "@OBJECT@"})
                    argv.push_back(text_dup(a));
                sections.probe(
                    {.argv = {},
                     .format = ProbeFormat::ObjectSections,
                     .output_file = "@OBJECT@",
                     .section = text_format("%s %s %d", target, model, data)});
                for (char *a : argv)
                    sections.probe_argument(a);
            }
    collector_cases("pic", collector, h, o, out);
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
