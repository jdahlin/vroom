/*
 * The embed-search suite: C23 #embed and __has_embed, search order, queries and dependencies
 * (src/test/embed-search).  Each sub/NAME.c is preprocessed (-E -P) and its -M dependencies
 * listed for both Linux targets, with --embed-dir=first --embed-dir=second -Iinclude-only, from
 * the tree's root; the tokens are sub/NAME.expect's, which are clang's (checked when made; the
 * generator and comparison were src/scripts/vcc-embed-search.py).  The two -reject cases must fail
 * with "file not found".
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

void collect_embed_search(const Host &h, const Options &o, Collected *out)
{
    char *root = text_format("%s/src/test/embed-search", h.source_root);
    char *sub = text_format("%s/sub", root);
    char **names = nullptr;
    int n = directory_names(sub, ".c", &names);
    Collector collector;
    const std::array<const char *, 2> targets = {"x86_64-linux-gnu",
                                                 "aarch64-linux-gnu"};
    for (int i = 0; i < n; i++) {
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - 2] = 0;
        char *path = text_format("%s/%s", sub, names[i]);
        Test &test = collector.test(stem).source(path).directory(root);
        bool reject = strstr(stem, "-reject") != nullptr;
        char *expect = text_format("%s/%s.expect", sub, stem);
        char *source = text_format("sub/%s", names[i]);
        for (const char *target : targets) {
            for (int mode = 0; mode < 2; mode++) {
                if (reject && mode)
                    continue;
                common::vector<char *> argv;
                argv.push_back(text_dup("v++"));
                argv.push_back(text_format("--target=%s", target));
                for (const char *f : {"-std=c23", "--embed-dir=first",
                                      "--embed-dir=second", "-Iinclude-only"})
                    argv.push_back(text_dup(f));
                const char *label = "-E -P";
                if (mode) {
                    label = "-M -MT probe.o";
                    for (const char *f : {"-M", "-MT", "probe.o"})
                        argv.push_back(text_dup(f));
                } else {
                    argv.push_back(text_dup("-E"));
                    argv.push_back(text_dup("-P"));
                }
                argv.push_back(text_dup(source));
                if (reject)
                    test.probe({.argv = {},
                                .expectation = "",
                                .checks = check_refused,
                                .error_contains = "file not found"});
                else
                    test.probe(
                        {.argv = {},
                         .format = ProbeFormat::Tokens,
                         .expectation = expect,
                         .section = text_format("%s %s", target, label)});
                for (char *a : argv)
                    test.probe_argument(a);
            }
        }
    }
    collector_cases("embed-search", collector, h, o, out);
}

Suite embed_search_suite = {.name = "embed-search",
                            .covers = "src/test/embed-search",
                            .about = "#embed and __has_embed search order and "
                                     "dependencies (src/test/embed-search)",
                            .collect = collect_embed_search,
                            .snapshot = true};
SuiteRegistration embed_search_registration(&embed_search_suite);

} // namespace

} // namespace vtest_suite
