/*
 * lextest: lexer driver.
 *
 *   lextest dump FILE...          tokens in the normalized form lexdiff.py
 *                                 compares with clang -dump-raw-tokens
 *   lextest bench [-j N] [-r R] LIST
 *                                 lex every file in LIST (one path per line)
 *                                 through the token cache with N threads;
 *                                 -r: R times, uncached (for profiling)
 *                                 -p: lex_file_prefetch() every file first
 *   lextest lextest_identifier_check LIST          every identifier's id matches its spelling
 *   lextest core LIST             single thread, files pre-mapped and
 *                                 touched: pure lexing speed of one core
 */
#include <algorithm>
#include <array>
#include "common/hash.h"
#include "common/cmdlib.h"
#include "port/command-line-help.h"
#include "port/clock.h"
#include "port/resources.h"
#include "port/sync.h"
#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "port/intern.h"
#include "frontend/lex/lex.h"
#include "port/darwin/pmc.h"
#include "port/performance-counters.h"
#include "common/span.h"
#include "common/vector.h"

/* llvm::write_escaped, as used by clang's token dump */
static void lextest_stringify(const char *s, size_t n)
{
    for (auto entry : common::vspan(s, n)) {
        auto c = static_cast<unsigned char>(entry);

        if (c == '\\' || c == '"')
            putchar('\\'), putchar(c);
        else if (c == '\t')
            fputs("\\t", stdout);
        else if (c == '\n')
            fputs("\\n", stdout);
        else if (c >= 0x20 && c < 0x7f)
            putchar(c);
        else
            printf("\\%03o", c);
    }
}

static int lextest_dump(const char *arg)
{
    std::array<char, 4096> path = {
        0}; /* padded: lex_file_get reads path[len + 7] */
    const lex::File *f{};
    if (strlen(arg) < sizeof(path) - 8) {
        f = lex::file_get(strcpy(path.data(), arg), strlen(arg));
    } else {
        f = nullptr;
    }
    size_t line = 1, bol = 0, pos = 0;
    char *buf{};

    if (!f) {
        fprintf(stderr, "lextest: cannot read %s\n", path.data());
        return 1;
    }
    buf = static_cast<char *>(malloc(f->size + 1));
    for (const auto &token : common::vspan(f->tok, f->ntok)) {
        const lex::Token *t = &token;
        size_t l{};

        for (; pos < t->off; pos++) {
            char c = f->src[pos];

            if (c == '\n' || (c == '\r' && f->src[pos + 1] != '\n')) {
                line++;
                bol = pos + 1;
            }
        }
        l = lex::token_spell(f->src, t, buf);
        printf("%s\t", lex::token_name(t->kind));
        lextest_stringify(buf, l);
        printf("\t%zu:%zu\t%d\n", line, t->off - bol + 1,
               !!(t->flags & lex::LexTokenFlagLineStart));
    }
    free(buf);
    return 0;
}

static common::vector<char *> lextest_paths;
static common::vector<size_t> lextest_path_lengths;
static std::atomic<size_t> lextest_next_file;
static size_t lextest_repetitions =
    1; /* bench -r: uncached, every file reps times */
static const char *lextest_events; /* core -e: the counters to read */
static int lextest_prefetch; /* bench -p: lex_file_prefetch() all files first */
static std::atomic<uint64_t> lextest_total_bytes, lextest_total_tokens;
static std::array<double, 256> lextest_cpu_time;

static void lextest_list_read(const char *list)
{
    FILE *fp = fopen(list, "r");
    std::array<char, 4096> line;

    if (!fp) {
        perror(list);
        exit(1);
    }
    while (fgets(line.data(), sizeof(line), fp)) {
        size_t n = strcspn(line.data(), "\n");

        if (!n)
            continue;
        line[n] = 0;
        /* lex_file_get hashes by words: path[n + 7] */
        char *path = static_cast<char *>(calloc(1, n + 8));
        memcpy(path, line.data(), n);
        lextest_paths.push_back(path);
        lextest_path_lengths.push_back(n);
    }
    fclose(fp);
}

