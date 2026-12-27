/*
 * The cxx-depfile suite: C++ -MD, -MMD and -MD -MP -MT depfiles (src/test/cxx/depfile): v++ -c
 * of tree/src/m.cpp, run from a copy of the tree in a job whose directory is not the process's
 *, must write the depfile expect-MODE.d holds (clang++'s, checked once).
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

struct Mode {
    const char *name;
    std::array<const char *, 4> flags; /* null ends */
};

void collect_depfile(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/cxx/depfile", h.source_root);
    char *path = text_format("%s/tree/src/m.cpp", dir);
    Collector collector;
    Test &test = collector.test("m.cpp").source(path);
    const std::array<Mode, 3> modes = {
        {{.name = "MD", .flags = {"-MD", nullptr, nullptr, nullptr}},
         {.name = "MMD", .flags = {"-MMD", nullptr, nullptr, nullptr}},
         {.name = "MD-MP-MT", .flags = {"-MD", "-MP", "-MT", "target"}}}};
    for (const Mode &m : modes) {
        test.probe({.argv = {"v++", "-x", "c++", "-std=c++17", "-Iinc",
                             "-isystem", "sys", "-include", "forced/f.h"},
                    .format = ProbeFormat::OutputFile,
                    .output_file = "x.d",
                    .expectation = text_format("%s/expect-%s.d", dir, m.name),
                    .copy_directory = text_format("%s/tree", dir)});
        for (const char *f : m.flags)
            if (f)
                test.probe_argument(f);
        for (const char *f : {"-c", "src/m.cpp", "-o", "x.o", "-MF", "x.d"})
            test.probe_argument(f);
    }
    collector_cases("cxx-depfile", collector, h, o, out);
    free(dir);
}

Suite depfile_suite = {
    .name = "cxx-depfile",
    .covers = "src/frontend/cplusplus src/frontend/pp src/test/cxx/depfile",
    .about = "C++ -MD/-MMD/-MP depfiles from another "
             "directory (src/test/cxx/depfile)",
    .collect = collect_depfile,
    .snapshot = true,
    .darwin_gap =
        "T-darwin-vtest: the depfile text differs from clang's on this host"};
SuiteRegistration depfile_registration(&depfile_suite);

} // namespace

} // namespace vtest_suite
