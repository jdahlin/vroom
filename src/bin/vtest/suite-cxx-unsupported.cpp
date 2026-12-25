// The cxx-unsupported suite: what the C++ front end reports for code it has no rules for yet
// (src/test/cxx/unsupported).  Each X.cpp is valid C++ that vcc does not support; -fsyntax-only and
// -c must both fail with status 1 and exactly X.cpp.stderr: the error at the construct with its
// subclause, and the note naming the check in vcc that refused it (its source line compared as N).
// A test's own comment may say `diag-vxx-flags: F` (more flags), `cxx-unsupported: lowering` (only
// -c fails: the analysis accepts it) or `cxx-unsupported: dump` (every refusal, the lines of
// -fcxx-dump=unsupported, is compared).
#include "collect.h"
#include "collector.h"
#include "port/fd.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

void collect_unsupported(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/cxx/unsupported", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".cpp", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        Test &test = collector.test(names[i]).source(path).directory(dir);
        common::vector<char *> flags;
        for (const char *f : std::array<const char *, 8>{
                 "v++", "--target=aarch64-linux-gnu", "-nostdinc", "-x", "c++",
                 "-std=c++20", "-fno-sema2", "-fno-color-diagnostics"})
            flags.push_back(text_dup(f));
        if (char *extra = directive_text(source, "diag-vxx-flags")) {
            char *rest = extra;
            for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
                if (*w)
                    flags.push_back(text_dup(w));
        }
        bool dump = strstr(source, "cxx-unsupported: dump");
        bool lowering = strstr(source, "cxx-unsupported: lowering");
        char *expect = text_format("%s.stderr", path);
        auto modes = std::array<const char *, 2>{"-fsyntax-only", "-c"};
        for (size_t m = 0; m < modes.size(); m++) {
            if (dump && m > 0)
                break;
            if (lowering && m == 0)
                continue;
            common::vector<char *> argv;
            for (int k = 0; k < std::ssize(flags); k++)
                argv.push_back(flags[k]);
            argv.push_back(text_dup(modes[m]));
            if (dump)
                argv.push_back(text_dup("-fcxx-dump=unsupported"));
            if (m == 1) {
                argv.push_back(text_dup("-o"));
                argv.push_back(text_dup(port::NULL_DEVICE));
            }
            argv.push_back(text_dup(names[i]));
            ProbeFormat format = ProbeFormat::Refusal;
            if (dump)
                format = ProbeFormat::RefusalDump;
            test.probe({.argv = {}, .format = format, .expectation = expect});
            for (char *a : argv)
                test.probe_argument(a);
        }
        free(source);
    }
    collector_cases("cxx-unsupported", collector, h, o, out);
}

Suite unsupported_suite = {
    .name = "cxx-unsupported",
    .covers = "src/frontend/cplusplus src/frontend/cplusplus/sema "
              "src/test/cxx/unsupported",
    .about = "what the C++ front end refuses, with the "
             "reason (src/test/cxx/unsupported)",
    .collect = collect_unsupported,
    .snapshot = true};
SuiteRegistration unsupported_registration(&unsupported_suite);

} // namespace

} // namespace vtest_suite