static void *lextest_worker(void *arg)
{
    port::thread_prefer_interactive();
    int id = static_cast<int>(reinterpret_cast<intptr_t>(arg));
    double c0 = port::thread_cpu_seconds();
    uint64_t b = 0, t = 0;
    size_t i{};

    while ((i = std::atomic_fetch_add(&lextest_next_file, 1)) <
           lextest_paths.size() * lextest_repetitions) {
        lex::File u{};
        const lex::File *f{};
        if (lextest_repetitions > 1) {
            if (lex::file_load_uncached(lextest_paths[i % lextest_paths.size()],
                                        &u)) {
                f = &u;
            } else {
                f = nullptr;
            }
        } else {
            f = lex::file_get(lextest_paths[i], lextest_path_lengths[i]);
        }

        if (f) {
            b += f->size;
            t += f->ntok;
        }
    }
    lextest_cpu_time[static_cast<size_t>(id)] = port::thread_cpu_seconds() - c0;
    std::atomic_fetch_add(&lextest_total_bytes, b);
    std::atomic_fetch_add(&lextest_total_tokens, t);
    return nullptr;
}

static int lextest_bench(int nthr, const char *list)
{
    std::array<port::Thread, 256> th;
    double t0{}, wall{}, cpu = 0;

    lextest_list_read(list);
    t0 = port::clock_seconds();
    if (lextest_prefetch)
        for (size_t i = 0; i < lextest_paths.size(); i++)
            lex::file_prefetch(lextest_paths[i], lextest_path_lengths[i]);
    for (int i = 0; i < nthr; i++)
        port::thread_start(&th[static_cast<size_t>(i)], 0, false,
                           lextest_worker,
                           reinterpret_cast<void *>(static_cast<intptr_t>(i)));
    for (auto entry : common::vspan(th.data(), nthr))
        port::thread_join(entry);
    wall = port::clock_seconds() - t0;
    for (int i = 0; i < nthr; i++)
        cpu += lextest_cpu_time[static_cast<size_t>(i)];
    printf("%u files, %.1f MB, %.2f M tokens, %u identifiers\n",
           lextest_paths.size(), lextest_total_bytes / 1e6,
           lextest_total_tokens / 1e6, port::intern_count());
    printf("wall %.1f ms with %d threads (%.2f GB/s), cpu %.1f ms (%.2f GB/s "
           "per core)\n",
           wall * 1e3, nthr, lextest_total_bytes / wall / 1e9, cpu * 1e3,
           lextest_total_bytes / cpu / 1e9);
    return 0;
}

