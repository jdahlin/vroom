/*
 * The Rust suites (doc/PLAN-rust.md).
 *
 * rust-run: src/test/rust/run/NAME.rs is compiled by v++ at the level given by
 * -O and run on this host; NAME.expect is, in vtest's
 * format, its exit status (101 after a panic) and output.  A comment
 * `rust-run-level: N` keeps a program to one level: what rustc's debug build
 * checks is checked at -O0 only.
 *
 * rust-fail: src/test/rust/fail/NAME.rs is refused by -fsyntax-only with the
 * diagnostics of NAME.rs.stderr.
 */
#include <array>
#include <stdlib.h>
#include <string.h>

#include "collect.h"
#include "collector.h"

namespace vtest_suite
{

namespace
{

void collect_rust_run(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/rust/run", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".rs", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - strlen(".rs")] = 0;
        size_t length = 0;
        char *source = file_text(path, &length);
        const char *only = directive_text(source, "rust-run-level");
        free(source);
        if (only && !strchr(only, o.level[strlen(o.level) - 1])) {
            collector.drop(text_format("%s: another level's", stem));
            continue;
        }
        Array<char *> argv;
        argv.add() = text_dup("v++");
        argv.add() = text_dup(o.level);
        for (int k = 0; k < o.vflags.n; k++)
            argv.add() = text_dup(o.vflags.v[k]);
        argv.add() = path;
        collector.test(stem)
            .source(path)
            .needs_process()
            .compile(argv)
            .expectation(text_format("%s/%s.expect", dir, stem));
    }
    collector_cases("rust-run", collector, h, o, out);
}

void collect_rust_fail(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/rust/fail", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".rs", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        Test &test = collector.test(names[i]).source(path).directory(dir).probe(
            {.argv = {"v++", "-fsyntax-only"},
             .format = ProbeFormat::Refusal,
             .expectation = text_format("%s.stderr", path)});
        test.probe_argument(names[i]);
    }
    collector_cases("rust-fail", collector, h, o, out);
}

Suite run_suite = {.name = "rust-run",
                   .covers = "src/frontend/rust src/test/rust/run",
                   .about = "Rust programs, built and run (src/test/rust/run)",
                   .collect = collect_rust_run,
                   .native_c = true};
SuiteRegistration run_registration(&run_suite);

Suite fail_suite = {.name = "rust-fail",
                    .covers = "src/frontend/rust src/test/rust/fail",
                    .about = "what the Rust front end refuses "
                             "(src/test/rust/fail)",
                    .collect = collect_rust_fail,
                    .snapshot = true};
SuiteRegistration fail_registration(&fail_suite);

} // namespace

} // namespace vtest_suite
