/*
 * tokcmp.c: --cmp, comparing our -E output with clang's token by token, and --vcc-tokhash, a hash of
 * the token stream the parser sees.  Test aids for bench/vcc-diff.py and the parity runs, not part of
 * the product.
 *
 * The comparison lexes both sides with vcc's own lexer and compares kind and spelling, so spacing and
 * line markers do not count; the first difference is shown and the status is 1 (2 when the reference
 * cannot be opened).  The reference's token-stream hash is kept in REF.i.th, keyed by the reference's
 * size and mtime: when ours hashes the same, the reference is not read again (VPP_CMP_NOCACHE=1
 * compares in full).  The cache file is written through a temporary name and renamed, so parallel
 * runs are safe.  Lexing here turns identifier interning off (lex_identifiers_not_interned) because
 * the token copies are freed: do not keep pointers into them.  The token hash covers kind, spacing
 * flags, location, spelling and the file names (VPP_TOKCOUNT=1 only counts).
 */
#include <array>
#include "port/fd.h"
#include "common/literal.h"
#include "driver-internal.h"
#include "common/span.h"

#ifdef __APPLE__
#define ST_MTIME_NS(st)                                                        \
    ((unsigned long long)(st)->st_mtimespec.tv_sec * 1000000000ull +           \
     (unsigned long long)(st)->st_mtimespec.tv_nsec)
#else
#define ST_MTIME_NS(st)                                                        \
    ((unsigned long long)(st)->st_mtim.tv_sec * 1000000000ull +                \
     (unsigned long long)(st)->st_mtim.tv_nsec)
#endif

