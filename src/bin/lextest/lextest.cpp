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
#include <array>
#include "common/cmdlib.h"
#include <pthread.h>
#ifdef __APPLE__
#include <pthread/qos.h>
#else
#define pthread_set_qos_class_self_np(c, p) ((void)0)
#endif
#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "common/intern.h"
#include "frontend/lex/lex.h"
#include "port/darwin/pmc.h"
#include "port/performance-counters.h"
#include "common/span.h"

static double lextest_clock_seconds(clockid_t c)
{
    timespec ts;

    clock_gettime(c, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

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
    const lex::File *f;
    if (strlen(arg) < sizeof(path) - 8) {
        f = lex::file_get(strcpy(path.data(), arg), strlen(arg));
    } else {
        f = nullptr;
    }
    size_t line = 1, bol = 0, pos = 0;
    char *buf;

    if (!f) {
        fprintf(stderr, "lextest: cannot read %s\n", path.data());
        return 1;
    }
    buf = static_cast<char *>(malloc(f->size + 1));
    for (auto &token : common::vspan(f->tok, f->ntok)) {
        const lex::Token *t = &token;
        size_t l;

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
               !!(t->flags & lex::LEX_TOKEN_FLAG_LINE_START));
    }
    free(buf);
    return 0;
}

static char **lextest_paths;
static size_t *lextest_path_lengths;
static size_t lextest_path_count;
static std::atomic<size_t> lextest_next_file;
static size_t lextest_repetitions =
    1;                       /* bench -r: uncached, every file reps times */
static int lextest_prefetch; /* bench -p: lex_file_prefetch() all files first */
static std::atomic<uint64_t> lextest_total_bytes, lextest_total_tokens;
static std::array<double, 256> lextest_cpu_time;

static void lextest_list_read(const char *list)
{
    FILE *fp = fopen(list, "r");
    std::array<char, 4096> line;
    size_t cap = 0;

    if (!fp) {
        perror(list);
        exit(1);
    }
    while (fgets(line.data(), sizeof(line), fp)) {
        size_t n = strcspn(line.data(), "\n");

        if (!n)
            continue;
        line[n] = 0;
        if (lextest_path_count == cap) {
            if (cap) {
                cap = cap * 2;
            } else {
                cap = 4096;
            }
            lextest_paths = static_cast<char **>(
                realloc(lextest_paths, cap * sizeof(*lextest_paths)));
            lextest_path_lengths = static_cast<size_t *>(realloc(
                lextest_path_lengths, cap * sizeof(*lextest_path_lengths)));
        }
        lextest_path_lengths[lextest_path_count] = n;
        lextest_paths[lextest_path_count] = static_cast<char *>(
            calloc(1, n + 8)); /* lex_file_get hashes by words: path[n + 7] */
        memcpy(lextest_paths[lextest_path_count++], line.data(), n);
    }
    fclose(fp);
}