/* lexing only: files mapped and faulted in first, scratch and output reused */
static int lextest_core(const char *list, int repetitions)
{
    const char **src{};
    size_t *sz{}, max = 0, bytes = 0, toks = 0;
    void *scratch{};
    lex::Token *out{};
    double t0{}, best = 1e9;

    lextest_list_read(list);
    src =
        static_cast<const char **>(calloc(lextest_paths.size(), sizeof(*src)));
    sz = static_cast<size_t *>(calloc(lextest_paths.size(), sizeof(*sz)));
    for (size_t i = 0; i < lextest_paths.size(); i++) {
        const lex::File *f = lex::file_get(
            lextest_paths[i], lextest_path_lengths[i]); /* maps + warms */

        if (!f)
            continue;
        src[i] = f->src;
        sz[i] = f->size;
        max = std::max(sz[i], max);
        bytes += sz[i];
    }
    scratch = malloc(lex::scratch_size(max));
    out = static_cast<lex::Token *>(malloc((max + 2) * sizeof(lex::Token)));
    int pmc = lextest_events && !pmc_init(lextest_events);
    uint64_t c0[PmcN], c1[PmcN], cb[PmcN] = {0};
    port::Perf vbest = {.ins = ~0ull, .cyc = ~0ull}, v0;
    uint64_t h = common::fnv1a_seed;

    for (int r = 0; r < repetitions; r++) {
        toks = 0;
        if (pmc)
            pmc_read(c0);
        v0 = port::performance_now();
        t0 = port::thread_cpu_seconds();
        for (size_t i = 0; i < lextest_paths.size(); i++)
            if (src[i])
                toks += lex::tokenize(src[i], sz[i], out, scratch);
        t0 = port::thread_cpu_seconds() - t0;
        v0 = port::performance_subtract(port::performance_now(), v0);
        vbest.ins = std::min(v0.ins, vbest.ins);
        vbest.cyc = std::min(v0.cyc, vbest.cyc);
        if (pmc)
            pmc_read(c1);
        if (t0 < best) {
            best = t0;
            for (int j = 0; j < PmcN; j++)
                cb[j] = c1[j] - c0[j];
        }
    }
    /* untimed: a hash of every token record (src/scripts/vbench.py's correctness check) */
    for (size_t i = 0; i < lextest_paths.size(); i++)
        if (src[i]) {
            size_t n = lex::tokenize(src[i], sz[i], out, scratch);
            h = common::hash_fnv1a(out, n * sizeof(lex::Token), h);
        }
    printf("%.1f MB, %.2f M tokens: best of %d %.1f ms = %.2f GB/s, %.1f "
           "ns/token\n",
           bytes / 1e6, toks / 1e6, repetitions, best * 1e3, bytes / best / 1e9,
           best * 1e9 / toks);
    printf("perf: %llu instructions, %llu cycles (min of %d passes)\nhash: "
           "%016llx\n",
           static_cast<unsigned long long>(vbest.ins),
           static_cast<unsigned long long>(vbest.cyc), repetitions,
           static_cast<unsigned long long>(h));
    if (pmc)
        for (int j = 0; j < pmc_n; j++)
            printf("  %-28s %14llu  %8.3f /token  %8.4f /byte\n", pmc_names[j],
                   static_cast<unsigned long long>(cb[j]),
                   static_cast<double>(cb[j]) / toks,
                   static_cast<double>(cb[j]) / bytes);
    return 0;
}

/* every identifier's id spells the identifier: same spelling <=> same id */
static int lextest_identifier_check(const char *list)
{
    common::vector<char> spelled;
    size_t bad = 0, n = 0;

    lextest_list_read(list);
    if (lextest_prefetch) /* through the I/O threads */
        for (size_t i = 0; i < lextest_paths.size(); i++)
            lex::file_prefetch(lextest_paths[i], lextest_path_lengths[i]);
    for (size_t i = 0; i < lextest_paths.size(); i++) {
        const lex::File *f =
            lex::file_get(lextest_paths[i], lextest_path_lengths[i]);

        if (!f)
            continue;
        spelled.resize_for_overwrite(f->size + 1);
        char *buf = spelled.data();
        for (uint32_t j = 0; j < f->ntok; j++) {
            const lex::Token *t = &f->tok[j];
            size_t l{};

            if (t->kind != lex::LexTokenIdentifier)
                continue;
            n++;
            l = lex::token_spell(f->src, t, buf);
            if (!t->id || t->id > port::intern_count() ||
                port::intern_ents[t->id].len != l ||
                memcmp(port::intern_ents[t->id].s, buf, l)) {
                if (bad++ < 10)
                    fprintf(stderr, "%s: token %u '%.*s' has id %u\n",
                            lextest_paths[i], j, static_cast<int>(l), buf,
                            t->id);
            }
        }
    }
    printf("%zu identifiers, %zu bad ids, %u distinct\n", n, bad,
           port::intern_count());
    return bad != 0;
}

