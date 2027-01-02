/*
 * The vir-mutate suite: random mutants of the unit tests (src/test/vir) fed to virtest, which must exit 0 or 1
 * (never crash or hang), alone and with --no-verify.  --set vir-mutate.mutants=N sets how many (default 400; run it
 * with the sanitizer build for the sanitizers' reports, as AGENTS.md says), vir-mutate.seed the seed.  Each mutant
 * is a function of its number and the seed, so a failure names a case that reruns.
 */
#include "../virtest/virtest.h"
#include "port/fd.h"
#include "check.h"
#include "collector.h"
#include "option.h"
#include "random.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

import vir;

namespace vtest_suite
{

namespace
{

struct Source {
    char *text = nullptr;
    size_t length = 0;
};

common::vector<Source> sources;
unsigned long long seed = 1;

const std::array<const char *, 81> words = {"add",
                                            "sub",
                                            "br",
                                            "brif",
                                            "switch",
                                            "ibr",
                                            "asmgoto",
                                            "ret",
                                            "trap",
                                            "call",
                                            "proj",
                                            "param",
                                            "load.8u",
                                            "store.4",
                                            "memcpy",
                                            "va_arg",
                                            "asm",
                                            "b0",
                                            "b1",
                                            "b999",
                                            "v0",
                                            "v1",
                                            "v99",
                                            "$0",
                                            "$7",
                                            "@f",
                                            "@x",
                                            "%s0",
                                            "!0",
                                            "&b1",
                                            ":",
                                            ",",
                                            "(",
                                            ")",
                                            "[",
                                            "]",
                                            "{",
                                            "}",
                                            "..",
                                            "...",
                                            "->",
                                            "=",
                                            "-1",
                                            "0",
                                            "4294967296",
                                            "18446744073709551615",
                                            "99999999999999999999",
                                            "0x1p+0",
                                            "0x1.8p-1074",
                                            "bits:0x7ff0000000000000",
                                            ":i32",
                                            ":i64",
                                            ":f64",
                                            ":ptr",
                                            ":multi",
                                            "nsw",
                                            "exact",
                                            "volatile",
                                            "align 4",
                                            "align 3",
                                            "tag 1",
                                            "likely",
                                            "loop",
                                            "addr",
                                            "slot",
                                            "func",
                                            "sig",
                                            "data",
                                            "extern",
                                            "mem 8 align 8",
                                            "sret",
                                            "none",
                                            "int:int:int:int",
                                            "labels 99",
                                            "outs(",
                                            "ins(",
                                            "clobber(",
                                            "\"",
                                            "\\",
                                            "\n",
                                            "exposure"};

/* the bytes of data[0..*length) edited in place or reallocated */
char *mutate(Random *rng, const Source &src, size_t *length_out)
{
    size_t capacity = src.length * 2 + 4096;
    char *b = static_cast<char *>(malloc(capacity));
    memcpy(b, src.text, src.length);
    size_t n = src.length;
    const std::array<int, 6> counts = {1, 1, 2, 3, 5, 1};
    int edits = counts[rng->below(counts.size())];
    for (int e = 0; e < edits && n; e++) {
        int kind = static_cast<int>(rng->below(7));
        size_t i = rng->below(n);
        if (kind == 0) { /* delete a few bytes */
            size_t k = 1 + rng->below(8);
            if (i + k > n)
                k = n - i;
            memmove(b + i, b + i + k, n - i - k);
            n -= k;
        } else if (kind == 1) {
            b[i] = static_cast<char>(rng->below(256));
        } else if (kind == 2) { /* insert a word */
            const char *w = words[rng->below(words.size())];
            size_t wl = strlen(w);
            if (n + wl + 1 < capacity) {
                memmove(b + i + wl + 1, b + i, n - i);
                memcpy(b + i, w, wl);
                b[i + wl] = ' ';
                n += wl + 1;
            }
        } else if (kind == 3 || kind == 4 ||
                   kind == 6) { /* duplicate, swap or delete a line */
            size_t a = i;
            while (a > 0 && b[a - 1] != '\n')
                a--;
            size_t z = i;
            while (z < n && b[z] != '\n')
                z++;
            if (z < n)
                z++;
            size_t other = rng->below(n);
            while (other > 0 && b[other - 1] != '\n')
                other--;
            size_t other_end = other;
            while (other_end < n && b[other_end] != '\n')
                other_end++;
            if (other_end < n)
                other_end++;
            if (kind == 6) {
                memmove(b + a, b + z, n - z);
                n -= z - a;
            } else if (kind == 3 && n + (z - a) < capacity) {
                memmove(b + other + (z - a), b + other, n - other);
                size_t from = a;
                if (other <= a)
                    from = a + (z - a);
                memcpy(b + other, b + from, z - a);
                n += z - a;
            } else if (kind == 4 && z - a == other_end - other) {
                for (size_t k = 0; k < z - a; k++) {
                    char t = b[a + k];
                    b[a + k] = b[other + k];
                    b[other + k] = t;
                }
            }
        } else if (kind == 5) { /* truncate */
            n = i;
        }
    }
    *length_out = n;
    return b;
}

char *judge_mutant(void *, const Instance &instance)
{
    int index = atoi(instance.value("n"));
    Random rng;
    rng.state = seed * 1000003ULL + static_cast<unsigned long long>(index);
    const Source &src = sources[static_cast<int>(rng.below(sources.size()))];
    bool no_verify = rng.below(2) == 0;
    size_t length = 0;
    char *data = mutate(&rng, src, &length);
    std::array<char, 4096> scratch = {};
    int fd = port::file_temporary("mutant", scratch.data(), scratch.size());
    if (write(fd, data, length) != static_cast<ssize_t>(length))
        return text_dup("cannot write the mutant");
    /* (macOS's /dev/fd/N shares this descriptor's offset, Linux's opens at 0) */
    port::file_seek(fd, 0, SEEK_SET);
    char *path = scratch.data();
    std::array<char *, 4> argv = {const_cast<char *>("virtest"), nullptr,
                                  nullptr, nullptr};
    int argc = 1;
    if (no_verify)
        argv[static_cast<size_t>(argc++)] = const_cast<char *>("--no-verify");
    argv[static_cast<size_t>(argc++)] = path;
    alarm(60);
    Capture capture;
    capture_begin(&capture);
    int status = virtest::run(argc, argv.data());
    char *out = nullptr, *err = nullptr;
    size_t out_length = 0, err_length = 0;
    capture_end(&capture, &out, &out_length, &err, &err_length);
    port::file_temporary_close(fd, scratch.data());
    if (status != 0 && status != 1) {
        const char *mode = "verified";
        if (no_verify)
            mode = "--no-verify";
        return text_format("status %d (%s):\n%.600s", status, mode, err);
    }
    return nullptr;
}

int run_mutate(const Host &h, const Options &o)
{
    char *directory = text_format("%s/src/test/vir", h.source_root);
    const std::array<const char *, 1> suffixes = {".vir"};
    common::vector<char *> files;
    files_below(directory, suffixes.data(), 1, &files);
    for (int i = 0; i < std::ssize(files); i++) {
        char *path = text_format("%s/%s", directory, files[i]);
        Source &s = sources.emplace_back();
        s.text = file_text(path, &s.length);
        if (!s.text) {
            sources.pop_back();
            continue;
        }
        bool expanded = false;
        s.text = vir::diff_form_expand(s.text, &s.length, &expanded);
        /* the unit without its expectation */
        for (size_t k = 0; k + 6 <= s.length; k++)
            if ((k == 0 || s.text[k - 1] == '\n') &&
                !memcmp(s.text + k, "; ---\n", 6)) {
                s.length = k;
                break;
            }
    }
    const long long count = option_int("vir-mutate.mutants");
    seed = static_cast<unsigned long long>(option_int("vir-mutate.seed"));
    Collector collector;
    common::vector<const char *> numbers;
    for (long long i = 0; i < count; i++)
        numbers.push_back(text_format("%lld", i));
    collector.test("mutant").parametrize("n", numbers.data(),
                                         static_cast<int>(numbers.size()));
    return collector_run("vir-mutate", collector, judge_mutant, nullptr, o,
                         true);
}

OptionSpec mutants_option = {.key = "vir-mutate.mutants",
                             .about = "mutants",
                             .minimum = 1,
                             .maximum = 100000000,
                             .initial = "400"};
OptionRegistration mutants_option_registration(&mutants_option);

OptionSpec seed_option = {.key = "vir-mutate.seed",
                          .about = "their seed",
                          .minimum = 0,
                          .maximum = 2147483647000000,
                          .initial = "1"};
OptionRegistration seed_option_registration(&seed_option);

Suite mutate_suite = {
    .name = "vir-mutate",
    .covers = "src/test/vir src/vir",
    .about = "random mutants of the VIR units: virtest never crashes or hangs",
    .run = run_mutate};
SuiteRegistration mutate_registration(&mutate_suite);

} // namespace

} // namespace vtest_suite