static void *lextest_worker(void *arg)
{
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    int id = static_cast<int>(reinterpret_cast<intptr_t>(arg));
    double c0 = lextest_clock_seconds(CLOCK_THREAD_CPUTIME_ID);
    uint64_t b = 0, t = 0;
    size_t i;

    while ((i = std::atomic_fetch_add(&lextest_next_file, 1)) <
           lextest_path_count * lextest_repetitions) {
        lex::File u;
        const lex::File *f;
        if (lextest_repetitions > 1) {
            if (lex::file_load_uncached(lextest_paths[i % lextest_path_count],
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
    lextest_cpu_time[static_cast<size_t>(id)] =
        lextest_clock_seconds(CLOCK_THREAD_CPUTIME_ID) - c0;
    std::atomic_fetch_add(&lextest_total_bytes, b);
    std::atomic_fetch_add(&lextest_total_tokens, t);
    return nullptr;
}

static int lextest_bench(int nthr, const char *list)
{
    std::array<pthread_t, 256> th;
    double t0, wall, cpu = 0;

    lextest_list_read(list);
    t0 = lextest_clock_seconds(CLOCK_MONOTONIC);
    if (lextest_prefetch)
        for (size_t i = 0; i < lextest_path_count; i++)
            lex::file_prefetch(lextest_paths[i], lextest_path_lengths[i]);
    for (int i = 0; i < nthr; i++)
        pthread_create(&th[static_cast<size_t>(i)], nullptr, lextest_worker,
                       reinterpret_cast<void *>(static_cast<intptr_t>(i)));
    for (auto entry : common::vspan(th.data(), nthr))
        pthread_join(entry, nullptr);
    wall = lextest_clock_seconds(CLOCK_MONOTONIC) - t0;
    for (int i = 0; i < nthr; i++)
        cpu += lextest_cpu_time[static_cast<size_t>(i)];
    printf("%zu files, %.1f MB, %.2f M tokens, %u identifiers\n",
           lextest_path_count, lextest_total_bytes / 1e6,
           lextest_total_tokens / 1e6, common::intern_count());
    printf("wall %.1f ms with %d threads (%.2f GB/s), cpu %.1f ms (%.2f GB/s "
           "per core)\n",
           wall * 1e3, nthr, lextest_total_bytes / wall / 1e9, cpu * 1e3,
           lextest_total_bytes / cpu / 1e9);
    return 0;
}

/* lexing only: files mapped and faulted in first, scratch and output reused */
static int lextest_core(const char *list, int repetitions)
{
    const char **src;
    size_t *sz, max = 0, bytes = 0, toks = 0;
    void *scratch;
    lex::Token *out;
    double t0, best = 1e9;

    lextest_list_read(list);
    src = static_cast<const char **>(calloc(lextest_path_count, sizeof(*src)));
    sz = static_cast<size_t *>(calloc(lextest_path_count, sizeof(*sz)));
    for (size_t i = 0; i < lextest_path_count; i++) {
        const lex::File *f = lex::file_get(
            lextest_paths[i], lextest_path_lengths[i]); /* maps + warms */

        if (!f)
            continue;
        src[i] = f->src;
        sz[i] = f->size;
        if (sz[i] > max) {
            max = sz[i];
        }
        bytes += sz[i];
    }
    scratch = malloc(lex::scratch_size(max));
    out = static_cast<lex::Token *>(malloc((max + 2) * sizeof(lex::Token)));
    if (getenv("NOINTERN")) {
        lex::identifiers_not_interned = atoi(getenv("NOINTERN"));
    } else {
        lex::identifiers_not_interned = 0;
    }
    int pmc = getenv("PMC") && !pmc_init(getenv("PMC"));
    uint64_t c0[PMC_N], c1[PMC_N], cb[PMC_N] = {0};
    port::Perf vbest = {.ins = ~0ull, .cyc = ~0ull}, v0;
    uint64_t h = 1469598103934665603ull;

    for (int r = 0; r < repetitions; r++) {
        toks = 0;
        if (pmc)
            pmc_read(c0);
        v0 = port::performance_now();
        t0 = lextest_clock_seconds(CLOCK_THREAD_CPUTIME_ID);
        for (size_t i = 0; i < lextest_path_count; i++)
            if (src[i])
                toks += lex::tokenize(src[i], sz[i], out, scratch);
        t0 = lextest_clock_seconds(CLOCK_THREAD_CPUTIME_ID) - t0;
        v0 = port::performance_subtract(port::performance_now(), v0);
        if (v0.ins < vbest.ins) {
            vbest.ins = v0.ins;
        }
        if (v0.cyc < vbest.cyc) {
            vbest.cyc = v0.cyc;
        }
        if (pmc)
            pmc_read(c1);
        if (t0 < best) {
            best = t0;
            for (int j = 0; j < PMC_N; j++)
                cb[j] = c1[j] - c0[j];
        }
    }
    /* untimed: a hash of every token record (bench/vbench.py's correctness check) */
    for (size_t i = 0; i < lextest_path_count; i++)
        if (src[i]) {
            size_t n = lex::tokenize(src[i], sz[i], out, scratch);
            const auto *q = reinterpret_cast<const unsigned char *>(out);

            for (size_t k = 0; k < n * sizeof(lex::Token); k++)
                h = (h ^ q[k]) * 1099511628211ull;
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
    char *buf = nullptr;
    size_t cap = 0, bad = 0, n = 0;

    lextest_list_read(list);
    if (getenv("PREFETCH")) /* through the I/O threads */
        for (size_t i = 0; i < lextest_path_count; i++)
            lex::file_prefetch(lextest_paths[i], lextest_path_lengths[i]);
    for (size_t i = 0; i < lextest_path_count; i++) {
        const lex::File *f =
            lex::file_get(lextest_paths[i], lextest_path_lengths[i]);

        if (!f)
            continue;
        if (cap < f->size + 1)
            buf = static_cast<char *>(realloc(buf, cap = f->size + 1));
        for (uint32_t j = 0; j < f->ntok; j++) {
            const lex::Token *t = &f->tok[j];
            size_t l;

            if (t->kind != lex::LEX_TOKEN_IDENTIFIER)
                continue;
            n++;
            l = lex::token_spell(f->src, t, buf);
            if (!t->id || t->id > common::intern_count() ||
                common::intern_ents[t->id].len != l ||
                memcmp(common::intern_ents[t->id].s, buf, l)) {
                if (bad++ < 10)
                    fprintf(stderr, "%s: token %u '%.*s' has id %u\n",
                            lextest_paths[i], j, static_cast<int>(l), buf,
                            t->id);
            }
        }
    }
    printf("%zu identifiers, %zu bad ids, %u distinct\n", n, bad,
           common::intern_count());
    return bad != 0;
}

enum { OPT_DUMP = 1, OPT_BENCH, OPT_IDCHECK, OPT_CORE, OPT_J, OPT_R, OPT_P };
static const common::cmdlib_option lextest_options[] = {
    {.id = OPT_DUMP,
     .spelling = "dump",
     .metavar = "FILE...",
     .description = "Dump tokens.",
     .attached = false},
    {.id = OPT_BENCH,
     .spelling = "bench",
     .metavar = "LIST",
     .description = "Benchmark the files in LIST.",
     .attached = false},
    {.id = OPT_IDCHECK,
     .spelling = "idcheck",
     .metavar = "LIST",
     .description = "Check identifier spellings.",
     .attached = false},
    {.id = OPT_CORE,
     .spelling = "core",
     .metavar = "LIST",
     .description = "Measure single-core lexing (optional trailing REPS).",
     .attached = false},
    {.id = OPT_J,
     .spelling = "-j",
     .metavar = "N",
     .description = "Benchmark with N threads.",
     .attached = false},
    {.id = OPT_R,
     .spelling = "-r",
     .metavar = "N",
     .description = "Repeat uncached lexing N times.",
     .attached = false},
    {.id = OPT_P,
     .spelling = "-p",
     .metavar = nullptr,
     .description = "Prefetch benchmark inputs.",
     .attached = false},
    {.id = 0,
     .spelling = nullptr,
     .metavar = nullptr,
     .description = nullptr,
     .attached = false}};

int main(int argc, char **argv)
{
    if (common::cmdlib_wants_help(argc, argv)) {
        common::cmdlib_print_help("Usage: lextest COMMAND [OPTIONS] INPUT...",
                                  lextest_options);
        return 0;
    }

    /* P cores: E-core timings are meaningless here */
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    common::intern_init();
    int command =
        common::cmdlib_match(lextest_options, argc - 1, argv + 1, nullptr);
    if (argc >= 3 && command == OPT_DUMP) {
        int rc = 0;

        for (int i = 2; i < argc; i++)
            rc |= lextest_dump(argv[i]);
        return rc;
    }
    if (argc >= 3 && command == OPT_BENCH) {
        int nthr = 8, a = 2;

        for (;;) {
            int option = common::cmdlib_match(lextest_options, argc - a - 1,
                                              argv + a, nullptr);
            if (option == OPT_J)
                nthr = atoi(argv[++a]);
            else if (option == OPT_R)
                lextest_repetitions = static_cast<size_t>(atoi(argv[++a]));
            else if (option == OPT_P)
                lextest_prefetch = 1;
            else
                break;
            a++;
        }
        if (nthr < 1 || nthr > 256 || a >= argc)
            return 2;
        return lextest_bench(nthr, argv[a]);
    }
    if (argc >= 3 && command == OPT_IDCHECK)
        return lextest_identifier_check(argv[2]);
    if (argc >= 3 && command == OPT_CORE) {
        int repetitions;
        if (argc > 3) {
            repetitions = atoi(argv[3]);
        } else {
            repetitions = 5;
        }
        return lextest_core(argv[2], repetitions);
    }
    fprintf(
        stderr,
        "usage: lextest dump FILE... | bench [-j N] LIST | core LIST [REPS]\n");
    return 2;
}