namespace driver
{

/* the tokens of a file (whole, zero padded), lexed */
static lex::File tokens_lex_string(const char *s, size_t n)
{
    lex::File f = {.path = nullptr};
    char *src =
        static_cast<char *>(mmap(nullptr, n + 4096, PROT_READ | PROT_WRITE,
                                 MAP_PRIVATE | MAP_ANON, -1, 0));
    auto *tok = static_cast<lex::Token *>(
        mmap(nullptr, (n + 2) * sizeof(lex::Token), PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANON, -1, 0));
    size_t sn = lex::scratch_size(n) + 4096;
    void *scr = mmap(nullptr, sn, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANON, -1, 0);

    memcpy(src, s, n);
    f.src = src;
    f.size = static_cast<uint32_t>(n);
    f.ntok = lex::tokenize(src, n, tok, scr);
    f.tok = tok;
    munmap(scr, sn);
    return f;
}

static void tokens_lex_free(lex::File *f)
{
    munmap(const_cast<void *>(static_cast<const void *>(f->src)),
           f->size + 4096);
    munmap(const_cast<void *>(static_cast<const void *>(f->tok)),
           (f->size + 2) * sizeof(lex::Token));
}

static size_t tokens_spelling_get(const lex::File *f, const lex::Token *t,
                                  char *b)
{
    if (t->flags & lex::LexTokenFlagSpliced)
        return lex::token_spell(f->src, t, b);
    memcpy(b, f->src + t->off, t->len);
    return t->len;
}

static unsigned tokens_line_number(const lex::File *f, uint32_t off)
{
    unsigned l = 1;

    for (auto entry : common::vspan(f->src, off))
        l += entry == '\n';
    return l;
}

static void tokens_context_print(const char *what, const lex::File *f,
                                 uint32_t i)
{
    uint32_t a = i > 12 ? i - 12 : 0, e = i + 12 < f->ntok ? i + 12 : f->ntok;
    char b[1 << 16];

    fprintf(stderr, "%s (line %u):", what,
            i < f->ntok ? driver::tokens_line_number(f, f->tok[i].off) : 0);
    for (uint32_t k = a; k < e; k++) {
        size_t n = driver::tokens_spelling_get(f, &f->tok[k], b);

        int selected;
        if (n > 200) {
            selected = 200;
        } else {
            selected = static_cast<int>(n);
        }
        fprintf(stderr, k == i ? " >>>%.*s<<<" : " %.*s", selected, b);
    }
    fputc('\n', stderr);
}

static int tokens_compare_buffers(const lex::File *pa, const lex::File *pb,
                                  char *ba, char *bb);

/* XXH3 of a token stream: per token the kind, the clean spelling's length and
 * the spelling (what driver_tokens_compare_buffers compares) */
static uint64_t tokens_hash(const lex::File *f)
{
    size_t cap = static_cast<size_t>(f->size) +
                 static_cast<size_t>(f->ntok) * 5 + 64,
           n = 0;
    auto *b = static_cast<unsigned char *>(mmap(
        nullptr, cap, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0));
    uint64_t h;

    for (auto &token : common::vspan(f->tok, f->ntok)) {
        const lex::Token *t = &token;
        size_t l;

        if (n + 5 + t->len + 64 >
            cap) /* a clean spelling is never longer than the raw one */
            break;
        b[n] = static_cast<unsigned char>(t->kind);
        l = driver::tokens_spelling_get(f, t,
                                        reinterpret_cast<char *>(b) + n + 5);
        auto length = static_cast<uint32_t>(l);
        memcpy(b + n + 1, &length, sizeof length);
        n += 5 + l;
    }
    h = common::digest_xxh3(b, n) ^ f->ntok;
    munmap(b, cap);
    return h;
}

/* REF.i.th: "size mtime_ns ntok hash" of REF.i's token stream, so a run that
 * matches lexes only our side; written on the first compare of a REF.i */
static int tokens_hash_cache_read(const char *refpath, const port::FileStat *st,
                                  uint64_t *h)
{
    char path[4096], b[128];
    unsigned long long sz, mt, nt, hv;
    ptrdiff_t r;

    snprintf(path, sizeof(path), "%s.th", refpath);
    common::AutoFd fd =
        port::fd_open(path, port::OPEN_READ | port::OPEN_CLOEXEC);
    if (fd < 0)
        return 0;
    r = port::fd_read(fd, b, sizeof(b) - 1);
    fd.close();
    if (r <= 0)
        return 0;
    b[r] = 0;
    if (sscanf(b, "%llu %llu %llu %llx", &sz, &mt, &nt, &hv) != 4 ||
        sz != static_cast<unsigned long long>(st->st_size) ||
        mt != ST_MTIME_NS(st))
        return 0;
    *h = hv;
    return 1;
}

static void tokens_hash_cache_write(const char *refpath,
                                    const port::FileStat *st, uint32_t ntok,
                                    uint64_t h)
{
    char path[4096], tmp[4200], b[128];
    int fd, n;

    snprintf(path, sizeof(path), "%s.th", refpath);
    snprintf(tmp, sizeof(tmp), "%s.%d.%p", path, port::process_id(),
             static_cast<void *>(&fd));
    n = snprintf(b, sizeof(b), "%llu %llu %u %016llx\n",
                 static_cast<unsigned long long>(st->st_size), ST_MTIME_NS(st),
                 ntok, static_cast<unsigned long long>(h));
    fd = port::fd_open(tmp,
                       port::OPEN_WRITE | port::OPEN_CREATE | port::OPEN_TRUNC |
                           port::OPEN_CLOEXEC,
                       0666);
    if (fd < 0)
        return;
    if (port::fd_write(fd, b, static_cast<size_t>(n)) == n &&
        !port::fd_close(fd))
        rename(tmp, path);
    else
        port::path_remove(tmp);
}

int tokens_compare(const char *ours, size_t on, const char *refpath)
{
    common::intern_init();
    common::AutoFd fd = port::fd_open(refpath, port::OPEN_READ);
    port::FileStat st;
    lex::File A, B;
    static thread_local char *ba, *bb;
    uint64_t rh = 0;
    int r, cached;

    if (fd < 0 || port::fd_stat(fd, &st)) {
        perror(refpath);
        return 2;
    }
    if (!ba) {
        ba = static_cast<char *>(malloc(1 << 20));
        bb = static_cast<char *>(malloc(1 << 20));
    }
    lex::identifiers_not_interned =
        1; /* the copies are freed: nothing may point into them */
    A = driver::tokens_lex_string(ours, on);
    /* VPP_CMP_NOCACHE=1: always lex and compare the reference */
    cached = !getenv("VPP_CMP_NOCACHE") &&
             driver::tokens_hash_cache_read(refpath, &st, &rh);
    if (cached && driver::tokens_hash(&A) == rh) {
        lex::identifiers_not_interned = 0;
        printf("same: %u tokens\n", A.ntok);
        driver::tokens_lex_free(&A);
        return 0;
    }
    {
        char *m = static_cast<char *>(mmap(nullptr,
                                           static_cast<size_t>(st.st_size) + 1,
                                           PROT_READ, MAP_PRIVATE, fd, 0));

        fd.close();
        B = driver::tokens_lex_string(m, static_cast<size_t>(st.st_size));
        lex::identifiers_not_interned = 0;
        munmap(m, static_cast<size_t>(st.st_size) + 1);
    }
    if (!cached)
        driver::tokens_hash_cache_write(refpath, &st, B.ntok,
                                        driver::tokens_hash(&B));
    r = driver::tokens_compare_buffers(&A, &B, ba, bb);
    driver::tokens_lex_free(&A);
    driver::tokens_lex_free(&B);
    return r;
}

static int tokens_compare_buffers(const lex::File *pa, const lex::File *pb,
                                  char *ba, char *bb)
{
    const lex::File A = *pa, B = *pb;

    for (uint32_t i = 0;; i++) {
        const lex::Token *x = &A.tok[i], *y = &B.tok[i];
        size_t nx, ny;

        if (i == A.ntok || i == B.ntok) {
            if (A.ntok == B.ntok) {
                printf("same: %u tokens\n", A.ntok);
                return 0;
            }
            printf("length differs: ours %u, clang %u tokens\n", A.ntok,
                   B.ntok);
            driver::tokens_context_print("ours ", &A, i);
            driver::tokens_context_print("clang", &B, i);
            return 1;
        }
        nx = driver::tokens_spelling_get(&A, x, ba);
        ny = driver::tokens_spelling_get(&B, y, bb);
        if (x->kind != y->kind || nx != ny || memcmp(ba, bb, nx)) {
            printf("token %u differs\n", i);
            driver::tokens_context_print("ours ", &A, i);
            driver::tokens_context_print("clang", &B, i);
            return 1;
        }
    }
}

/* --vcc-tokhash: a hash of what pp_token_next hands the parser */
VPRIV void tokens_hash_run(driver::Job *job, pp::Context *p,
                           const driver::Environment *env)
{
    {
        /* a hash of what pp_token_next hands the parser: kind, SOL/SPACE, spelling, id, file:line:col, sys */
        uint64_t h = 1469598103934665603ull;
        unsigned long n = 0;
        char tmp[1 << 16], line[64];
        std::array<const char *, 4096> fn;
        size_t nf;
        pp::Ptok t;
        const int count_only = getenv("VPP_TOKCOUNT") != nullptr;

#define DRIVER_TOKENS_HASH_BYTES(ptr, len)                                     \
    do {                                                                       \
        const unsigned char *q_ = (const unsigned char *)(ptr);                \
        for (size_t k_ = 0; k_ < (size_t)(len); k_++)                          \
            h = (h ^ q_[k_]) * 1099511628211ull;                               \
    } while (0)
        for (;;) {
            const char *sp;
            size_t sl;
            std::array<unsigned char, 2> kf;

            pp::token_next(p, &t);
            if (t.kind == lex::LexTokenEof)
                break;
            n++;
            if (count_only)
                continue;
            kf[0] = t.kind, kf[1] = t.flags & (lex::LexTokenFlagLineStart |
                                               lex::LexTokenFlagSpaceBefore);
            DRIVER_TOKENS_HASH_BYTES(kf.data(), 2);
            DRIVER_TOKENS_HASH_BYTES(
                &t.loc,
                4); /* the same in every run: file bases are assigned in order */
            if (t.len < sizeof(tmp)) {
                sp = pp::token_spell(&t, tmp, &sl);
            } else {
                sp = (sl = 0, "");
            }
            DRIVER_TOKENS_HASH_BYTES(sp, sl);
            if (t.kind == lex::LexTokenIdentifier)
                DRIVER_TOKENS_HASH_BYTES(common::intern_ents[t.id].s,
                                         common::intern_ents[t.id].len);
        }
        nf = pp::file_names(p, fn.data(), 4096, 0);
        for (size_t i = 0; i < nf; i++)
            DRIVER_TOKENS_HASH_BYTES(fn[i], strlen(fn[i]) + 1);
#undef DRIVER_TOKENS_HASH_BYTES
        snprintf(line, sizeof(line), "%016llx %lu\n",
                 static_cast<unsigned long long>(h), n);
        if (pp::error_count(p)) {
            job->status = 1;
        } else {
            job->status =
                driver::output_write(env->cwd, job->output_file, env->outfd,
                                     line, strlen(line), job->errfd);
        }
        return;
    }
}

} // namespace driver