static constexpr int OptDump = 1, OptBench = 2, OptIdcheck = 3, OptCore = 4,
                     OptJ = 5, OptR = 6, OptP = 7, OptE = 8, OptN = 9;
static constexpr common::CmdlibOption lextest_options[] = {
    {.id = OptDump,
     .spelling = "dump",
     .metavar = "FILE...",
     .description = "Dump tokens.",
     .attached = false},
    {.id = OptBench,
     .spelling = "bench",
     .metavar = "LIST",
     .description = "Benchmark the files in LIST.",
     .attached = false},
    {.id = OptIdcheck,
     .spelling = "idcheck",
     .metavar = "LIST",
     .description = "Check identifier spellings.",
     .attached = false},
    {.id = OptCore,
     .spelling = "core",
     .metavar = "LIST",
     .description = "Measure single-core lexing (optional trailing REPS).",
     .attached = false},
    {.id = OptJ,
     .spelling = "-j",
     .metavar = "N",
     .description = "Benchmark with N threads.",
     .attached = false},
    {.id = OptR,
     .spelling = "-r",
     .metavar = "N",
     .description = "Repeat uncached lexing N times.",
     .attached = false},
    {.id = OptP,
     .spelling = "-p",
     .metavar = nullptr,
     .description = "Prefetch benchmark inputs.",
     .attached = false},
    {.id = OptE,
     .spelling = "-e",
     .metavar = "EVENT,...",
     .description = "core: read these counters of the CPU.",
     .attached = false},
    {.id = OptN,
     .spelling = "-n",
     .metavar = nullptr,
     .description = "core: do not intern identifiers.",
     .attached = false},
    {.id = 0,
     .spelling = nullptr,
     .metavar = nullptr,
     .description = nullptr,
     .attached = false}};

int main(int argc, char **argv)
{
    if (common::cmdlib_wants_help(argc, argv)) {
        port::cmdlib_print_help("Usage: lextest COMMAND [OPTIONS] INPUT...",
                                lextest_options);
        return 0;
    }

    /* P cores: E-core timings are meaningless here */
    port::thread_prefer_interactive();
    port::intern_init();
    int command =
        common::cmdlib_match(lextest_options, argc - 1, argv + 1, nullptr);
    if (argc >= 3 && command == OptDump) {
        int rc = 0;

        for (int i = 2; i < argc; i++)
            rc |= lextest_dump(argv[i]);
        return rc;
    }
    if (argc >= 3 && command == OptBench) {
        int nthr = 8, a = 2;

        for (;;) {
            int option = common::cmdlib_match(lextest_options, argc - a - 1,
                                              argv + a, nullptr);
            if (option == OptJ)
                nthr = atoi(argv[++a]);
            else if (option == OptR)
                lextest_repetitions = static_cast<size_t>(atoi(argv[++a]));
            else if (option == OptP)
                lextest_prefetch = 1;
            else
                break;
            a++;
        }
        if (nthr < 1 || nthr > 256 || a >= argc)
            return 2;
        return lextest_bench(nthr, argv[a]);
    }
    if (argc >= 3 && command == OptIdcheck) {
        int a = 2;
        if (argc > 3 && !strcmp(argv[a], "-p"))
            lextest_prefetch = 1, a++;
        return lextest_identifier_check(argv[a]);
    }
    if (argc >= 3 && command == OptCore) {
        int a = 2;
        for (; a + 1 < argc; a++) {
            if (!strcmp(argv[a], "-n"))
                lex::identifiers_not_interned = 1;
            else if (!strcmp(argv[a], "-e"))
                lextest_events = argv[++a];
            else
                break;
        }
        if (a >= argc)
            return 2;
        int repetitions = 5;
        if (a + 1 < argc)
            repetitions = atoi(argv[a + 1]);
        return lextest_core(argv[a], repetitions);
    }
    fprintf(
        stderr,
        "usage: lextest dump FILE... | bench [-j N] LIST | core LIST [REPS]\n");
    return 2;
}
