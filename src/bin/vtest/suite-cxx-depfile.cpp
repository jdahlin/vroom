/*
 * The cxx-depfile suite: C++ -MD, -MMD and -MD -MP -MT depfiles (src/test/cxx/depfile): vpp -c
 * of tree/src/m.cpp, run from a copy of the tree in a job whose directory is not the process's
 * (as vccd runs a client's job), must write the depfile expect-MODE.d holds (clang++'s, checked once).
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

struct Mode {
    const char *name;
    std::array<const char *, 4> flags; /* null ends */
};

void collect_depfile(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/cxx/depfile", h.source_root);
    char *path = text_format("%s/tree/src/m.cpp", dir);
    Case &c = case_add(out, "cxx-depfile", "m.cpp", path, o, true);
    const std::array<Mode, 3> modes = {
        {{.name = "MD", .flags = {"-MD", nullptr, nullptr, nullptr}},
         {.name = "MMD", .flags = {"-MMD", nullptr, nullptr, nullptr}},
         {.name = "MD-MP-MT", .flags = {"-MD", "-MP", "-MT", "target"}}}};
    for (const Mode &m : modes) {
        Array<char *> argv;
        for (const char *f : {"vpp", "-x", "c++", "-std=c++17", "-Iinc",
                              "-isystem", "sys", "-include", "forced/f.h"})
            argv.add() = text_dup(f);
        for (const char *f : m.flags)
            if (f)
                argv.add() = text_dup(f);
        for (const char *f : {"-c", "src/m.cpp", "-o", "x.o", "-MF", "x.d"})
            argv.add() = text_dup(f);
        char *expect = text_format("%s/expect-%s.d", dir, m.name);
        Probe &p = probe_add(&c, argv.v, argv.n, expect);
        p.format = ProbeFormat::OutputFile;
        p.output_file = text_dup("x.d");
        p.copy_directory = text_format("%s/tree", dir);
    }
    free(dir);
}

Suite depfile_suite = {.name = "cxx-depfile",
                       .about = "C++ -MD/-MMD/-MP depfiles from another "
                                "directory (src/test/cxx/depfile)",
                       .collect = collect_depfile,
                       .snapshot = true};
SuiteRegistration depfile_registration(&depfile_suite);

} // namespace

} // namespace vtest_suite
