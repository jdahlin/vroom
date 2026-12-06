/*
 * vcc front end: declaration replay per region (RESEARCH-preprocessor.md
 * §6.9), step 2.
 *
 * A region is a header-cache hit that starts and ends at file-scope
 * declaration boundaries.  Its tokens are a function of (entry, __COUNTER__
 * at its start), so what parsing it does to the front end's state is a
 * function of those, the options, the #pragma pack state and the part of the
 * state it reads.  Recording a region (TU A) logs:
 *   - the names it looked up that were bound before it (or not bound), and
 *     the world W they reach: the records of older syms, tags, types,
 *     attributes, strings and lists, copied at first use (deep);
 *   - the types it interned or created, in order (the type log);
 *   - what it created (own records, index-addressed, in A's index space) and
 *     the writes to W (records whose post state differs).
 * Replaying it in TU CC_COMPLEX_BINARY unifies W with CC_COMPLEX_BINARY's state from the same names
 * (structurally, building the A -> CC_COMPLEX_BINARY maps), replays the type log through CC_COMPLEX_BINARY's
 * interning, appends the own records translated into CC_COMPLEX_BINARY's index space and
 * applies the writes; the preprocessor then drops the region's tokens
 * (pp_hit_skip).  Anything not covered (diagnostics, #pragma weak/pack, lazy
 * bodies, labels, asm, _Complex, a reference that does not map) is not
 * published, so the region is parsed instead.
 *
 * VCC_DR=1 records and replays.  VCC_DRREC=1 records and publishes, and only
 * counts the hits that would replay.  VCC_DRCHECK=1 copies the whole state at
 * a recording's start and refuses to publish a region that wrote to an older
 * record outside W (a write the log misses); with VCC_DR=1 it also parses
 * every region that would replay and compares the result, field by field,
 * with what the replay would have written (stderr: "drcheck:").
 * VCC_DR_MAX_MB caps the entries' memory (default 512).
 */
#include <array>
#include "common/literal.h"
#include <pthread.h>
#include <atomic>
#include <stddef.h>

#include "cc-internal.h"
#include "common/span.h"

#define VEC(AST_TYPE)                                                          \
    struct {                                                                   \
        AST_TYPE *v;                                                           \
        uint32_t n, cap;                                                       \
    }
#define VGROW(x, k)                                                            \
    do {                                                                       \
        if ((x).n + (k) > (x).cap) {                                           \
            (x).cap = ((x).n + (k)) * 2 + 32;                                  \
            (x).v = (__typeof__((x).v))realloc((x).v, (size_t)(x).cap *        \
                                                          sizeof(*(x).v));     \
        }                                                                      \
    } while (0)
/* VGROW for a size_t count: the test in size_t, so a count near 4 GiB
   cannot wrap past the capacity */
#define VGROW_SIZE(x, k)                                                       \
    do {                                                                       \
        if ((x).n + (size_t)(k) > (x).cap) {                                   \
            (x).cap = (uint32_t)(((x).n + (size_t)(k)) * 2 + 32);              \
            (x).v = (__typeof__((x).v))realloc((x).v, (size_t)(x).cap *        \
                                                          sizeof(*(x).v));     \
        }                                                                      \
    } while (0)
#define VPUSH(x, val)                                                          \
    do {                                                                       \
        VGROW(x, 1);                                                           \
        (x).v[(x).n++] = (val);                                                \
    } while (0)

namespace cc
{

typedef VEC(char) cvec;

static void *xdup(const void *p, size_t n)
{
    size_t __size;
    if (n) {
        __size = n;
    } else {
        __size = 1;
    }
    void *q = malloc(__size);

    if (n)
        memcpy(q, p, n);
    return q;
}

/* ---------------- record schemas ---------------- */

/* what a field holds */
enum {
    K_IMM, /* a value */
    K_LOC, /* a location (ext records: not compared) */
    K_SHADOW, /* sym.shadow (not compared; unmappable: 0, rebound by cc_symbol_bind) */
    K_SYM,
    K_TAG,
    K_TYPE,  /* qty */
    K_TIDX,  /* type index */
    K_SELF,  /* ctype.canon of a type that is not an aligned variant: itself */
    K_NODE,  /* (ext records: compared as zero / non-zero) */
    K_LIST,  /* list index */
    K_LIST1, /* list index + 1, 0: none */
    K_LISTO, /* a list index if the region's, else kept */
    K_IPOOL,
    K_FPOOL,
    K_STR,  /* string index */
    K_STR1, /* string index + 1, 0: none */
    K_ATTR,
    K_PARAMS, /* function type's aux (by cc_type_function) */
    K_BAD,    /* not supported */
};

constexpr auto LK_IMM = 0xff; /* (list element marks: a value, explicitly) */
#define LK_DEAD                                                                \
    0xfe /* a list nothing in the state refers to (declarator scratch): copied as is */

struct fd {
    uint16_t off, size;
    uint8_t kind;
};
#define FD(AST_TYPE, f, k)                                                     \
    VCC_LITERAL(fd, offsetof(AST_TYPE, f), sizeof(((AST_TYPE *)0)->f),         \
                (uint8_t)(k))
#define FDR(AST_TYPE, f0, f1, k)                                               \
    VCC_LITERAL(fd, offsetof(AST_TYPE, f0),                                    \
                offsetof(AST_TYPE, f1) + sizeof(((AST_TYPE *)0)->f1) -         \
                    offsetof(AST_TYPE, f0),                                    \
                (uint8_t)(k))

static int sym_fd(const cc::sym *s, fd *o)
{
    int n = 0;

    o[n++] = FD(cc::sym, name, cc::K_IMM);
    o[n++] = FD(cc::sym, loc, cc::K_LOC);
    o[n++] = FDR(cc::sym, kind, sc, cc::K_IMM);
    o[n++] = FD(cc::sym, flags, cc::K_IMM);
    o[n++] = FD(cc::sym, ty, cc::K_TYPE);
    o[n++] = FD(cc::sym, align, cc::K_IMM);
    o[n++] = FD(cc::sym, val,
                s->kind == cc::CC_SYMBOL_NAMESPACE_TAG ? cc::K_TAG : cc::K_IMM);
    o[n++] = FD(cc::sym, body, cc::K_NODE);
    o[n++] = FD(cc::sym, asmname, cc::K_IMM);
    o[n++] = FD(cc::sym, attrs, cc::K_ATTR);
    o[n++] = FD(cc::sym, shadow, cc::K_SHADOW);
    o[n++] = FD(cc::sym, depth, cc::K_IMM);
    o[n++] = FD(cc::sym, next, cc::K_SYM);
    o[n++] = FD(cc::sym, ovl, cc::K_SYM);
    o[n++] = FD(cc::sym, plb, cc::K_LOC);
    o[n++] = FD(cc::sym, ple, cc::K_LOC);
    o[n++] = FD(cc::sym, psyms, cc::K_LIST1);
    return n;
}

/* (f: separately) */
static int tag_fd(const cc::tag *t, fd *o)
{
    int n = 0;

    o[n++] = FD(cc::tag, name, cc::K_IMM);
    o[n++] = FD(cc::tag, loc, cc::K_LOC);
    o[n++] = FD(cc::tag, ty, cc::K_TIDX);
    o[n++] = FDR(cc::tag, flags, nfield, cc::K_IMM);
    o[n++] = FD(cc::tag, size, cc::K_IMM);
    o[n++] = FDR(cc::tag, align, maxalign, cc::K_IMM);
    o[n++] = FD(cc::tag, typedef_name, cc::K_IMM);
    o[n++] = FD(cc::tag, enums, t->nenum ? cc::K_LIST : cc::K_IMM);
    o[n++] = FD(cc::tag, nenum, cc::K_IMM);
    return n;
}

static int field_fd(fd *o)
{
    int n = 0;

    o[n++] = FD(cc::field, name, cc::K_IMM);
    o[n++] = FD(cc::field, ty, cc::K_TYPE);
    o[n++] = FD(cc::field, off, cc::K_IMM);
    o[n++] = FDR(cc::field, width, bitfield, cc::K_IMM);
    o[n++] = FD(cc::field, loc, cc::K_LOC);
    o[n++] = FD(cc::field, counted_by, cc::K_IMM);
    return n;
}

/* the fields of sym_fd and field_fd that are not values, in order (rel_build; schema_check: in sync) */
#define SYM_REFS(X)                                                            \
    X(loc, cc::K_LOC)                                                          \
    X(ty, cc::K_TYPE)                                                          \
    X(val, cc::K_TAG)                                                          \
    X(body, cc::K_NODE)                                                        \
    X(attrs, cc::K_ATTR)                                                       \
    X(shadow, cc::K_SHADOW)                                                    \
    X(next, cc::K_SYM)                                                         \
    X(ovl, cc::K_SYM) X(plb, cc::K_LOC) X(ple, cc::K_LOC) X(psyms, cc::K_LIST1)
#define FIELD_REFS(X) X(ty, cc::K_TYPE) X(loc, cc::K_LOC)

/*
 * Value masks: the bytes of a record's K_IMM fields, per schema variant, so
 * a record's values are compared (validation) or keyed (tag contents) at
 * once and only its references one by one (set by vm_init from the schemas).
 */
#define SYM_W ((sizeof(cc::sym) + 7) / 8)
#define FIELD_W ((sizeof(cc::field) + 7) / 8)
#define TY_W ((sizeof(ctype) + 7) / 8)
static uint64_t vm_sym[2][SYM_W], vm_field[FIELD_W], vm_ty[32][TY_W];

static bool is_tagkind(int k)
{
    return k == cc::AST_TYPE_STRUCT || k == cc::AST_TYPE_UNION ||
           k == cc::AST_TYPE_ENUM;
}

static int ty_fd(const cc::ctype *t, fd *o)
{
    int n = 0;

    o[n++] = FDR(cc::ctype, kind, flags, cc::K_IMM);
    o[n++] = FD(cc::ctype, align, cc::K_IMM);
    o[n++] = FD(cc::ctype, size, cc::K_IMM);
    o[n++] = FD(cc::ctype, base, cc::K_TYPE);
    o[n++] = FD(cc::ctype, n,
                t->flags & cc::AST_TYPE_FLAG_VLA      ? cc::K_NODE
                : t->flags & cc::AST_TYPE_FLAG_ATOMIC ? cc::K_TIDX
                                                      : cc::K_IMM);
    o[n++] = FD(cc::ctype, aux,
                is_tagkind(t->kind)                ? cc::K_TAG
                : t->kind == cc::AST_TYPE_FUNCTION ? cc::K_PARAMS
                                                   : cc::K_IMM);
    o[n++] = FD(cc::ctype, canon,
                t->flags & cc::AST_TYPE_FLAG_ALIGNED ? cc::K_TIDX : cc::K_SELF);
    return n;
}

static int attr_fd(fd *o)
{
    int n = 0;

    o[n++] = FD(attrs, aligned, cc::K_IMM);
    o[n++] = FD(attrs, section, cc::K_STR1);
    o[n++] = FD(attrs, alias, cc::K_STR1);
    o[n++] = FD(attrs, asmname, cc::K_STR1);
    o[n++] = FD(attrs, cleanup, cc::K_SYM);
    o[n++] = FDR(attrs, mode, vecsize, cc::K_IMM);
    o[n++] = FD(attrs, counted_by, cc::K_IMM);
    o[n++] = FD(attrs, visibility, cc::K_STR1);
    o[n++] = FD(attrs, flags, cc::K_IMM);
    o[n++] = FDR(attrs, packed, destructor, cc::K_IMM);
    o[n++] = FDR(attrs, nonstring, error_fn, cc::K_IMM);
    o[n++] = FDR(attrs, overloadable, noinstr, cc::K_IMM);
    return n;
}

/* a node's operands */
static void node_kinds(const cc::node *x, uint8_t k[3])
{
    k[0] = k[1] = k[2] = cc::K_IMM;
    switch (x->op) {
    case cc::AST_NODE_NONE:
    case cc::AST_NODE_ZERO:
    case cc::AST_NODE_BREAK:
    case cc::AST_NODE_CONTINUE:
        break;
    case cc::AST_NODE_NUMBER:
        k[0] = cc::K_IPOOL;
        break;
    case cc::AST_NODE_BITINT_NUMBER:
        k[0] = cc::K_LIST;
        break;
    case cc::AST_NODE_FLOAT_NUMBER:
        k[0] = cc::K_FPOOL;
        break;
    case cc::AST_NODE_STRING:
        k[0] = cc::K_STR;
        break;
    case cc::AST_NODE_VARIABLE:
        k[0] = cc::K_SYM;
        break;
    case cc::AST_NODE_MEMBER:
        k[0] = cc::K_NODE, k[1] = cc::K_TAG;
        break;
    case cc::AST_NODE_INDEX:
    case cc::AST_NODE_BINARY:
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
    case cc::AST_NODE_ASSIGN:
    case cc::AST_NODE_COMMA:
    case cc::AST_NODE_COMPLEX:
    case cc::AST_NODE_WHILE:
    case cc::AST_NODE_DO:
    case cc::AST_NODE_SWITCH:
        k[0] = k[1] = cc::K_NODE;
        break;
    case cc::AST_NODE_CONDITIONAL:
    case cc::AST_NODE_IF:
        k[0] = k[1] = k[2] = cc::K_NODE;
        break;
    case cc::AST_NODE_CALL:
        k[0] = cc::K_NODE, k[1] = cc::K_LIST;
        break;
    case cc::AST_NODE_BUILTIN:
    case cc::AST_NODE_INITIALIZER:
        k[1] = cc::K_LIST;
        break;
    case cc::AST_NODE_CAST:
        k[0] = k[2] = cc::K_NODE;
        break;
    case cc::AST_NODE_UNARY:
    case cc::AST_NODE_ADDRESS:
    case cc::AST_NODE_DEREFERENCE:
    case cc::AST_NODE_PRE_INCREMENT:
    case cc::AST_NODE_PRE_DECREMENT:
    case cc::AST_NODE_POST_INCREMENT:
    case cc::AST_NODE_POST_DECREMENT:
    case cc::AST_NODE_STATEMENT_EXPRESSION:
    case cc::AST_NODE_VA_ARG:
    case cc::AST_NODE_EXPRESSION:
    case cc::AST_NODE_GOTO_INDIRECT:
    case cc::AST_NODE_RETURN:
        k[0] = cc::K_NODE;
        break;
    case cc::AST_NODE_SIZEOF_VLA:
        k[0] = cc::K_NODE, k[1] = cc::K_TYPE;
        break;
    case cc::AST_NODE_COMPOUND_LITERAL:
        k[0] = cc::K_NODE, k[1] = cc::K_SYM;
        break;
    case cc::AST_NODE_BLOCK:
        k[0] = x->aux ? cc::K_LIST : cc::K_LISTO, k[1] = cc::K_LIST;
        break;
    case cc::AST_NODE_DECLARATION:
        k[0] = cc::K_SYM, k[1] = cc::K_NODE;
        break;
    case cc::AST_NODE_FOR:
        k[0] = k[1] = cc::K_NODE, k[2] = cc::K_LIST;
        break;
    case cc::AST_NODE_CASE:
        k[0] = k[1] = cc::K_IPOOL, k[2] = cc::K_NODE;
        break;
    case cc::AST_NODE_DEFAULT:
        k[2] = cc::K_NODE;
        break;
    default:
        k[0] = cc::K_BAD;
        break; /* labels, asm, designators */
    }
}

static int node_fd(const cc::node *x, fd *o)
{
    uint8_t k[3];
    int n = 0;

    node_kinds(x, k);
    o[n++] = FDR(cc::node, op, aux, cc::K_IMM);
    o[n++] = FD(cc::node, ty, cc::K_TYPE);
    o[n++] = FD(cc::node, loc, cc::K_LOC);
    o[n++] = FD(cc::node, a, k[0]);
    o[n++] = FD(cc::node, b, k[1]);
    o[n++] = FD(cc::node, c, k[2]);
    return n;
}

/* a field of up to 8 bytes, little-endian (schema_check: no wider ones) */
static inline uint64_t rdz(const char *p, unsigned size)
{
    uint64_t v = 0;

    switch (size) {
    case 1:
        return *reinterpret_cast<const uint8_t *>(p);
    case 2: {
        uint16_t x;
        memcpy(&x, p, 2);
        return x;
    }
    case 4: {
        uint32_t x;
        memcpy(&x, p, 4);
        return x;
    }
    case 8:
        memcpy(&v, p, 8);
        return v;
    case 3:
        memcpy(&v, p, 3);
        return v;
    case 5:
        memcpy(&v, p, 5);
        return v;
    case 6:
        memcpy(&v, p, 6);
        return v;
    case 7:
        memcpy(&v, p, 7);
        return v;
    }
    return 0;
}

static inline void wrz(char *p, unsigned size, uint64_t v)
{
    switch (size) {
    case 1:
        *reinterpret_cast<uint8_t *>(p) = static_cast<uint8_t>(v);
        break;
    case 2: {
        auto x = static_cast<uint16_t>(v);
        memcpy(p, &x, 2);
        break;
    }
    case 4: {
        auto x = static_cast<uint32_t>(v);
        memcpy(p, &x, 4);
        break;
    }
    case 8:
        memcpy(p, &v, 8);
        break;
    case 3:
        memcpy(p, &v, 3);
        break;
    case 5:
        memcpy(p, &v, 5);
        break;
    case 6:
        memcpy(p, &v, 6);
        break;
    case 7:
        memcpy(p, &v, 7);
        break;
    }
}

static inline uint64_t rd(const void *r, fd f)
{
    return rdz(static_cast<const char *>(r) + f.off, f.size);
}
static inline void wr(void *r, fd f, uint64_t v)
{
    wrz(static_cast<char *>(r) + f.off, f.size, v);
}

/* ---------------- entries ---------------- */

enum { W_SYM, W_TAG, W_TY, W_ATTR, W_STR, W_LIST, W_N };

struct wsym {
    uint32_t a;
    cc::sym s;
};
/* fields at wf[fo]; k: its values interned (tc_intern), set at publish */
struct wtag {
    uint32_t a, fo;
    const void *k;
    cc::tag t;
};
struct wty {
    uint32_t a, po;
    uint8_t intern;
    cc::ctype t;
}; /* params at wp[po]; intern: only as an
									   interning result, not compared */
struct wattr {
    uint32_t a;
    attrs r;
};
struct wstr {
    uint32_t a, bo;
    cstr s;
}; /* bytes at wb[bo] */
struct wlist {
    uint32_t a, n, vo;
}; /* syms at wv[vo] */

enum { OP_INTERN, OP_NEW, OP_FUNC };
struct drop {
    uint8_t op;
    uint32_t a, po;
    cc::ctype t;
}; /* FUNC: params at opar[po], t.n of them */
struct drread {
    uint32_t id, s, flags;
    uint8_t ns, kind;
}; /* kind, flags: of s in A */
struct xrec {
    uint32_t w, mask;
    union {
        cc::sym s;
        cc::tag t;
        attrs r;
        cc::ctype y;
    } u;
}; /* a write: W position,
											   changed fields */
constexpr auto XF_F = 1u << 31; /* tag.f changed */

/*
 * Own records are kept in A's indices; apply copies them and fixes only the
 * fields that change, by a relocation list built at the first valid hit (rel_build): an
 * offset into the array, an op, and for a W reference its W position or for
 * an own type its index in the region.
 */
enum { RA_SYM, RA_TAG, RA_NODE, RA_SPAN, RA_LIST, RA_ATTR, RA_HEAP, RA_N };
enum {
    RO_DS,
    RO_DT,
    RO_DN,
    RO_DL,
    RO_DI,
    RO_DF,
    RO_DR,
    RO_DA, /* own: + (CC_COMPLEX_BINARY start - A start) */
    RO_ZERO,
    RO_W,
    RO_W1,
    RO_TYOWN,
    RO_TYW,
    RO_TIOWN,
    RO_TIW
};
struct drrel {
    uint32_t off;
    uint8_t op, size, wk, _pad;
    uint32_t arg;
};

struct drent {
    std::atomic<drent *> next;
    std::atomic<uint32_t>
        hits; /* successful validations (tries go by most hits first) */
    std::atomic<uint8_t>
        rst; /* the relocation lists: 0 not built, 1 being built, 2 built, 3 unmapped (rel_ready) */
    const void *he;
    unsigned ctr;
    uint32_t pack;
    uint64_t sig;
    uint32_t nsym_bi, nty_bi, ntag_bi;
    uint32_t base, span;
    /* A's counts at the start and the end */
    uint32_t s0, s1, t0, t1, y0, y1, n0, n1, l0, l1, i0, i1, f0, f1, r0, r1, a0,
        a1;
    drread *rd;
    uint32_t nrd;
    /* W, per kind: (A index << 32 | position) sorted, and the records by position */
    uint64_t *wk
        [cc::W_N]; /* per kind, open addressing: (A index + 1) << 32 | position; 0: empty */
    std::array<uint32_t, cc::W_N> wmask;
    uint32_t nw[cc::W_N];
    wsym *ws;
    wtag *wt;
    wty *wy;
    wattr *wa;
    wstr *wst;
    wlist *wl;
    cc::field *wf;
    cc::ast_qualified_type *wp;
    char *wb;
    uint32_t *wv;
    uint32_t
        *wvp; /* per wv element: its W position (W_SYM), UINT32_MAX: none */
    /* the type log */
    drop *ops;
    uint32_t nops;
    cc::ast_qualified_type *opar;
    cc::ctype *fin; /* per op: the final content (NEW) */
    /* own records, A's indices; heap pointers as offset + 1 into heap */
    cc::sym *syms;
    cc::tag *tags;
    cc::node *nodes;
    pp::diag_span *spans;
    cc::NodeParentheses *parens;
    uint32_t *lists;
    uint8_t *lk; /* per list element: K_* */
    i128 *ip;
    double *fp;
    cstr *strs;
    attrs *attr;
    char *heap;
    size_t nheap;
    uint32_t *fpc, nfpc; /* field pieces in heap: (offset, count) */
    drrel
        *rel[cc::RA_N]; /* the own records' references, per array (rel_build) */
    uint32_t nrel[cc::RA_N];
    uint32_t *dof
        [cc::RA_N]; /* 4-byte own deltas, per array: offsets by op, op RO_DS + k at [dn[k], dn[k + 1]) */
    uint32_t dn[cc::RA_N][cc::RO_DA + 2];
    uint32_t *bind, nbind; /* syms bound at file scope, in order */
    uint32_t *tl, ntl;     /* toplevel */
    cc::LazyFunction
        *lz; /* lazy bodies the region kept (all from the header cache), A's */
    uint32_t nlz;
    xrec *xs, *xt, *xa, *xy;
    uint32_t nxs, nxt, nxa, nxy;
    uint32_t prevloc;
    uint8_t prevflags;
    uint64_t ntok;
    size_t bytes;
};

constexpr auto DR_NB = 65536;
constexpr auto DR_VARIANTS = 8;
static std::array<std::atomic<drent *>, DR_NB> dr_tab;
static std::atomic<uint64_t> dr_mem, dr_max;
static int dr_mode =
    -1; /* 0 off, 1 record + replay (VCC_DR), 2 record only (VCC_DRREC) */
static int dr_check;
static uint32_t dr_gain =
    10; /* VCC_DR_GAIN: publish if the estimated saving is at least gain/10 of the cost */
/* (estimated instructions: parsing a token; per W record, own record and try of a replay, recording included;
   fitted so that gain 10 is best on PG and the kernel) */
constexpr auto DR_TOKCOST = 270;
constexpr auto DR_WCOST = 1200;
constexpr auto DR_OWNCOST = 320;
constexpr auto DR_FIXCOST = 24000;

static uint32_t key_hash(const void *he, unsigned ctr, uint32_t pack,
                         uint64_t sig)
{
    uint64_t h = reinterpret_cast<uintptr_t>(he) * 0x9E3779B97F4A7C15ull ^
                 (ctr + 0x632BE59BD9B4E019ull) * 0xC2B2AE3D27D4EB4Full;

    h ^= (pack + sig * 31) * 0x165667B19E3779F9ull;
    return static_cast<uint32_t>(h >> 40) & (DR_NB - 1);
}

/* the #pragma pack state a region sees: its depth (lazy bodies) and the alignment in effect */
static uint32_t pack_key(const cc::Context *c)
{
    return (c->npack
                ? static_cast<uint32_t>(c->npack) << 24 | c->pack[c->npack - 1]
                : 0) |
           (static_cast<uint32_t>(c->ms_struct) << 23);
}

/*
 * Per key, process-wide: how often its region was seen at a boundary, and how
 * often recording it failed.  A key is recorded at its DR_SEEN-th sight (on
 * PG half of the entries recorded at the first sight were never used), and
 * not again after NEVER_AFTER failures (or abandoned recordings), as what
 * stops it (a lazy body, a pragma, asm ...) is mostly the region's own.
 */
enum {
    S_OPEN,
    S_PUB,
    S_NOPUB,
    S_ABANDON,
    S_TRY,
    S_HIT,
    S_MISS,
    S_NOENT,
    S_NOSKIP,
    S_NEVER,
    S_FIRST,
    S_FULL,
    S_N
};
constexpr auto NEVER_N = 65536;
constexpr auto NEVER_AFTER = 2;
constexpr auto DR_SEEN = 2;
static struct never {
    std::atomic<uint64_t> key;
    std::atomic<uint32_t> n, seen;
} never_tab[NEVER_N];

static uint64_t never_key(const void *he, unsigned ctr, uint32_t pack,
                          uint64_t sig)
{
    uint64_t h = reinterpret_cast<uintptr_t>(he) * 0x9E3779B97F4A7C15ull ^
                 (ctr + 1) * 0xC2B2AE3D27D4EB4Full ^
                 (pack + 7 + sig * 131) * 0x165667B19E3779F9ull;

    return h | 1;
}

static never *never_slot(uint64_t k, bool make)
{
    for (uint32_t i = 0, j = static_cast<uint32_t>(k >> 40) & (NEVER_N - 1);
         i < 16; i++, j = (j + 1) & (NEVER_N - 1)) {
        uint64_t x = std::atomic_load_explicit(&never_tab[j].key,
                                               std::memory_order_acquire),
                 z = 0;

        if (x == k)
            return &never_tab[j];
        if (x)
            continue;
        if (!make)
            return nullptr;
        if (std::atomic_compare_exchange_strong(&never_tab[j].key, &z, k) ||
            z == k)
            return &never_tab[j];
    }
    return nullptr;
}

static void never_note(const void *he, unsigned ctr, uint32_t pack,
                       uint64_t sig, uint32_t n)
{
    never *v = never_slot(never_key(he, ctr, pack, sig), true);

    if (v)
        std::atomic_fetch_add_explicit(&v->n, n, std::memory_order_relaxed);
}

/* 0: record; S_NEVER: failed too often; S_FIRST: not seen often enough yet (this sight counted) */
static int never_record(const void *he, unsigned ctr, uint32_t pack,
                        uint64_t sig)
{
    never *v = never_slot(never_key(he, ctr, pack, sig), true);

    if (!v)
        return 0; /* (table full here: record) */
    if (std::atomic_load_explicit(&v->n, std::memory_order_relaxed) >=
        NEVER_AFTER)
        return cc::S_NEVER;
    return std::atomic_fetch_add_explicit(&v->seen, 1,
                                          std::memory_order_relaxed) +
                       1 <
                   DR_SEEN
               ? cc::S_FIRST
               : 0;
}

/* ---------------- per-TU state ---------------- */

enum {
    F_DIAG,
    F_PRAGMA,
    F_LAZY,
    F_LABEL,
    F_ASM,
    F_CPLX,
    F_WEAK,
    F_BODY,
    F_TYWRITE,
    F_LISTWRITE,
    F_UNHOOKED,
    F_EXTBIND,
    F_UNMAPPED,
    F_TYMUT,
    F_OPS,
    F_HEAP,
    F_BUDGET,
    F_VARIANTS,
    F_GAIN,
    F_N
};
/* failures from the region's own tokens: the key is not recorded again */
#define F_OWN                                                                  \
    (1u << cc::F_PRAGMA | 1u << cc::F_WEAK | 1u << cc::F_LAZY |                \
     1u << cc::F_LABEL | 1u << cc::F_ASM | 1u << cc::F_CPLX)
static std::array<const char *const, cc::F_N> fname = {
    "diag",           "pragma",   "lazy",         "label",        "asm",
    "complex",        "pweak",    "ext-var-body", "type-write",   "list-write",
    "unhooked-write", "ext-bind", "unmapped",     "type-mutated", "type-log",
    "heap",           "budget",   "variants",     "no gain"};

struct wmap {
    uint64_t *k;
    uint32_t *v;
    uint32_t cap, n;
}; /* (kind << 32 | A index) -> position */

struct drrec {
    bool open;
    uint64_t b;
    const void *he;
    unsigned ctr;
    uint32_t base, span, pack;
    uint32_t nsym_bi, nty_bi, ntag_bi;
    uint32_t s0, t0, y0, n0, l0, i0, f0, r0, a0, st0, tl0, tla0, lb0, as0, lzf0,
        lzt0, lzs0, pw0;
    uint32_t lzseen; /* lazy bodies checked so far (own_fail, early) */
    uint64_t ntot;   /* the region's tokens (pp) */
    int npack0, errors0, pperr0;
    uint32_t ndiag0;
    uint32_t cplx0[cc::AST_TYPE_KIND_COUNT];
    uint32_t fail; /* F_* bits */
    size_t heap0;  /* heap used at the start */
    /* reads */
    uint64_t *hs;
    uint32_t hcap, hn;
    VEC(drread) rds;
    /* W */
    wmap wm;
    VEC(wsym) ws;
    VEC(wtag) wt;
    VEC(wty) wy;
    VEC(wattr) wa;
    VEC(wstr) wst;
    VEC(wlist) wl;
    VEC(cc::field) wf;
    VEC(cc::ast_qualified_type) wp;
    VEC(char) wb;
    VEC(uint32_t) wv;
    VEC(uint64_t) work; /* (kind << 32 | position) */
    /* the type log */
    VEC(drop) ops;
    VEC(cc::ast_qualified_type) opar;
    uint32_t *rt, rcap, rn; /* the region's cc_type_intern table */
    uint32_t *real, realcap;
    uint32_t *rf, rfcap, rfn; /* the region's cc_type_function table */
    uint32_t *freal, frealcap, fnreal;
    /* VCC_DRCHECK: the state at the start */
    cc::sym *ssym;
    cc::tag *stag;
    cc::ctype *sty;
    attrs *sattr;
    uint32_t csym, ctag, cty, cattr;
    /* replay scratch */
    uint32_t *slot[cc::W_N], cslot[cc::W_N];
    uint32_t *stamp[3], cstamp[3], gen;
    uint32_t *tymap, ctymap;
    VEC(uint64_t) uw;
    VEC(cc::ast_qualified_type) tpar;
    /* per tag: the interned values (wtag.k) a successful validation compared it with, NULL: none or written
	   since (tag_memo) */
    const void **tk;
    uint32_t ctk;
    VEC(uint64_t)
    tdone; /* this try's fully compared tags: (W position << 32 | CC_COMPLEX_BINARY index) */
    /* VCC_DR + VCC_DRCHECK: the region is parsed and compared with what this entry's replay would do */
    const struct drent *chk;
    uint32_t chk_base;
};

/* stats */
static std::atomic<uint64_t> st_n[cc::S_N], st_tok[cc::S_N], st_fail[cc::F_N],
    st_failtok[cc::F_N], st_bytes, st_ents;

#define ADD(x, v)                                                              \
    std::atomic_fetch_add_explicit(&(x), (v), std::memory_order_relaxed)

static std::atomic<uint64_t> tk_val, tk_apply, tk_close, tk_w;
static inline uint64_t ticks()
{
    uint64_t v;

#if defined(__aarch64__)
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
#else
    v = 0;
#endif
    return v;
}

static void count(int k, uint64_t tok)
{
    ADD(st_n[k], 1);
    ADD(st_tok[k], tok);
}

/* ---------------- tag memo ---------------- */

/*
 * The values of a tag (everything but references and locations: the tag,
 * its fields, its enumerators) are interned process-wide, one copy per
 * distinct content: tc_intern.  A TU remembers per tag which content a
 * successful validation compared it with (tk).  Any write to the tag since
 * clears that (CC_REPLAY_TAG_WRITE_LOG for parsed code, apply for replayed writes, a
 * restore for all), so a tag that matches its memo has those values, and
 * validation only pairs its references (tag_known).  Enumerators are never
 * written after their enum body.
 */
struct tcont {
    tcont *next;
    uint64_t h;
    uint32_t n;
};

static inline char *replay_content_bytes(tcont *p)
{
    return reinterpret_cast<char *>(p + 1);
}

constexpr auto TC_NB = 65536;
static std::array<std::atomic<tcont *>, TC_NB> tc_tab;
static pthread_mutex_t tc_mu = PTHREAD_MUTEX_INITIALIZER;
static std::atomic<uint64_t> tc_bytes, tc_n;

static const void *tc_intern(const char *b, uint32_t n)
{
    uint64_t h = 0xcbf29ce484222325ull;
    tcont *x;
    uint32_t j;

    for (auto entry : common::vspan(b, n))
        h = (h ^ static_cast<unsigned char>(entry)) * 0x100000001b3ull;
    j = static_cast<uint32_t>(h >> 40) & (TC_NB - 1);
    for (x = std::atomic_load_explicit(&tc_tab[j], std::memory_order_acquire);
         x; x = x->next)
        if (x->h == h && x->n == n && !memcmp(replay_content_bytes(x), b, n))
            return x;
    pthread_mutex_lock(&tc_mu);
    for (x = std::atomic_load_explicit(&tc_tab[j], std::memory_order_acquire);
         x; x = x->next)
        if (x->h == h && x->n == n && !memcmp(replay_content_bytes(x), b, n))
            break;
    if (!x) {
        x = static_cast<tcont *>(malloc(sizeof(*x) + n));
        x->h = h, x->n = n;
        memcpy(replay_content_bytes(x), b, n);
        x->next =
            std::atomic_load_explicit(&tc_tab[j], std::memory_order_relaxed);
        std::atomic_store_explicit(&tc_tab[j], x, std::memory_order_release);
        ADD(tc_bytes, sizeof(*x) + n);
        ADD(tc_n, 1);
    }
    pthread_mutex_unlock(&tc_mu);
    return x;
}

static void tk_set(drrec *r, uint32_t t, const void *k)
{
    if (t >= r->ctk) {
        uint32_t nc;

        if (!k)
            return;
        nc = t + t / 2 + 1024;
        r->tk = static_cast<const void **>(realloc(r->tk, nc * sizeof(*r->tk)));
        memset(r->tk + r->ctk, 0, (nc - r->ctk) * sizeof(*r->tk));
        r->ctk = nc;
    }
    r->tk[t] = k;
}

/* ---------------- small hash tables ---------------- */

static uint32_t hmix(uint64_t k)
{
    return static_cast<uint32_t>(k * 0x9E3779B97F4A7C15ull >> 32);
}

static bool rs_add(drrec *r, uint64_t k)
{
    uint32_t m;

    if (r->hn * 2 >= r->hcap) {
        uint32_t ncap;
        if (r->hcap) {
            ncap = r->hcap * 2;
        } else {
            ncap = 1024;
        }
        auto *nh = static_cast<uint64_t *>(calloc(ncap, sizeof(uint64_t)));

        for (auto entry : common::vspan(r->hs, r->hcap))
            if (entry) {
                uint32_t j = hmix(entry) & (ncap - 1);

                while (nh[j])
                    j = (j + 1) & (ncap - 1);
                nh[j] = entry;
            }
        free(r->hs);
        r->hs = nh, r->hcap = ncap;
    }
    m = r->hcap - 1;
    k++; /* (0: empty) */
    for (uint32_t j = hmix(k) & m;; j = (j + 1) & m) {
        if (!r->hs[j]) {
            r->hs[j] = k, r->hn++;
            return true;
        }
        if (r->hs[j] == k)
            return false;
    }
}

/* position of key k, or insert it with value v (returns UINT32_MAX then) */
static uint32_t wm_get(wmap *w, uint64_t k, uint32_t v)
{
    uint32_t m;

    k++;
    if (w->n * 2 >= w->cap) {
        uint32_t ncap;
        if (w->cap) {
            ncap = w->cap * 2;
        } else {
            ncap = 1024;
        }
        auto *nk = static_cast<uint64_t *>(calloc(ncap, sizeof(uint64_t)));
        auto *nv = static_cast<uint32_t *>(malloc(ncap * sizeof(uint32_t)));

        for (uint32_t i = 0; i < w->cap; i++)
            if (w->k[i]) {
                uint32_t j = hmix(w->k[i]) & (ncap - 1);

                while (nk[j])
                    j = (j + 1) & (ncap - 1);
                nk[j] = w->k[i], nv[j] = w->v[i];
            }
        free(w->k), free(w->v);
        w->k = nk, w->v = nv, w->cap = ncap;
    }
    m = w->cap - 1;
    for (uint32_t j = hmix(k) & m;; j = (j + 1) & m) {
        if (!w->k[j]) {
            w->k[j] = k, w->v[j] = v, w->n++;
            return UINT32_MAX;
        }
        if (w->k[j] == k)
            return w->v[j];
    }
}

static bool wm_has(const wmap *w, uint64_t k)
{
    uint32_t m = w->cap - 1;

    if (!w->cap)
        return false;
    k++;
    for (uint32_t j = hmix(k) & m;; j = (j + 1) & m) {
        if (!w->k[j])
            return false;
        if (w->k[j] == k)
            return true;
    }
}

/* position of key k, UINT32_MAX if absent */
static uint32_t wm_find(const wmap *w, uint64_t k)
{
    uint32_t m = w->cap - 1;

    if (!w->cap)
        return UINT32_MAX;
    k++;
    for (uint32_t j = hmix(k) & m;; j = (j + 1) & m) {
        if (!w->k[j])
            return UINT32_MAX;
        if (w->k[j] == k)
            return w->v[j];
    }
}

static void wm_clear(wmap *w)
{
    if (w->n)
        memset(w->k, 0, w->cap * sizeof(uint64_t));
    w->n = 0;
}

/* ---------------- recording: the world W ---------------- */

static void w_ty(cc::Context *c, uint32_t i, bool intern);

static void w_push(drrec *r, int kind, uint32_t pos)
{
    VPUSH(r->work, (uint64_t)kind << 32 | pos);
}

static void w_sym(cc::Context *c, uint32_t s)
{
    drrec *r = c->dr;

    if (!s || s >= r->s0 ||
        wm_get(&r->wm, static_cast<uint64_t>(cc::W_SYM) << 32 | s, r->ws.n) !=
            UINT32_MAX)
        return;
    VPUSH(r->ws, (VCC_LITERAL(wsym, s, c->syms[s])));
    w_push(r, cc::W_SYM, r->ws.n - 1);
}

static void w_tag(cc::Context *c, uint32_t t)
{
    drrec *r = c->dr;
    const cc::tag *g = &c->tags[t];
    wtag w;

    if (!t || t >= r->t0 ||
        wm_get(&r->wm, static_cast<uint64_t>(cc::W_TAG) << 32 | t, r->wt.n) !=
            UINT32_MAX)
        return;
    w.a = t, w.t = *g, w.fo = r->wf.n;
    w.k = nullptr;
    if (g->f && g->nfield) {
        VGROW(r->wf, g->nfield);
        memcpy(r->wf.v + r->wf.n, g->f, g->nfield * sizeof(cc::field));
        r->wf.n += g->nfield;
    }
    VPUSH(r->wt, w);
    w_push(r, cc::W_TAG, r->wt.n - 1);
}

static void w_attr(cc::Context *c, uint32_t a)
{
    drrec *r = c->dr;

    if (!a || a >= r->a0 ||
        wm_get(&r->wm, static_cast<uint64_t>(cc::W_ATTR) << 32 | a, r->wa.n) !=
            UINT32_MAX)
        return;
    VPUSH(r->wa, (VCC_LITERAL(wattr, a, c->attr[a])));
    w_push(r, cc::W_ATTR, r->wa.n - 1);
}

static void w_str(cc::Context *c, uint32_t s)
{
    drrec *r = c->dr;
    const cstr *x = &c->strs[s];
    size_t n = static_cast<size_t>(x->n) * x->esz;

    if (!s || s >= r->st0 ||
        wm_get(&r->wm, static_cast<uint64_t>(cc::W_STR) << 32 | s, r->wst.n) !=
            UINT32_MAX)
        return;
    VPUSH(r->wst, (VCC_LITERAL(wstr, s, r->wb.n, *x)));
    VGROW_SIZE(r->wb, n);
    memcpy(r->wb.v + r->wb.n, x->s, n);
    r->wb.n += static_cast<uint32_t>(n);
}

static void w_list(cc::Context *c, uint32_t l, uint32_t n)
{
    drrec *r = c->dr;

    if (l >= r->l0 ||
        wm_get(&r->wm, static_cast<uint64_t>(cc::W_LIST) << 32 | l, r->wl.n) !=
            UINT32_MAX)
        return;
    VPUSH(r->wl, (VCC_LITERAL(wlist, l, n, r->wv.n)));
    VGROW(r->wv, n);
    memcpy(r->wv.v + r->wv.n, &c->lists[l], n * sizeof(uint32_t));
    r->wv.n += n;
    for (uint32_t i = 0; i < n; i++)
        w_sym(c, c->lists[l + i]);
}

/* the refs of an older record */
static void w_refs(cc::Context *c, const void *rec,
                   common::vspan_range<const fd> f)
{
    for (auto &entry : f) {
        uint64_t v = rd(rec, entry);

        switch (entry.kind) {
        case cc::K_SYM:
            w_sym(c, static_cast<uint32_t>(v));
            break;
        case cc::K_TAG:
            w_tag(c, static_cast<uint32_t>(v));
            break;
        case cc::K_TYPE:
            w_ty(c, AST_QUALIFIED_TYPE_INDEX((uint32_t)v), false);
            break;
        case cc::K_TIDX:
            w_ty(c, static_cast<uint32_t>(v), false);
            break;
        case cc::K_ATTR:
            w_attr(c, static_cast<uint32_t>(v));
            break;
        case cc::K_STR:
            w_str(c, static_cast<uint32_t>(v));
            break;
        case cc::K_STR1:
            if (v)
                w_str(c, static_cast<uint32_t>(v) - 1);
            break;
        case cc::K_BAD:
            c->dr->fail |= 1u << cc::F_UNMAPPED;
            break;
        default:
            break;
        }
    }
}

static void w_ty(cc::Context *c, uint32_t i, bool intern)
{
    drrec *r = c->dr;
    const cc::ctype *t = &c->ty[i];
    uint32_t p;
    wty w;

    if (i < r->nty_bi || i >= r->y0)
        return;
    p = wm_get(&r->wm, static_cast<uint64_t>(cc::W_TY) << 32 | i, r->wy.n);
    if (p != UINT32_MAX) {
        if (!intern && r->wy.v[p].intern) {
            r->wy.v[p].intern = 0; /* reached from a read after all: compared */
            w_push(r, cc::W_TY, p);
        }
        return;
    }
    w.a = i, w.t = *t, w.intern = intern, w.po = r->wp.n;
    if (t->kind == cc::AST_TYPE_FUNCTION) {
        VGROW(r->wp, t->n);
        memcpy(r->wp.v + r->wp.n, &c->params[t->aux],
               t->n * sizeof(cc::ast_qualified_type));
        r->wp.n += t->n;
    }
    VPUSH(r->wy, w);
    if (!intern)
        w_push(r, cc::W_TY, r->wy.n - 1);
}

static void w_drain(cc::Context *c)
{
    drrec *r = c->dr;
    fd f[24];
    int n;

    while (r->work.n) {
        uint64_t x = r->work.v[--r->work.n];
        auto p = static_cast<uint32_t>(x);

        switch (static_cast<int>(x >> 32)) {
        case cc::W_SYM: {
            cc::sym s = r->ws.v[p].s;

            n = sym_fd(&s, f);
            w_refs(c, &s, common::vspan(f, n));
            if (s.body && s.kind == cc::AST_SYMBOL_VARIABLE)
                r->fail |= 1u << cc::F_BODY;
            if (s.psyms) {
                const cc::ctype *t = &c->ty[AST_QUALIFIED_TYPE_INDEX(s.ty)];

                if (t->kind != cc::AST_TYPE_FUNCTION)
                    r->fail |= 1u << cc::F_UNMAPPED;
                else
                    w_list(c, s.psyms - 1, t->n);
            }
            break;
        }
        case cc::W_TAG: {
            wtag w = r->wt.v[p];

            n = tag_fd(&w.t, f);
            w_refs(c, &w.t, common::vspan(f, n));
            if (w.t.nenum)
                w_list(c, w.t.enums, w.t.nenum);
            n = field_fd(f);
            for (uint32_t i = 0; i < w.t.nfield && w.t.f; i++) {
                cc::field q = r->wf.v[w.fo + i];

                w_refs(c, &q, common::vspan(f, n));
            }
            break;
        }
        case cc::W_TY: {
            wty w = r->wy.v[p];

            n = ty_fd(&w.t, f);
            w_refs(c, &w.t, common::vspan(f, n));
            if (w.t.flags & cc::AST_TYPE_FLAG_VLA)
                r->fail |= 1u << cc::F_UNMAPPED;
            if (w.t.kind == cc::AST_TYPE_FUNCTION)
                for (uint32_t i = 0; i < w.t.n; i++)
                    w_ty(c, AST_QUALIFIED_TYPE_INDEX(r->wp.v[w.po + i]), false);
            break;
        }
        case cc::W_ATTR: {
            attrs a = r->wa.v[p].r;

            n = attr_fd(f);
            w_refs(c, &a, common::vspan(f, n));
            break;
        }
        }
    }
}

static uint32_t own_fail(cc::Context *c, drrec *r, bool all);
static void rec_doomed(cc::Context *c, uint32_t fail);
static bool dr_pays(uint64_t tok, uint64_t lzt, uint64_t nw, uint64_t own);
static uint64_t w_count(const struct drrec *r);

/* a name lookup (ns 0: ordinary, 1: tag) gave s */
CC_PRIVATE __attribute__((noinline)) void
replay_symbol_read(cc::Context *c, int ns, uint32_t id, uint32_t s)
{
    drrec *r = c->dr;

    if (!r->open)
        return;
    if (!r->chk && ((r->fail & F_OWN) || own_fail(c, r, false))) [[unlikely]] {
        rec_doomed(c, r->fail | own_fail(c, r, false));
        return;
    }
    if (s && s >= r->s0)
        return;
    if (!rs_add(r, static_cast<uint64_t>(ns) << 31 | id))
        return;
    VPUSH(r->rds,
          (VCC_LITERAL(drread, id, s, s ? c->syms[s].flags : 0, (uint8_t)ns,
                       (uint8_t)(s ? c->syms[s].kind : 0))));
    if (s) {
        uint64_t t0 = ticks();

        w_sym(c, s);
        w_drain(c);
        ADD(tk_w, ticks() - t0);
        if (!r->chk && !dr_pays(r->ntot, 0, w_count(r), 0)) {
            rec_doomed(
                c,
                1u << cc::
                        F_GAIN); /* (W alone outweighs all of the region's tokens) */
            return;
        }
    }
}

/* ---------------- recording: the type log ---------------- */

static void rt_insert(drrec *r, cc::Context *c, uint32_t idx)
{
    uint32_t m;

    if ((r->rn + 1) * 2 > r->rcap) {
        uint32_t ncap = r->rcap * 2,
                 *nh = static_cast<uint32_t *>(calloc(ncap, sizeof(uint32_t)));

        for (auto entry : common::vspan(r->rt, r->rcap)) {
            uint32_t x = entry, k;

            if (!x)
                continue;
            for (k = cc::type_hash(&c->ty[x]) & (ncap - 1); nh[k];
                 k = (k + 1) & (ncap - 1))
                ;
            nh[k] = x;
        }
        free(r->rt);
        r->rt = nh, r->rcap = ncap;
        c->tyhash = r->rt, c->tyhcap = r->rcap;
    }
    m = r->rcap - 1;
    for (uint32_t k = cc::type_hash(&c->ty[idx]) & m;; k = (k + 1) & m)
        if (!r->rt[k]) {
            r->rt[k] = idx, r->rn++;
            return;
        }
}

/*
 * While a region is recorded, c->tyhash and c->fnhash are tables of its own,
 * so cc_type_intern and cc_type_function reach cc_replay_type_intern / cc_replay_type_function once per structural type
 * the region interns: its type log.  The TU's tables stay complete.  cc_type_pointer's
 * cache ignores pointer types from before the region (ptr_lo).
 */
CC_PRIVATE __attribute__((noinline)) uint32_t
replay_type_intern(cc::Context *c, const cc::ctype *t)
{
    drrec *r = c->dr;
    uint32_t i;

    c->tyhash = r->real, c->tyhcap = r->realcap, c->dr_on = 0;
    i = cc::type_intern(c, t);
    r->real = c->tyhash, r->realcap = c->tyhcap, c->dr_on = 1;
    c->tyhash = r->rt, c->tyhcap = r->rcap;
    rt_insert(r, c, i);
    VPUSH(r->ops, (VCC_LITERAL(drop, cc::OP_INTERN, i, 0, *t)));
    if (i < r->y0)
        w_ty(c, i, true);
    return i;
}

static void rf_insert(drrec *r, cc::Context *c, uint32_t idx)
{
    uint32_t m;

    if ((r->rfn + 1) * 2 > r->rfcap) {
        uint32_t ncap = r->rfcap * 2,
                 *nh = static_cast<uint32_t *>(calloc(ncap, sizeof(uint32_t)));

        for (auto entry : common::vspan(r->rf, r->rfcap)) {
            uint32_t x = entry, k;
            const cc::ctype *f = &c->ty[x];

            if (!x)
                continue;
            for (k = cc::type_function_hash(f->base, &c->params[f->aux], f->n,
                                            f->flags | f->ext << 8) &
                     (ncap - 1);
                 nh[k]; k = (k + 1) & (ncap - 1))
                ;
            nh[k] = x;
        }
        free(r->rf);
        r->rf = nh, r->rfcap = ncap;
        c->fnhash = r->rf, c->fnhcap = r->rfcap;
    }
    m = r->rfcap - 1;
    {
        const cc::ctype *f = &c->ty[idx];

        for (uint32_t k = cc::type_function_hash(f->base, &c->params[f->aux],
                                                 f->n, f->flags | f->ext << 8) &
                          m;
             ; k = (k + 1) & m)
            if (!r->rf[k]) {
                r->rf[k] = idx, r->rfn++;
                return;
            }
    }
}

CC_PRIVATE __attribute__((noinline)) cc::ast_qualified_type
replay_type_function(cc::Context *c, cc::ast_qualified_type ret,
                     const cc::ast_qualified_type *par, uint32_t n, int flags)
{
    drrec *r = c->dr;
    uint32_t nfn = c->nfn;
    cc::ast_qualified_type q;
    drop o = {.op = cc::OP_FUNC, .a = 0, .po = r->opar.n, .t = {.kind = 0}};

    c->fnhash = r->freal, c->fnhcap = r->frealcap, c->nfn = r->fnreal,
    c->dr_on = 0;
    q = cc::type_function(c, ret, par, n, flags);
    r->freal = c->fnhash, r->frealcap = c->fnhcap, r->fnreal = c->nfn,
    c->dr_on = 1;
    c->fnhash = r->rf, c->fnhcap = r->rfcap, c->nfn = nfn;
    rf_insert(r, c, AST_QUALIFIED_TYPE_INDEX(q));
    o.a = AST_QUALIFIED_TYPE_INDEX(q);
    o.t.kind = cc::AST_TYPE_FUNCTION, o.t.flags = static_cast<uint8_t>(flags),
    o.t.ext = static_cast<uint16_t>(flags >> 8), o.t.base = ret, o.t.n = n;
    VGROW(r->opar, n);
    if (n) /* par may be NULL (implicit, unprototyped): memcpy(_, NULL, 0) is UB */
        memcpy(r->opar.v + r->opar.n, par, n * sizeof(cc::ast_qualified_type));
    r->opar.n += n;
    VPUSH(r->ops, o);
    if (AST_QUALIFIED_TYPE_INDEX(q) < r->y0)
        w_ty(c, AST_QUALIFIED_TYPE_INDEX(q), true);
    return q;
}

CC_PRIVATE __attribute__((noinline)) void replay_type_new_log(cc::Context *c,
                                                              uint32_t idx)
{
    VPUSH(c->dr->ops, (VCC_LITERAL(drop, cc::OP_NEW, idx, 0, c->ty[idx])));
}

CC_PRIVATE __attribute__((noinline)) void replay_pragma_log(cc::Context *c,
                                                            int kind)
{
    drrec *r = c->dr;

    if (!r->open)
        return;
    r->fail |= 1u << (kind == 1 ? cc::F_WEAK : cc::F_PRAGMA);
}

/* CC_REPLAY_TAG_WRITE_LOG: tag ti is written by the code being parsed */
CC_PRIVATE __attribute__((noinline)) void replay_tag_write_log(cc::Context *c,
                                                               uint32_t ti)
{
    drrec *r = c->dr;

    tk_set(r, ti, nullptr);
    if (r->open && ti < r->t0 && ti >= r->ntag_bi &&
        !wm_has(&r->wm, static_cast<uint64_t>(cc::W_TAG) << 32 | ti))
        r->fail |=
            1u << cc::
                F_UNHOOKED; /* (an older tag the reads did not reach: the entry would miss the write) */
}

/* ---------------- opening and closing ---------------- */

static void *grow(void *p, uint32_t *cap, uint32_t need, size_t el)
{
    if (need <= *cap)
        return p;
    *cap = need + need / 2 + 1024;
    return realloc(p, static_cast<size_t>(*cap) * el);
}

/* the TU's own tables back */
static void rec_stop(cc::Context *c)
{
    drrec *r = c->dr;

    if (c->tyhash == r->rt)
        c->tyhash = r->real, c->tyhcap = r->realcap;
    if (c->fnhash == r->rf)
        c->fnhash = r->freal, c->fnhcap = r->frealcap, c->nfn = r->fnreal;
    c->ptr_lo = 1;
    c->dr_on = 0;
    r->open = false;
    r->chk = nullptr;
}

static void rec_open(cc::Context *c, uint64_t b, const void *he, uint32_t base,
                     unsigned ctr, uint32_t span)
{
    drrec *r = c->dr;

    r->open = true;
    r->b = b, r->he = he, r->base = base, r->ctr = ctr, r->span = span;
    r->ntot = pp::hit_token_count(he);
    r->pack = pack_key(c);
    r->s0 = c->nsym, r->t0 = c->ntag, r->y0 = c->nty, r->n0 = c->nnode,
    r->l0 = c->nlist;
    r->i0 = c->nipool, r->f0 = c->nfpool, r->st0 = c->nstr, r->a0 = c->nattr,
    r->r0 = c->nparams;
    r->as0 = c->nasm, r->lb0 = c->nlabel, r->tl0 = c->ntoplevel,
    r->tla0 = c->ntlasm;
    r->lzseen = c->nlzf;
    r->lzf0 = c->nlzf, r->lzt0 = c->nlzt, r->lzs0 = c->nlzs, r->pw0 = c->npweak;
    r->npack0 = c->npack, r->errors0 = c->errors, r->ndiag0 = c->ndiag,
    r->pperr0 = pp::error_count(c->p);
    memcpy(r->cplx0, c->cplx, sizeof(r->cplx0));
    r->fail = 0;
    if (r->hn) {
        memset(r->hs, 0, r->hcap * sizeof(uint64_t));
        r->hn = 0;
    }
    r->rds.n = 0;
    wm_clear(&r->wm);
    r->ws.n = r->wt.n = r->wy.n = r->wa.n = r->wst.n = r->wl.n = 0;
    r->wf.n = r->wp.n = r->wb.n = r->wv.n = r->work.n = 0;
    r->ops.n = r->opar.n = 0;
    if (dr_check) {
        r->ssym = static_cast<cc::sym *>(
            grow(r->ssym, &r->csym, c->nsym, sizeof(cc::sym)));
        memcpy(r->ssym, c->syms, c->nsym * sizeof(cc::sym));
        r->stag = static_cast<cc::tag *>(
            grow(r->stag, &r->ctag, c->ntag, sizeof(cc::tag)));
        memcpy(r->stag, c->tags, c->ntag * sizeof(cc::tag));
        r->sty = static_cast<cc::ctype *>(
            grow(r->sty, &r->cty, c->nty, sizeof(cc::ctype)));
        memcpy(r->sty, c->ty, c->nty * sizeof(cc::ctype));
        r->sattr = static_cast<attrs *>(
            grow(r->sattr, &r->cattr, c->nattr, sizeof(attrs)));
        memcpy(r->sattr, c->attr, c->nattr * sizeof(attrs));
    }
    if (!r->rt)
        r->rt =
            static_cast<uint32_t *>(calloc(r->rcap = 1024, sizeof(uint32_t)));
    else if (r->rn)
        memset(r->rt, 0, r->rcap * sizeof(uint32_t));
    r->rn = 0;
    if (!r->rf)
        r->rf =
            static_cast<uint32_t *>(calloc(r->rfcap = 256, sizeof(uint32_t)));
    else if (r->rfn)
        memset(r->rf, 0, r->rfcap * sizeof(uint32_t));
    r->rfn = 0;
    r->real = c->tyhash, r->realcap = c->tyhcap;
    c->tyhash = r->rt, c->tyhcap = r->rcap;
    r->freal = c->fnhash, r->frealcap = c->fnhcap, r->fnreal = c->nfn;
    c->fnhash = r->rf, c->fnhcap = r->rfcap;
    c->ptr_lo = c->nty;
    c->dr_on = 1;
    count(cc::S_OPEN, 0);
}

/* ---------------- translation (A's indices to CC_COMPLEX_BINARY's) ---------------- */

struct trx {
    cc::Context *c; /* CC_COMPLEX_BINARY (check: A) */
    const drent *e;
    drrec *r;
    bool check, bad;
    int64_t ds, dt, dn, dl, di, df, dr,
        da; /* own records: CC_COMPLEX_BINARY start - A start */
    uint32_t baseB;
    char *heapB;
};

static int64_t wfind(const drent *e, int k, uint32_t a)
{
    const uint64_t *v = e->wk[k];
    uint32_t m = e->wmask[static_cast<size_t>(k)];

    for (uint32_t j = hmix(static_cast<uint64_t>(a) + 1) & m;;
         j = (j + 1) & m) {
        uint64_t x = v[j];

        if (!x)
            return -1;
        if (static_cast<uint32_t>(x >> 32) == a + 1)
            return static_cast<int64_t>(static_cast<uint32_t>(x));
    }
}

/* a W member's CC_COMPLEX_BINARY index (check: present) */
static uint32_t tr_w(trx *x, int k, uint32_t a, bool *ok)
{
    int64_t p = wfind(x->e, k, a);

    if (p < 0) {
        *ok = false;
        return 0;
    }
    *ok = true;
    if (x->check)
        return a;
    return x->r->slot[k][p] - 1;
}

static uint32_t tr_ty(trx *x, uint32_t a)
{
    const drent *e = x->e;
    bool ok;
    uint32_t b;

    if (a < e->nty_bi)
        return a;
    if (a >= e->y0 && a < e->y1) {
        if (x->check) {
            return a;
        } else {
            return x->r->tymap[a - e->y0];
        }
    }
    b = tr_w(x, cc::W_TY, a, &ok);
    if (!ok)
        x->bad = true;
    return b;
}

static uint64_t tr(trx *x, int k, uint64_t v64)
{
    const drent *e = x->e;
    uint32_t v = static_cast<uint32_t>(v64), b;
    bool ok;

    switch (k) {
    case cc::K_IMM:
    case cc::K_PARAMS:
    case cc::K_SELF:
        return v64;
    case cc::K_LOC:
        if (!v)
            return 0;
        if (v - e->base < e->span) {
            if (x->check) {
                return v;
            } else {
                return x->baseB + (v - e->base);
            }
        }
        x->bad = true;
        return 0;
    case cc::K_SHADOW:
    case cc::K_SYM:
        if (!v)
            return 0;
        if (v >= e->s0 && v < e->s1) {
            if (x->check) {
                return v;
            } else {
                return static_cast<uint32_t>(v + x->ds);
            }
        }
        b = tr_w(x, cc::W_SYM, v, &ok);
        if (ok)
            return b;
        if (v < e->nsym_bi)
            return v;
        if (k == cc::K_SYM)
            x->bad = true;
        return 0;
    case cc::K_TAG:
        if (!v)
            return 0;
        if (v >= e->t0 && v < e->t1) {
            if (x->check) {
                return v;
            } else {
                return static_cast<uint32_t>(v + x->dt);
            }
        }
        b = tr_w(x, cc::W_TAG, v, &ok);
        if (ok)
            return b;
        if (v < e->ntag_bi)
            return v;
        x->bad = true;
        return 0;
    case cc::K_TYPE:
        return AST_QUALIFIED_TYPE(tr_ty(x, AST_QUALIFIED_TYPE_INDEX(v)),
                                  AST_QUALIFIED_TYPE_QUALIFIERS(v));
    case cc::K_TIDX:
        return tr_ty(x, v);
    case cc::K_NODE:
        if (!v)
            return 0;
        if (v >= e->n0 && v < e->n1) {
            if (x->check) {
                return v;
            } else {
                return static_cast<uint32_t>(v + x->dn);
            }
        }
        x->bad = true;
        return 0;
    case cc::K_LIST:
        if (v >= e->l0 && v <= e->l1) /* (as rel_one) */
        {
            if (x->check) {
                return v;
            } else {
                return static_cast<uint32_t>(v + x->dl);
            }
        }
        if (!v)
            return 0;
        b = tr_w(x, cc::W_LIST, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    case cc::K_LIST1: {
        if (v) {
            return tr(x, cc::K_LIST, v - 1) + 1;
        } else {
            return 0;
        }
    }
    case cc::K_LISTO: {
        if (v >= e->l0 && v <= e->l1 && !x->check) {
            return static_cast<uint32_t>(v + x->dl);
        } else {
            return v;
        }
    }
    case cc::K_IPOOL:
        if (v >= e->i0 && v < e->i1) {
            if (x->check) {
                return v;
            } else {
                return static_cast<uint32_t>(v + x->di);
            }
        }
        x->bad = true;
        return 0;
    case cc::K_FPOOL:
        if (v >= e->f0 && v < e->f1) {
            if (x->check) {
                return v;
            } else {
                return static_cast<uint32_t>(v + x->df);
            }
        }
        x->bad = true;
        return 0;
    case cc::K_STR:
        if (!v)
            return 0;
        if (v >= e->r0 && v < e->r1) {
            if (x->check) {
                return v;
            } else {
                return static_cast<uint32_t>(v + x->dr);
            }
        }
        b = tr_w(x, cc::W_STR, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    case cc::K_STR1: {
        if (v) {
            return tr(x, cc::K_STR, v - 1) + 1;
        } else {
            return 0;
        }
    }
    case cc::K_ATTR:
        if (!v)
            return 0;
        if (v >= e->a0 && v < e->a1) {
            if (x->check) {
                return v;
            } else {
                return static_cast<uint32_t>(v + x->da);
            }
        }
        b = tr_w(x, cc::W_ATTR, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    default:
        x->bad = true;
        return 0;
    }
}

/* a record's refs, in place */
static void tr_rec(trx *x, void *rec, common::vspan_range<const fd> f,
                   uint32_t self)
{
    for (auto &entry : f) {
        if (entry.kind == cc::K_IMM)
            continue;
        if (entry.kind == cc::K_SELF) {
            if (!x->check)
                wr(rec, entry, self);
            continue;
        }
        {
            uint64_t v = tr(x, entry.kind, rd(rec, entry));

            if (!x->check)
                wr(rec, entry, v);
        }
    }
}

/* ---------------- closing: publish ---------------- */

static void fail_count(uint32_t fail, uint64_t tok)
{
    for (int i = 0; i < cc::F_N; i++)
        if (fail & (1u << i)) {
            ADD(st_fail[i], 1);
            ADD(st_failtok[i], tok);
            return; /* (the first reason) */
        }
}

static uint64_t opt_sig(const cc::Options *o)
{
    uint64_t sig = static_cast<uint64_t>(o->target) |
                   static_cast<uint64_t>(!!o->unsigned_char) << 8 |
                   static_cast<uint64_t>(!!o->ms_anon) << 9 |
                   static_cast<uint64_t>(!!o->short_wchar) << 10 |
                   static_cast<uint64_t>(o->std) << 11 |
                   static_cast<uint64_t>(!!o->implicit_int) << 20 |
                   static_cast<uint64_t>(!!o->gnu89_inline) << 21 |
                   static_cast<uint64_t>(!!o->instrument) << 22 |
                   static_cast<uint64_t>(!!o->general_regs_only) << 23 |
                   static_cast<uint64_t>(!!o->no_builtin) << 24 |
                   static_cast<uint64_t>(!!o->implicit_fn) << 25 |
                   static_cast<uint64_t>(!!o->emit) << 26 |
                   static_cast<uint64_t>(!!o->fast_math) << 27 |
                   static_cast<uint64_t>(!!o->c2y) << 28 |
                   static_cast<uint64_t>(o->strict_flex_arrays) << 29 |
                   static_cast<uint64_t>(!!o->ms_bitfields) << 31;
    for (auto disabled_builtin : o->disabled_builtins)
        sig = (sig ^ disabled_builtin) * UINT64_C(1099511628211);
    if (PP_IS_X86_64(o->target)) {
        auto sets = std::to_array<const x86_features *>(
            {&o->x86_features, &o->x86_disabled, &o->x86_raw,
             &o->x86_override_on, &o->x86_override_off});
        sig = (sig ^ static_cast<uint64_t>(o->x86_features_set)) *
              UINT64_C(1099511628211);
        for (auto &set : sets)
            for (unsigned long bit : set->bits)
                sig = (sig ^ bit) * UINT64_C(1099511628211);
    }
    return sig;
}

/* copy n bytes of the A heap at p into the entry heap: its offset + 1; 0 if p is not the region's */
static uint32_t heap_piece(cvec *h, const cc::Context *c, size_t heap0,
                           const void *p, size_t n, bool *bad)
{
    uint32_t at;

    if (!p)
        return 0;
    if (static_cast<const char *>(p) < c->heap + heap0 ||
        static_cast<const char *>(p) + n > c->hp) {
        *bad = true;
        return 0;
    }
    at = (h->n + 15) & ~15u;
    VGROW_SIZE(*h, at - h->n + n);
    memset(h->v + h->n, 0, at - h->n);
    memcpy(h->v + at, p, n);
    h->n = at + static_cast<uint32_t>(n);
    return at + 1;
}

typedef VEC(drrel) relvec;
struct relset {
    relvec g;
    VEC(uint32_t) d[cc::RO_DA + 1];
};

/* the relocation of field f (value v64) of an own record at byte offset off; false: unmapped */
static inline __attribute__((always_inline)) bool
rel_one(const drent *e, relset *rl, uint32_t off, fd f, uint64_t v64)
{
    uint32_t v = static_cast<uint32_t>(v64), ix;
    int64_t p;
    drrel x = {.off = off + f.off,
               .op = 0,
               .size = static_cast<uint8_t>(f.size),
               .wk = 0,
               ._pad = 0,
               .arg = 0};
    int k = f.kind;

    switch (k) {
    case cc::K_IMM:
    case cc::K_PARAMS:
        return true;
    case cc::K_LOC: /* (rel_locs: every one in the region) */
        return !v || v - e->base < e->span;
    case cc::K_SHADOW:
    case cc::K_SYM:
        if (!v)
            return true;
        if (v >= e->s0 && v < e->s1) {
            x.op = cc::RO_DS;
            break;
        }
        if ((p = wfind(e, cc::W_SYM, v)) >= 0) {
            x.op = cc::RO_W, x.wk = cc::W_SYM, x.arg = static_cast<uint32_t>(p);
            break;
        }
        if (v < e->nsym_bi)
            return true;
        if (k == cc::K_SYM)
            return false;
        x.op = cc::RO_ZERO;
        break;
    case cc::K_TAG:
        if (!v)
            return true;
        if (v >= e->t0 && v < e->t1) {
            x.op = cc::RO_DT;
            break;
        }
        if ((p = wfind(e, cc::W_TAG, v)) >= 0) {
            x.op = cc::RO_W, x.wk = cc::W_TAG, x.arg = static_cast<uint32_t>(p);
            break;
        }
        return v < e->ntag_bi;
    case cc::K_TYPE:
    case cc::K_TIDX: {
        if (k == cc::K_TYPE) {
            ix = AST_QUALIFIED_TYPE_INDEX(v);
        } else {
            ix = v;
        }
    }
        if (ix < e->nty_bi)
            return true;
        if (ix >= e->y0 && ix < e->y1) {
            x.op = k == cc::K_TYPE ? cc::RO_TYOWN : cc::RO_TIOWN,
            x.arg = ix - e->y0;
            break;
        }
        if ((p = wfind(e, cc::W_TY, ix)) < 0)
            return false;
        x.op = k == cc::K_TYPE ? cc::RO_TYW : cc::RO_TIW,
        x.arg = static_cast<uint32_t>(p);
        break;
    case cc::K_NODE:
        if (!v)
            return true;
        if (v < e->n0 || v >= e->n1)
            return false;
        x.op = cc::RO_DN;
        break;
    case cc::K_LIST:
    case cc::K_LIST1:
    case cc::K_LISTO:
        if (k == cc::K_LIST1) {
            if (!v)
                return true;
            v--;
        }
        if (v >= e->l0 &&
            v <=
                e->l1) { /* (l1: an empty list at the end, e.g. f(void)'s parameters) */
            x.op = cc::RO_DL;
            break;
        }
        if (!v || k == cc::K_LISTO)
            return true;
        if ((p = wfind(e, cc::W_LIST, v)) < 0)
            return false;
        x.op = k == cc::K_LIST1 ? cc::RO_W1 : cc::RO_W, x.wk = cc::W_LIST,
        x.arg = static_cast<uint32_t>(p);
        break;
    case cc::K_IPOOL:
    case cc::K_FPOOL:
        if (k == cc::K_IPOOL ? v < e->i0 || v >= e->i1
                             : v < e->f0 || v >= e->f1)
            return false;
        if (k == cc::K_IPOOL) {
            x.op = cc::RO_DI;
        } else {
            x.op = cc::RO_DF;
        }
        break;
    case cc::K_STR:
    case cc::K_STR1:
        if (!v)
            return true;
        if (k == cc::K_STR1 && !--v)
            return true;
        if (v >= e->r0 && v < e->r1) {
            x.op = cc::RO_DR;
            break;
        }
        if ((p = wfind(e, cc::W_STR, v)) < 0)
            return false;
        x.op = k == cc::K_STR1 ? cc::RO_W1 : cc::RO_W, x.wk = cc::W_STR,
        x.arg = static_cast<uint32_t>(p);
        break;
    case cc::K_ATTR:
        if (!v)
            return true;
        if (v >= e->a0 && v < e->a1) {
            x.op = cc::RO_DA;
            break;
        }
        if ((p = wfind(e, cc::W_ATTR, v)) < 0)
            return false;
        x.op = cc::RO_W, x.wk = cc::W_ATTR, x.arg = static_cast<uint32_t>(p);
        break;
    default:
        return false;
    }
    if (x.op <= cc::RO_DA && x.size == 4)
        VPUSH(rl->d[x.op], x.off);
    else
        VPUSH(rl->g, x);
    return true;
}

static inline bool rel_rec(const drent *e, relset *rl, uint32_t off,
                           const void *rec, common::vspan_range<const fd> f)
{
    bool ok = true;

    for (auto &entry : f)
        ok &= rel_one(e, rl, off, entry, rd(rec, entry));
    return ok;
}

/* the relocation lists of e's own records (e->syms ... and the field pieces of e->heap); built at the
 * entry's first valid hit (rel_ready: about 40 % of the entries never get one), at publish under VCC_DRCHECK */
static bool rel_build(drent *e)
{
    const char *h = e->heap;
    relset rl[cc::RA_N] = {nullptr};
    fd f[24], sf[2] = {FD(pp::diag_span, b, cc::K_LOC),
                       FD(pp::diag_span, e, cc::K_LOC)};
    int n;
    bool ok = true;

#define R1(AST_TYPE, rec, fl, k)                                               \
    (ok &=                                                                     \
     rel_one(e, rs, off, FD(AST_TYPE, fl, k), rd(rec, FD(AST_TYPE, fl, k))))
    for (uint32_t i = 0; i < e->s1 - e->s0; i++) {
        const cc::sym *y = &e->syms[i];
        uint32_t off = i * static_cast<uint32_t>(sizeof(cc::sym));
        relset *rs = &rl[cc::RA_SYM];

#define X(fl, k)                                                               \
    if (offsetof(cc::sym, fl) != offsetof(cc::sym, val) ||                     \
        y->kind == cc::CC_SYMBOL_NAMESPACE_TAG)                                \
        R1(cc::sym, y, fl, k);
        SYM_REFS(X)
#undef X
    }
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        n = tag_fd(&e->tags[i], f);
        ok &= rel_rec(e, &rl[cc::RA_TAG],
                      i * static_cast<uint32_t>(sizeof(cc::tag)), &e->tags[i],
                      common::vspan(f, n));
    }
    for (uint32_t i = 0; i < e->n1 - e->n0; i++) {
        const cc::node *y = &e->nodes[i];
        uint32_t off = i * static_cast<uint32_t>(sizeof(cc::node));
        relset *rs = &rl[cc::RA_NODE];
        uint8_t k[3];

        node_kinds(y, k); /* (node_fd: op..aux a value) */
        R1(cc::node, y, ty, cc::K_TYPE);
        R1(cc::node, y, loc, cc::K_LOC);
        ok &= rel_one(e, rs, off, FD(cc::node, a, k[0]), y->a);
        ok &= rel_one(e, rs, off, FD(cc::node, b, k[1]), y->b);
        ok &= rel_one(e, rs, off, FD(cc::node, c, k[2]), y->c);
        ok &= rel_rec(e, &rl[cc::RA_SPAN],
                      i * static_cast<uint32_t>(sizeof(pp::diag_span)),
                      &e->spans[i], sf);
    }
    for (uint32_t i = 0; i < e->l1 - e->l0; i++)
        if (e->lk[i] != cc::K_IMM && e->lk[i] != LK_DEAD)
            ok &= rel_one(e, &rl[cc::RA_LIST], i * 4,
                          VCC_LITERAL(fd, 0, 4, e->lk[i]), e->lists[i]);
    n = attr_fd(f);
    for (uint32_t i = 0; i < e->a1 - e->a0; i++)
        ok &= rel_rec(e, &rl[cc::RA_ATTR],
                      i * static_cast<uint32_t>(sizeof(attrs)), &e->attr[i],
                      common::vspan(f, n));
    for (uint32_t i = 0; i < e->nfpc; i += 2)
        for (uint32_t k = 0; k + 1 < e->fpc[i + 1]; k++) {
            uint32_t off =
                e->fpc[i] + k * static_cast<uint32_t>(sizeof(cc::field));
            const auto *y = reinterpret_cast<const cc::field *>(h + off);
            relset *rs = &rl[cc::RA_HEAP];

#define X(fl, kk) R1(cc::field, y, fl, kk);
            FIELD_REFS(X)
#undef X
        }
#undef R1
    for (int a = 0; a < cc::RA_N; a++) {
        uint32_t t = 0;

        e->rel[static_cast<size_t>(a)] = rl[a].g.v, e->nrel[a] = rl[a].g.n;
        for (int k = 0; k <= cc::RO_DA; k++)
            e->dn[static_cast<size_t>(a)][k] = t, t += rl[a].d[k].n;
        e->dn[a][cc::RO_DA + 1] = t;
        e->dof[a] = static_cast<uint32_t *>(malloc((t + 1) * sizeof(uint32_t)));
        for (int k = 0; k <= cc::RO_DA; k++) {
            if (rl[static_cast<size_t>(a)].d[k].n)
                memcpy(e->dof[static_cast<size_t>(a)] + e->dn[a][k],
                       rl[a].d[k].v,
                       rl[static_cast<size_t>(a)].d[k].n * sizeof(uint32_t));
            free(rl[static_cast<size_t>(a)].d[k].v);
        }
    }
    return ok;
}

/* e's relocation lists are built (by this thread now, if no one has begun); false: unmapped, or another
 * thread is building them (that hit parses) */
static bool rel_ready(drent *e)
{
    uint8_t s = std::atomic_load_explicit(&e->rst, std::memory_order_acquire);

    if (s == 2) [[likely]]
        return true;
    if (s == 0 && std::atomic_compare_exchange_strong_explicit(
                      &e->rst, &s, 1, std::memory_order_acq_rel,
                      std::memory_order_acquire)) {
        uint64_t t0 = ticks(), b = 0;
        bool ok = rel_build(e);

        for (int k = 0; k < cc::RA_N; k++)
            b += e->nrel[k] * sizeof(drrel) + e->dn[k][cc::RO_DA + 1] * 4;
        ADD(dr_mem, b);
        ADD(st_bytes, b);
        if (!ok)
            ADD(st_fail[cc::F_UNMAPPED], 1);
        ADD(tk_close, ticks() - t0);
        uint8_t state = 3;
        if (ok)
            state = 2;
        e->rst.store(state, std::memory_order_release);
        return ok;
    }
    return false;
}

/* apply the relocations of array a to its copy at base */
static void rel_apply(const trx *x, char *base, int a)
{
    const struct drrec *r = x->r;
    std::array<const int64_t, 8> d = {x->ds, x->dt, x->dn, x->dl,
                                      x->di, x->df, x->dr, x->da};
    const drrel *rl = x->e->rel[a];
    uint32_t n = x->e->nrel[static_cast<size_t>(a)];
    const uint32_t *dof = x->e->dof[a], *dn = x->e->dn[a];

    for (int k = 0; k <= cc::RO_DA; k++) {
        auto dk = static_cast<uint32_t>(d[static_cast<size_t>(k)]);

        if (!dk)
            continue;
        for (uint32_t i = dn[k]; i < dn[k + 1]; i++) {
            uint32_t v;

            memcpy(&v, base + dof[i], 4);
            v += dk;
            memcpy(base + dof[i], &v, 4);
        }
    }

    for (auto &entry : common::vspan(rl, n)) {
        const drrel *q = &entry;
        char *p = base + q->off;
        uint64_t v = rdz(p, q->size);

        switch (q->op) {
        case cc::RO_ZERO:
            v = 0;
            break;
        case cc::RO_W:
            v = r->slot[q->wk][q->arg] - 1;
            break;
        case cc::RO_W1:
            v = r->slot[q->wk][q->arg];
            break;
        case cc::RO_TYOWN:
            v = AST_QUALIFIED_TYPE(r->tymap[q->arg],
                                   AST_QUALIFIED_TYPE_QUALIFIERS((uint32_t)v));
            break;
        case cc::RO_TYW:
            v = AST_QUALIFIED_TYPE(r->slot[cc::W_TY][q->arg] - 1,
                                   AST_QUALIFIED_TYPE_QUALIFIERS((uint32_t)v));
            break;
        case cc::RO_TIOWN:
            v = r->tymap[q->arg];
            break;
        case cc::RO_TIW:
            v = r->slot[cc::W_TY][q->arg] - 1;
            break;
        default:
            v = static_cast<uint32_t>(v + static_cast<uint64_t>(d[q->op]));
            break;
        }
        wrz(p, q->size, v);
    }
}

/* the locations of copied own records: + (CC_COMPLEX_BINARY base - A base), 0 stays */
#define REL_LOC(x_, lb_) ((x_) = (x_) ? (x_) + (lb_) : 0)

static void drcheck(cc::Context *c);

/*
 * Worth it?  A replay saves parsing the tokens outside lazy bodies (those are
 * skipped cheaply either way) and costs recording, validating W and copying
 * the own records (DR_*COST): false if the saving is below gain/10 of the cost.
 */
static bool dr_pays(uint64_t tok, uint64_t lzt, uint64_t nw, uint64_t own)
{
    return (tok > lzt ? tok - lzt : 0) * DR_TOKCOST * 10 >=
           (nw * DR_WCOST + own * DR_OWNCOST + DR_FIXCOST) * dr_gain;
}

static uint64_t w_count(const struct drrec *r)
{
    return static_cast<uint64_t>(r->ws.n) + r->wt.n + r->wy.n + r->wa.n +
           r->wst.n + r->wl.n;
}

/*
 * A lazy body the region kept, in CC_COMPLEX_BINARY: its tokens are in the header cache entry
 * z.e, which is immutable and the same in every TU replaying the region, so
 * only its indices and locations move.
 */
static cc::LazyFunction lz_tr(const drent *e, const cc::LazyFunction *a,
                              int64_t ds, int64_t dl, uint32_t lb,
                              uint32_t nlzt)
{
    cc::LazyFunction b = *a;

    b.sym = static_cast<uint32_t>(a->sym + ds);
    b.wm = static_cast<uint32_t>(a->wm + ds);
    if (a->psyms >= e->l0 && a->psyms <= e->l1)
        b.psyms = static_cast<uint32_t>(a->psyms + dl);
    b.tk = nlzt;
    REL_LOC(b.loc, lb);
    REL_LOC(b.plb, lb);
    REL_LOC(b.ple, lb);
    REL_LOC(b.z.base, lb);
    REL_LOC(b.z.rloc, lb);
    return b;
}

/* a lazy body's indices and locations map (lz_tr) */
static bool lz_ok(const drent *e, const cc::LazyFunction *a)
{
#define LOC_OK(v) (!(v) || (v) - e->base <= e->span)
    return a->hc && !a->done && !a->ntk && a->sym >= e->s0 && a->sym < e->s1 &&
           a->wm >= e->s0 && a->wm <= e->s1 &&
           (!a->npsyms ||
            (a->psyms >= e->l0 && a->psyms + a->npsyms <= e->l1)) &&
           LOC_OK(a->loc) && LOC_OK(a->plb) && LOC_OK(a->ple) &&
           LOC_OK(a->z.base) && LOC_OK(a->z.rloc);
#undef LOC_OK
}

static bool lz_eq(const cc::LazyFunction *a, const cc::LazyFunction *b)
{
    return a->sym == b->sym && a->tk == b->tk && a->ntk == b->ntk &&
           a->wm == b->wm && a->name == b->name && a->loc == b->loc &&
           (!a->npsyms || a->psyms == b->psyms) && a->npsyms == b->npsyms &&
           a->plb == b->plb && a->ple == b->ple && a->done == b->done &&
           a->hc == b->hc && a->z.e == b->z.e && a->z.open == b->z.open &&
           a->z.close == b->z.close && a->z.base == b->z.base &&
           a->z.cbase == b->z.cbase && a->z.ci == b->z.ci && a->z.k == b->z.k &&
           a->z.rloc == b->z.rloc && a->z.rflags == b->z.rflags &&
           a->pack == b->pack;
}

/* what the region's own tokens did that stops an entry (all: also diagnostics and _Complex) */
static uint32_t own_fail(cc::Context *c, drrec *r, bool all)
{
    uint32_t fail = 0;

    if (all && (c->errors != r->errors0 || c->ndiag != r->ndiag0 ||
                pp::error_count(c->p) != r->pperr0))
        fail |= 1u << cc::F_DIAG;
    if (c->npack != r->npack0)
        fail |= 1u << cc::F_PRAGMA;
    if (c->nlzt != r->lzt0 || c->nlzs != r->lzs0)
        fail |=
            1u << cc::
                F_LAZY; /* (a body kept as tokens of its own: not replayed) */
    for (uint32_t i = all ? r->lzf0 : r->lzseen; i < c->nlzf;
         i++) /* (early: only the new ones) */
        if (!c->lzf[i].hc || c->lzf[i].done)
            fail |= 1u << cc::F_LAZY;
    r->lzseen = c->nlzf;
    if (c->nlabel != r->lb0)
        fail |= 1u << cc::F_LABEL;
    if (c->nasm != r->as0 || c->ntlasm != r->tla0)
        fail |= 1u << cc::F_ASM;
    if (all && memcmp(r->cplx0, c->cplx, sizeof(r->cplx0)))
        fail |= 1u << cc::F_CPLX;
    if (c->npweak != r->pw0)
        fail |= 1u << cc::F_WEAK;
    return fail;
}

/* a recording that cannot publish any more (see own_fail): stopped at once, not at the region's end */
static void rec_doomed(cc::Context *c, uint32_t fail)
{
    drrec *r = c->dr;
    uint64_t tok = pp::token_count(c->p) - 1 - r->b;

    rec_stop(c);
    count(cc::S_NOPUB, tok);
    fail_count(fail, tok);
    never_note(r->he, r->ctr, r->pack, opt_sig(c->o),
               fail & (F_OWN | 1u << cc::F_GAIN) ? NEVER_AFTER : 1);
}

static void rec_close(cc::Context *c, uint64_t endpos)
{
    drrec *r = c->dr;
    uint64_t tok = endpos - r->b;
    uint32_t fail = r->fail;
    drent *e;
    trx x;
    fd f[24];
    int n;
    cvec hp = {.v = nullptr};
    size_t heap0 = r->heap0;
    VEC(uint32_t) fpc = {.v = nullptr};
    VEC(xrec)
    xs = {.v = nullptr}, xt = {.v = nullptr}, xa = {.v = nullptr},
    xy = {.v = nullptr};
    uint32_t ownty = 0;

    {
        const drent *chk = r->chk;

        rec_stop(c);
        if (chk) {
            r->chk = chk;
            drcheck(c);
            r->chk = nullptr;
            return;
        }
    }
    fail |= own_fail(c, r, true);
    if (fail)
        goto nopub;
    if (!dr_check) { /* (before building the entry) */
        uint64_t lzt = 0;

        for (uint32_t i = r->lzf0; i < c->nlzf; i++)
            lzt += c->lzf[i].z.close - c->lzf[i].z.open + 1;
        if (!dr_pays(tok, lzt, w_count(r),
                     (c->nsym - r->s0) + (c->ntag - r->t0) +
                         (c->nnode - r->n0) + r->ops.n)) {
            fail |= 1u << cc::F_GAIN;
            goto nopub;
        }
    }

    /* writes to W (and, with VCC_DRCHECK, to anything else older) */
    for (uint32_t i = 0; i < r->ws.n; i++) {
        const cc::sym *a = &r->ws.v[i].s, *b = &c->syms[r->ws.v[i].a];
        xrec w = {.w = i, .mask = 0, .u = {.s = *b}};

        if (!memcmp(a, b, sizeof(cc::sym)))
            continue;
        n = sym_fd(a, f);
        for (int k = 0; k < n; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (w.mask)
            VPUSH(xs, w);
    }
    for (uint32_t i = 0; i < r->wt.n; i++) {
        const wtag *a = &r->wt.v[i];
        const cc::tag *b = &c->tags[a->a];
        xrec w = {.w = i, .mask = 0, .u = {.t = *b}};

        n = tag_fd(&a->t, f);
        for (int k = 0; k < n; k++)
            if (rd(&a->t, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (a->t.f != b->f)
            w.mask |= XF_F;
        else if (b->f && a->t.nfield &&
                 memcmp(&r->wf.v[a->fo], b->f, a->t.nfield * sizeof(cc::field)))
            fail |= 1u << cc::F_TYWRITE;
        if (w.mask)
            VPUSH(xt, w);
    }
    for (uint32_t i = 0; i < r->wy.n; i++) {
        const cc::ctype *a = &r->wy.v[i].t, *b = &c->ty[r->wy.v[i].a];
        xrec w = {.w = i, .mask = 0, .u = {.y = *b}};

        if (!memcmp(a, b, sizeof(cc::ctype)))
            continue;
        if (r->wy.v[i].intern || !is_tagkind(a->kind) ||
            (a->flags &
             (cc::AST_TYPE_FLAG_ALIGNED | cc::AST_TYPE_FLAG_ATOMIC))) {
            fail |=
                1u << cc::
                    F_TYWRITE; /* (an interned type: its hash would change) */
            continue;
        }
        n = ty_fd(a, f);
        for (int k = 0; k < n; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        VPUSH(xy, w);
    }
    for (uint32_t i = 0; i < r->wa.n; i++) {
        const attrs *a = &r->wa.v[i].r, *b = &c->attr[r->wa.v[i].a];
        xrec w = {.w = i, .mask = 0, .u = {.r = *b}};

        n = attr_fd(f);
        for (int k = 0; k < n; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (w.mask)
            VPUSH(xa, w);
    }
    for (const auto &item : common::vspan(r->wl.v, r->wl.n))
        if (memcmp(&r->wv.v[item.vo], &c->lists[item.a],
                   item.n * sizeof(uint32_t)))
            fail |= 1u << cc::F_LISTWRITE;
    if (dr_check) {
        for (uint32_t i = 1; i < r->s0; i++)
            if (memcmp(&r->ssym[i], &c->syms[i], sizeof(cc::sym)) &&
                !wm_has(&r->wm, static_cast<uint64_t>(cc::W_SYM) << 32 | i))
                fail |= 1u << cc::F_UNHOOKED;
        for (uint32_t i = 1; i < r->t0; i++)
            if (memcmp(&r->stag[i], &c->tags[i], sizeof(cc::tag)) &&
                !wm_has(&r->wm, static_cast<uint64_t>(cc::W_TAG) << 32 | i))
                fail |= 1u << cc::F_UNHOOKED;
        for (uint32_t i = 0; i < r->y0; i++)
            if (memcmp(&r->sty[i], &c->ty[i], sizeof(cc::ctype)) &&
                !wm_has(&r->wm, static_cast<uint64_t>(cc::W_TY) << 32 | i))
                fail |= 1u << cc::F_UNHOOKED;
        for (uint32_t i = 1; i < r->a0; i++)
            if (memcmp(&r->sattr[i], &c->attr[i], sizeof(attrs)) &&
                !wm_has(&r->wm, static_cast<uint64_t>(cc::W_ATTR) << 32 | i))
                fail |= 1u << cc::F_UNHOOKED;
    }
    for (uint32_t i = r->tl0; i < c->ntoplevel; i++)
        if (c->toplevel[i] < r->s0)
            fail |= 1u << cc::F_EXTBIND;
    if (fail)
        goto nopub;

    /* the entry */
    e = static_cast<drent *>(calloc(1, sizeof(drent)));
    e->he = r->he, e->ctr = r->ctr, e->pack = r->pack, e->sig = opt_sig(c->o);
    e->nsym_bi = r->nsym_bi, e->nty_bi = r->nty_bi, e->ntag_bi = r->ntag_bi;
    e->base = r->base, e->span = r->span;
    e->s0 = r->s0, e->s1 = c->nsym, e->t0 = r->t0, e->t1 = c->ntag,
    e->y0 = r->y0, e->y1 = c->nty;
    e->n0 = r->n0, e->n1 = c->nnode, e->l0 = r->l0, e->l1 = c->nlist,
    e->i0 = r->i0, e->i1 = c->nipool;
    e->f0 = r->f0, e->f1 = c->nfpool, e->r0 = r->st0, e->r1 = c->nstr,
    e->a0 = r->a0, e->a1 = c->nattr;
    e->ntok = tok;
    e->prevloc = c->prevloc, e->prevflags = c->prevflags;
    e->rd = static_cast<drread *>(xdup(r->rds.v, r->rds.n * sizeof(drread))),
    e->nrd = r->rds.n;
    {
        uint32_t nw[cc::W_N] = {r->ws.n, r->wt.n,  r->wy.n,
                                r->wa.n, r->wst.n, r->wl.n};

        for (int k = 0; k < cc::W_N; k++) {
            uint32_t cap = 2;

            while (cap < nw[k] * 2)
                cap *= 2;
            e->nw[k] = nw[k];
            e->wmask[static_cast<size_t>(k)] = cap - 1;
            e->wk[k] = static_cast<uint64_t *>(calloc(cap, sizeof(uint64_t)));
            for (uint32_t i = 0; i < nw[k]; i++) {
                uint32_t a = k == cc::W_SYM    ? r->ws.v[i].a
                             : k == cc::W_TAG  ? r->wt.v[i].a
                             : k == cc::W_TY   ? r->wy.v[i].a
                             : k == cc::W_ATTR ? r->wa.v[i].a
                             : k == cc::W_STR  ? r->wst.v[i].a
                                               : r->wl.v[i].a,
                         j;

                for (j = hmix(static_cast<uint64_t>(a) + 1) & (cap - 1);
                     e->wk[k][j]; j = (j + 1) & (cap - 1))
                    ;
                e->wk[k][j] = (static_cast<uint64_t>(a) + 1) << 32 | i;
            }
        }
    }
    /* the W tags' values (tag_known): the tag, its fields, its enumerators, as A had them before the region */
    {
        cvec cb = {.v = nullptr};

        for (uint32_t i = 0; i < r->wt.n; i++) {
            wtag *w = &r->wt.v[i];
            bool ok = true;

            if (w->a < r->ctk && r->tk[w->a]) {
                w->k =
                    r->tk
                        [w->a]; /* (known, and not written since: also before the region) */
                continue;
            }
            cb.n = 0;
#define PUTM(rec, m, nw)                                                       \
    do {                                                                       \
        VGROW(cb, (nw) * 8);                                                   \
        for (size_t q_ = 0; q_ < (nw); q_++) {                                 \
            uint64_t v_ = 0;                                                   \
            size_t k_ =                                                        \
                q_ * 8 + 8 <= sizeof(*(rec)) ? 8 : sizeof(*(rec)) - q_ * 8;    \
            memcpy(&v_, (const char *)(rec) + q_ * 8, k_);                     \
            v_ &= (m)[q_];                                                     \
            memcpy(cb.v + cb.n, &v_, 8);                                       \
            cb.n += 8;                                                         \
        }                                                                      \
    } while (0)
#define PUTR(rec, fdx)                                                         \
    do {                                                                       \
        fd f_ = (fdx);                                                         \
        uint64_t v_ = rd((rec), f_);                                           \
        if (f_.kind == cc::K_TYPE || f_.kind == cc::K_TIDX) {                  \
            uint32_t ix_ = f_.kind == cc::K_TYPE                               \
                               ? AST_QUALIFIED_TYPE_INDEX((uint32_t)v_)        \
                               : (uint32_t)v_;                                 \
            if (ix_ >= r->nty_bi)                                              \
                v_ = f_.kind == cc::K_TYPE                                     \
                         ? AST_QUALIFIED_TYPE_QUALIFIERS((uint32_t)v_) |       \
                               1ull << 40                                      \
                         : 1ull << 40;                                         \
        } else {                                                               \
            v_ = v_ ? 1ull << 41 : 0;                                          \
        }                                                                      \
        VGROW(cb, 8);                                                          \
        memcpy(cb.v + cb.n, &v_, 8);                                           \
        cb.n += 8;                                                             \
    } while (0)
#define CC_EXPRESSION_OPERAND_NAME_APPEND(rec, fds, nf)                        \
    do {                                                                       \
        for (int q_ = 0; q_ < (nf); q_++) {                                    \
            uint64_t v_ = rd((rec), (fds)[q_]);                                \
            int k_ = (fds)[q_].kind;                                           \
            if (k_ == cc::K_LOC || k_ == cc::K_SHADOW)                         \
                continue;                                                      \
            if (k_ == cc::K_TYPE || k_ == cc::K_TIDX) {                        \
                uint32_t ix_ = k_ == cc::K_TYPE                                \
                                   ? AST_QUALIFIED_TYPE_INDEX((uint32_t)v_)    \
                                   : (uint32_t)v_;                             \
                if (ix_ >= r->nty_bi)                                          \
                    v_ = k_ == cc::K_TYPE                                      \
                             ? AST_QUALIFIED_TYPE_QUALIFIERS((uint32_t)v_) |   \
                                   1ull << 40                                  \
                             : 1ull << 40;                                     \
            } else if (k_ != cc::K_IMM) {                                      \
                v_ = v_ ? 1ull << 41 : 0;                                      \
            }                                                                  \
            VGROW(cb, 8);                                                      \
            memcpy(cb.v + cb.n, &v_, 8);                                       \
            cb.n += 8;                                                         \
        }                                                                      \
    } while (0)
            n = tag_fd(&w->t, f);
            CC_EXPRESSION_OPERAND_NAME_APPEND(&w->t, f, n);
            for (uint32_t j = 0; j < w->t.nfield && w->t.f; j++) {
                const cc::field *y = &r->wf.v[w->fo + j];

                PUTM(y, vm_field, FIELD_W);
                PUTR(y, FD(cc::field, ty, cc::K_TYPE));
            }
            if (w->t.nenum) {
                uint32_t lp =
                    wm_find(&r->wm, static_cast<uint64_t>(cc::W_LIST) << 32 |
                                        w->t.enums);

                if (lp == UINT32_MAX)
                    ok = false;
                for (uint32_t j = 0; ok && j < r->wl.v[lp].n; j++) {
                    uint32_t sp =
                        wm_find(&r->wm, static_cast<uint64_t>(cc::W_SYM) << 32 |
                                            r->wv.v[r->wl.v[lp].vo + j]);

                    if (sp == UINT32_MAX) {
                        ok = false;
                        break;
                    }
                    {
                        const cc::sym *y = &r->ws.v[sp].s;

                        if (y->kind != cc::AST_SYMBOL_ENUMERATOR || y->attrs ||
                            y->body || y->next || y->ovl || y->psyms) {
                            ok =
                                false; /* (tag_known pairs only an enumerator's type) */
                            break;
                        }
                        PUTM(y, vm_sym[0], SYM_W); /* (AST_SYMBOL_ENUMERATOR) */
#define X(fl, k)                                                               \
    if ((k) != cc::K_LOC && (k) != cc::K_SHADOW &&                             \
        offsetof(cc::sym, fl) != offsetof(cc::sym, val))                       \
        PUTR(y, FD(cc::sym, fl, k));
                        SYM_REFS(X)
#undef X
                    }
                }
            }
#undef CC_EXPRESSION_OPERAND_NAME_APPEND
#undef PUTM
#undef PUTR
            if (ok) {
                w->k = tc_intern(cb.v, cb.n);
            } else {
                w->k = nullptr;
            }
            if (w->k) { /* (A's tag has these values now too unless the region wrote it) */
                bool wrote = false;

                for (uint32_t j = 0; j < xt.n && !wrote; j++)
                    wrote = xt.v[j].w == i;
                if (!wrote)
                    tk_set(r, w->a, w->k);
            }
        }
        free(cb.v);
    }
    e->ws = static_cast<wsym *>(xdup(r->ws.v, r->ws.n * sizeof(wsym)));
    e->wt = static_cast<wtag *>(xdup(r->wt.v, r->wt.n * sizeof(wtag)));
    e->wy = static_cast<wty *>(xdup(r->wy.v, r->wy.n * sizeof(wty)));
    e->wa = static_cast<wattr *>(xdup(r->wa.v, r->wa.n * sizeof(wattr)));
    e->wst = static_cast<wstr *>(xdup(r->wst.v, r->wst.n * sizeof(wstr)));
    e->wl = static_cast<wlist *>(xdup(r->wl.v, r->wl.n * sizeof(wlist)));
    e->wf =
        static_cast<cc::field *>(xdup(r->wf.v, r->wf.n * sizeof(cc::field)));
    e->wp = static_cast<cc::ast_qualified_type *>(
        xdup(r->wp.v, r->wp.n * sizeof(cc::ast_qualified_type)));
    e->wb = static_cast<char *>(xdup(r->wb.v, r->wb.n));
    e->wv = static_cast<uint32_t *>(xdup(r->wv.v, r->wv.n * sizeof(uint32_t)));
    e->wvp = static_cast<uint32_t *>(malloc((r->wv.n + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < r->wv.n; i++)
        e->wvp[i] =
            r->wv.v[i]
                ? wm_find(&r->wm,
                          static_cast<uint64_t>(cc::W_SYM) << 32 | r->wv.v[i])
                : UINT32_MAX;
    e->ops = static_cast<drop *>(xdup(r->ops.v, r->ops.n * sizeof(drop))),
    e->nops = r->ops.n;
    e->opar = static_cast<cc::ast_qualified_type *>(
        xdup(r->opar.v, r->opar.n * sizeof(cc::ast_qualified_type)));
    e->fin =
        static_cast<cc::ctype *>(malloc((r->ops.n + 1) * sizeof(cc::ctype)));
    x = VCC_LITERAL(trx, c, e, r, true, false, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);

    /* the type log: every own type made by one op, content mappable */
    for (uint32_t i = 0; i < e->nops; i++) {
        drop *o = &e->ops[i];
        const cc::ctype *now = &c->ty[o->a];

        e->fin[i] = *now;
        if (o->a >= e->y0)
            ownty++;
        if (o->op == cc::OP_NEW) {
            if (o->a < e->y0 || now->kind == cc::AST_TYPE_FUNCTION)
                fail |= 1u << cc::F_OPS;
            n = ty_fd(now, f);
            tr_rec(&x, &e->fin[i], common::vspan(f, n), o->a);
        } else if (o->op == cc::OP_FUNC) {
            tr(&x, cc::K_TYPE, o->t.base);
            for (uint32_t k = 0; k < o->t.n; k++)
                tr(&x, cc::K_TYPE, e->opar[o->po + k]);
            if (o->a >= e->y0 &&
                (now->kind != cc::AST_TYPE_FUNCTION ||
                 now->flags != o->t.flags || now->base != o->t.base ||
                 now->n != o->t.n || now->size != 1 || now->align != 4))
                fail |= 1u << cc::F_TYMUT;
        } else {
            cc::ctype t = o->t;

            if (t.kind == cc::AST_TYPE_FUNCTION)
                fail |= 1u << cc::F_OPS;
            n = ty_fd(&t, f);
            tr_rec(&x, &t, common::vspan(f, n), o->a);
            if (o->a >= e->y0) {
                cc::ctype a = o->t, b = *now;

                if (!(a.flags & cc::AST_TYPE_FLAG_ALIGNED))
                    a.canon = b.canon = 0;
                if (memcmp(&a, &b, sizeof(cc::ctype)))
                    fail |= 1u << cc::F_TYMUT;
            }
        }
    }
    if (ownty != e->y1 - e->y0)
        fail |= 1u << cc::F_OPS;

    /* own records */
    /* (rel_build checks that their references map) */
    e->syms = static_cast<cc::sym *>(
        xdup(&c->syms[e->s0], (e->s1 - e->s0) * sizeof(cc::sym)));
    e->tags = static_cast<cc::tag *>(
        xdup(&c->tags[e->t0], (e->t1 - e->t0) * sizeof(cc::tag)));
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        cc::tag *t = &e->tags[i];

        if (t->f) {
            uint32_t at =
                heap_piece(&hp, c, heap0, t->f,
                           (t->nfield + 1) * sizeof(cc::field), &x.bad);

            VPUSH(fpc, at - 1);
            VPUSH(fpc, t->nfield + 1);
            t->f = reinterpret_cast<cc::field *>(static_cast<uintptr_t>(at));
        }
    }
    e->nodes = static_cast<cc::node *>(
        xdup(&c->nodes[e->n0], (e->n1 - e->n0) * sizeof(cc::node)));
    e->spans = static_cast<pp::diag_span *>(
        xdup(&c->span[e->n0], (e->n1 - e->n0) * sizeof(pp::diag_span)));
    e->parens = static_cast<cc::NodeParentheses *>(
        xdup(&c->paren[e->n0], (e->n1 - e->n0) * sizeof(*c->paren)));
    e->lists = static_cast<uint32_t *>(
        xdup(&c->lists[e->l0], (e->l1 - e->l0) * sizeof(uint32_t)));
    e->lk = static_cast<uint8_t *>(calloc(e->l1 - e->l0 + 1, 1));
#define MARK(l, cnt, kk, ext_ok)                                               \
    do {                                                                       \
        uint32_t l_ = (l), n_ = (cnt);                                         \
        if (l_ >= e->l0 && l_ + n_ <= e->l1) {                                 \
            for (uint32_t j_ = 0; j_ < n_; j_++) {                             \
                uint8_t want_ = (kk);                                          \
                uint8_t *p_ = &e->lk[l_ - e->l0 + j_];                         \
                if (*p_ && *p_ != want_)                                       \
                    x.bad = true;                                              \
                *p_ = want_;                                                   \
            }                                                                  \
        } else if (n_ && l_ < e->l0 && !ext_ok) {                              \
            x.bad = true;                                                      \
        }                                                                      \
    } while (0)
    for (uint32_t i = 0; i < e->n1 - e->n0; i++) {
        cc::node *d = &e->nodes[i];
        pp::diag_span *s = &e->spans[i];

        switch (d->op) {
        case cc::AST_NODE_CALL:
        case cc::AST_NODE_BUILTIN:
            MARK(d->b, d->c, cc::K_NODE, false);
            break;
        case cc::AST_NODE_BLOCK:
            MARK(d->b, d->c, cc::K_NODE, false);
            if (d->aux)
                MARK(d->a, d->aux, cc::K_SYM, false);
            break;
        case cc::AST_NODE_BITINT_NUMBER:
            MARK(d->a, d->b, LK_IMM, false);
            break;
        case cc::AST_NODE_INITIALIZER:
            if (d->aux == 1)
                MARK(d->b, d->c * 3, j_ % 3 == 2 ? cc::K_NODE : LK_IMM, false);
            else
                MARK(d->b, d->c, cc::K_NODE, false);
            break;
        case cc::AST_NODE_FOR:
            MARK(d->c, 2, cc::K_NODE, false);
            break;
        }
        (void)s;
    }
    for (uint32_t i = 0; i < e->s1 - e->s0; i++) {
        const cc::sym *s = &c->syms[e->s0 + i];

        if (s->psyms) {
            const cc::ctype *t = &c->ty[AST_QUALIFIED_TYPE_INDEX(s->ty)];

            if (t->kind != cc::AST_TYPE_FUNCTION)
                x.bad = true;
            else
                MARK(s->psyms - 1, t->n, cc::K_SYM, true);
        }
    }
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        const cc::tag *t = &c->tags[e->t0 + i];

        if (t->nenum)
            MARK(t->enums, t->nenum, cc::K_SYM, true);
    }
    for (uint32_t i = r->lzf0; i < c->nlzf;
         i++) /* (the lazy bodies' parameters) */
        if (c->lzf[i].npsyms)
            MARK(c->lzf[i].psyms, c->lzf[i].npsyms, cc::K_SYM, false);
    for (uint32_t i = 0; i < r->wt.n;
         i++) /* (written ext tags: their new enum lists) */
        if (c->tags[r->wt.v[i].a].nenum)
            MARK(c->tags[r->wt.v[i].a].enums, c->tags[r->wt.v[i].a].nenum,
                 cc::K_SYM, true);
    for (const auto &item : common::vspan(r->ws.v, r->ws.n)) {
        const cc::sym *s = &c->syms[item.a];

        if (s->psyms && s->psyms - 1 >= e->l0) {
            const cc::ctype *t = &c->ty[AST_QUALIFIED_TYPE_INDEX(s->ty)];

            if (t->kind != cc::AST_TYPE_FUNCTION)
                x.bad = true;
            else
                MARK(s->psyms - 1, t->n, cc::K_SYM, true);
        }
    }
#undef MARK
    for (uint32_t i = 0; i < e->l1 - e->l0; i++) {
        if (e->lk[i] == LK_IMM)
            e->lk[i] = cc::K_IMM;
        else if (!e->lk[i])
            e->lk[i] = LK_DEAD;
    }
    e->ip = static_cast<i128 *>(
        xdup(&c->ipool[e->i0], (e->i1 - e->i0) * sizeof(i128)));
    e->fp = static_cast<double *>(
        xdup(&c->fpool[e->f0], (e->f1 - e->f0) * sizeof(double)));
    e->strs = static_cast<cstr *>(
        xdup(&c->strs[e->r0], (e->r1 - e->r0) * sizeof(cstr)));
    for (uint32_t i = 0; i < e->r1 - e->r0; i++) {
        cstr *s = &e->strs[i];

        s->s = reinterpret_cast<const char *>(static_cast<uintptr_t>(heap_piece(
            &hp, c, heap0, s->s, static_cast<size_t>(s->n) * s->esz, &x.bad)));
    }
    e->attr = static_cast<attrs *>(
        xdup(&c->attr[e->a0], (e->a1 - e->a0) * sizeof(attrs)));

    /* writes: the changed fields must map */
    for (auto &item : common::vspan(xs.v, xs.n)) {
        n = sym_fd(&item.u.s, f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x, f[k].kind == cc::K_SHADOW ? cc::K_BAD : f[k].kind,
                   rd(&item.u.s, f[k]));
    }
    for (auto &item : common::vspan(xt.v, xt.n)) {
        cc::tag *t = &item.u.t;

        n = tag_fd(t, f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x, f[k].kind, rd(t, f[k]));
        if (item.mask & XF_F) {
            fd g[8];
            int m = field_fd(g);
            uint32_t at =
                heap_piece(&hp, c, heap0, t->f,
                           (t->nfield + 1) * sizeof(cc::field), &x.bad);

            for (uint32_t k = 0; k < t->nfield && t->f; k++) {
                cc::field q = t->f[k];

                tr_rec(&x, &q, common::vspan(g, m), 0);
            }
            if (at) {
                VPUSH(fpc, at - 1);
                VPUSH(fpc, t->nfield + 1);
            }
            t->f = reinterpret_cast<cc::field *>(static_cast<uintptr_t>(at));
        }
    }
    for (auto &item : common::vspan(xy.v, xy.n)) {
        n = ty_fd(&item.u.y, f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x, f[k].kind == cc::K_SELF ? cc::K_BAD : f[k].kind,
                   rd(&item.u.y, f[k]));
    }
    for (auto &item : common::vspan(xa.v, xa.n)) {
        n = attr_fd(f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x, f[k].kind, rd(&item.u.r, f[k]));
    }
    /* file-scope bindings: own syms only */
    {
        VEC(uint32_t) bind = {.v = nullptr};

        for (uint32_t i = c->nsstack; i-- > 0 && c->sstack[i] >= e->s0;)
            VPUSH(bind, c->sstack[i]);
        /* (the sstack's tail of own syms: everything bound at file scope by the region) */
        e->nbind = bind.n;
        e->bind =
            static_cast<uint32_t *>(malloc((bind.n + 1) * sizeof(uint32_t)));
        for (uint32_t i = 0; i < bind.n; i++)
            e->bind[i] = bind.v[bind.n - 1 - i];
        free(bind.v);
    }
    e->ntl = c->ntoplevel - r->tl0;
    e->tl = static_cast<uint32_t *>(
        xdup(&c->toplevel[r->tl0], e->ntl * sizeof(uint32_t)));
    e->nlz = c->nlzf - r->lzf0;
    e->lz = static_cast<cc::LazyFunction *>(
        xdup(&c->lzf[r->lzf0], e->nlz * sizeof(cc::LazyFunction)));
    for (uint32_t i = 0; i < e->nlz; i++)
        if (!lz_ok(e, &e->lz[i]))
            x.bad = true;
    tr(&x, cc::K_LOC, e->prevloc);
    e->heap = hp.v, e->nheap = hp.n;
    e->fpc = fpc.v, e->nfpc = fpc.n;
    if (dr_check) { /* (VCC_DRCHECK: the lists at publish, so that every recording checks they map) */
        if (!rel_build(e))
            x.bad = true;
        std::atomic_store_explicit(&e->rst, 2, std::memory_order_relaxed);
    }
    e->xs = xs.v, e->nxs = xs.n, e->xt = xt.v, e->nxt = xt.n, e->xa = xa.v,
    e->nxa = xa.n, e->xy = xy.v, e->nxy = xy.n;
    xs.v = xt.v = xa.v = xy.v = nullptr;
    if (x.bad)
        fail |= 1u << cc::F_UNMAPPED;
    e->bytes = sizeof(drent) + e->nrd * sizeof(drread) +
               r->ws.n * sizeof(wsym) + r->wt.n * sizeof(wtag) +
               r->wy.n * sizeof(wty) + r->wa.n * sizeof(wattr) +
               r->wst.n * sizeof(wstr) + r->wl.n * sizeof(wlist) +
               r->wf.n * sizeof(cc::field) + r->wp.n * 4 + r->wb.n +
               r->wv.n * 8 + e->nops * (sizeof(drop) + sizeof(cc::ctype)) +
               r->opar.n * 4 + (e->s1 - e->s0) * sizeof(cc::sym) +
               (e->t1 - e->t0) * sizeof(cc::tag) +
               (e->n1 - e->n0) * (sizeof(cc::node) + sizeof(pp::diag_span)) +
               (e->l1 - e->l0) * 5 + (e->i1 - e->i0) * 16 +
               (e->f1 - e->f0) * 8 + (e->r1 - e->r0) * sizeof(cstr) +
               (e->a1 - e->a0) * sizeof(attrs) + e->nheap + e->nfpc * 4 +
               e->nbind * 4 + e->ntl * 4 + e->nlz * sizeof(cc::LazyFunction) +
               (e->nxs + e->nxt + e->nxa + e->nxy) * sizeof(xrec);
    for (int k = 0; k < cc::RA_N; k++)
        e->bytes += e->nrel[k] * sizeof(drrel) + e->dn[k][cc::RO_DA + 1] * 4;
    for (auto entry : e->wmask)
        e->bytes += (entry + 1) * 8;
    if (!fail) {
        uint64_t m = std::atomic_fetch_add_explicit(&dr_mem, e->bytes,
                                                    std::memory_order_relaxed);

        if (m + e->bytes >
            std::atomic_load_explicit(&dr_max, std::memory_order_relaxed))
            fail |= 1u << cc::F_BUDGET;
    }
    if (!fail) {
        uint32_t h = key_hash(e->he, e->ctr, e->pack, e->sig), nv = 0;
        drent *head =
            std::atomic_load_explicit(&dr_tab[h], std::memory_order_acquire);

        for (drent *q = head; q;
             q = std::atomic_load_explicit(&q->next, std::memory_order_acquire))
            nv += q->he == e->he && q->ctr == e->ctr && q->pack == e->pack &&
                  q->sig == e->sig;
        if (nv >= DR_VARIANTS)
            fail |= 1u << cc::F_VARIANTS;
        else {
            std::atomic_store_explicit(&e->next, head,
                                       std::memory_order_relaxed);
            while (!std::atomic_compare_exchange_weak_explicit(
                &dr_tab[h], &head, e, std::memory_order_release,
                std::memory_order_acquire))
                std::atomic_store_explicit(&e->next, head,
                                           std::memory_order_relaxed);
            count(cc::S_PUB, tok);
            ADD(st_bytes, e->bytes);
            ADD(st_ents, 1);
            return;
        }
    }
    /* not published */
    free(e->rd);
    for (auto &entry : e->wk)
        free(entry);
    free(e->ws), free(e->wt), free(e->wy), free(e->wa), free(e->wst),
        free(e->wl), free(e->wf), free(e->wp);
    free(e->wb), free(e->wv), free(e->wvp), free(e->ops), free(e->opar),
        free(e->fin), free(e->syms), free(e->tags);
    free(e->nodes), free(e->spans), free(e->parens), free(e->lists),
        free(e->lk), free(e->ip), free(e->fp), free(e->strs);
    for (int k = 0; k < cc::RA_N; k++)
        free(e->rel[k]), free(e->dof[k]);
    free(e->attr), free(e->heap), free(e->fpc), free(e->bind), free(e->tl),
        free(e->lz), free(e->xs), free(e->xt), free(e->xa), free(e->xy);
    free(e);
    hp.v = nullptr, fpc.v = nullptr;
nopub:
    free(hp.v), free(fpc.v), free(xs.v), free(xt.v), free(xa.v), free(xy.v);
    count(cc::S_NOPUB, tok);
    fail_count(fail, tok);
    /* (what the region's own tokens do stops it every time: no second recording) */
    if (!(fail & (1u << cc::F_BUDGET | 1u << cc::F_VARIANTS)))
        never_note(r->he, r->ctr, r->pack, opt_sig(c->o),
                   fail & (F_OWN | 1u << cc::F_GAIN) ? NEVER_AFTER : 1);
}

/* ---------------- replay: validation ---------------- */

struct un {
    cc::Context *c;
    const drent *e;
    drrec *r;
};

static uint32_t *ensure(uint32_t **a, uint32_t *cap, uint32_t n, bool zero)
{
    if (n > *cap) {
        uint32_t nc = n + n / 2 + 1024;

        *a = static_cast<uint32_t *>(
            realloc(*a, static_cast<size_t>(nc) * sizeof(uint32_t)));
        memset(*a + *cap, 0, static_cast<size_t>(nc - *cap) * sizeof(uint32_t));
        *cap = nc;
    }
    if (zero)
        memset(*a, 0, static_cast<size_t>(n) * sizeof(uint32_t));
    return *a;
}

/* map W member a (kind k) to CC_COMPLEX_BINARY's b; false on a conflict */
static bool pair_wp(un *u, int k, uint32_t a, uint32_t b, bool *found,
                    bool push);

static bool pair_w(un *u, int k, uint32_t a, uint32_t b, bool *found)
{
    return pair_wp(u, k, a, b, found, true);
}

static bool pair_wp(un *u, int k, uint32_t a, uint32_t b, bool *found,
                    bool push)
{
    int64_t p = wfind(u->e, k, a);
    uint32_t *s;

    *found = p >= 0;
    if (p < 0)
        return true;
    s = &u->r->slot[k][p];
    if (*s)
        return *s - 1 == b;
    *s = b + 1;
    if (k <= cc::W_TY) {
        uint32_t lim;
        if (k == cc::W_SYM) {
            lim = u->c->nsym;
        } else if (k == cc::W_TAG) {
            lim = u->c->ntag;
        } else {
            lim = u->c->nty;
        }
        uint32_t *st = u->r->stamp[k]; /* (validate: sized) */

        if (b >= lim)
            return false;
        if (st[b] == u->r->gen)
            return false; /* (two A records for one of CC_COMPLEX_BINARY's) */
        st[b] = u->r->gen;
    }
    if (push && (k != cc::W_TY || !u->e->wy[p].intern))
        VPUSH(u->r->uw, (uint64_t)k << 32 | (uint32_t)p);
    return true;
}

static std::atomic<uint64_t> st_known;
static bool pair(un *u, int k, uint64_t a64, uint64_t b64);

/* pair a record's references that tc_intern did not take as values (types not builtin, refs not 0) */
static bool refs_rest(un *u, const void *a, const void *b,
                      common::vspan_range<const fd> f)
{
    for (auto &entry : f) {
        int k = entry.kind;
        uint64_t v;

        if (k == cc::K_IMM || k == cc::K_LOC || k == cc::K_SHADOW)
            continue;
        v = rd(a, entry);
        if (k == cc::K_TYPE
                ? AST_QUALIFIED_TYPE_INDEX((uint32_t)v) < u->e->nty_bi
            : k == cc::K_TIDX ? v < u->e->nty_bi
                              : !v)
            continue;
        if (!pair(u, k, v, rd(b, entry)))
            return false;
    }
    return true;
}

/* map W member p (kind k) to CC_COMPLEX_BINARY's b without comparing it (pair_wp with the position known) */
static bool slot_set(un *u, int k, uint32_t p, uint32_t b)
{
    uint32_t *s = &u->r->slot[k][p], lim, *st;

    if (*s)
        return *s - 1 == b;
    *s = b + 1;
    if (k == cc::W_SYM) {
        lim = u->c->nsym;
    } else if (k == cc::W_TAG) {
        lim = u->c->ntag;
    } else {
        lim = u->c->nty;
    }
    if (b >= lim)
        return false;
    st = u->r->stamp[k];
    if (st[b] == u->r->gen)
        return false;
    st[b] = u->r->gen;
    return true;
}

/* a W tag that CC_COMPLEX_BINARY's tag b was already found equal to (tk): pair the references of it, its fields and enumerators */
static bool tag_known(un *u, const wtag *w, uint32_t b, bool *ok)
{
    drrec *r = u->r;
    const cc::tag *bt = &u->c->tags[b];
    const drent *e = u->e;
    fd f[24];
    int n;
    bool found;

    if (!w->k || b >= r->ctk || r->tk[b] != w->k)
        return false;
    ADD(st_known, 1);
    *ok = false;
    if (bt->nfield != w->t.nfield || !bt->f != !w->t.f ||
        bt->nenum != w->t.nenum)
        return true; /* (cannot be: the same values) */
    n = tag_fd(&w->t, f);
    if (!refs_rest(u, &w->t, bt, common::vspan(f, n)))
        return true;
    for (uint32_t i = 0; i < w->t.nfield && w->t.f; i++) {
        cc::ast_qualified_type a = e->wf[w->fo + i].ty;

        if (AST_QUALIFIED_TYPE_INDEX(a) >= e->nty_bi &&
            !pair(u, cc::K_TYPE, a, bt->f[i].ty))
            return true;
    }
    if (w->t.nenum) {
        int64_t q = wfind(e, cc::W_LIST, w->t.enums);
        const wlist *l;
        const uint32_t *bl = &u->c->lists[bt->enums];

        if (q < 0 || bt->enums + bt->nenum > u->c->nlist ||
            !pair_wp(u, cc::W_LIST, w->t.enums, bt->enums, &found, false))
            return true;
        l = &e->wl[q];
        for (uint32_t i = 0; i < l->n; i++) {
            uint32_t sp = e->wvp[l->vo + i];
            cc::ast_qualified_type a;

            if (sp == UINT32_MAX || !slot_set(u, cc::W_SYM, sp, bl[i]))
                return true;
            a = e->ws[sp].s.ty; /* (the rest of an enumerator: values, or 0) */
            if (AST_QUALIFIED_TYPE_INDEX(a) >= e->nty_bi &&
                !pair(u, cc::K_TYPE, a, u->c->syms[bl[i]].ty))
                return true;
        }
    }
    *ok = true;
    return true;
}

static bool pair(un *u, int k, uint64_t a64, uint64_t b64)
{
    const drent *e = u->e;
    auto a = static_cast<uint32_t>(a64), b = static_cast<uint32_t>(b64);
    bool found;

    switch (k) {
    case cc::K_IMM:
        return a64 == b64;
    case cc::K_LOC:
    case cc::K_SHADOW:
    case cc::K_PARAMS:
    case cc::K_SELF:
        return true;
    case cc::K_NODE:
        return !a == !b;
    case cc::K_SYM:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, cc::W_SYM, a, b, &found))
            return false;
        return found || (a < e->nsym_bi && a == b);
    case cc::K_TAG:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, cc::W_TAG, a, b, &found))
            return false;
        return found || (a < e->ntag_bi && a == b);
    case cc::K_TYPE:
        if (AST_QUALIFIED_TYPE_QUALIFIERS(a) !=
            AST_QUALIFIED_TYPE_QUALIFIERS(b))
            return false;
        a = AST_QUALIFIED_TYPE_INDEX(a), b = AST_QUALIFIED_TYPE_INDEX(b);
        __attribute__((fallthrough));
    case cc::K_TIDX:
        if (a < e->nty_bi || b < e->nty_bi)
            return a == b;
        if (!pair_w(u, cc::W_TY, a, b, &found))
            return false;
        return found;
    case cc::K_ATTR:
        if (!a || !b)
            return a == b;
        return pair_w(u, cc::W_ATTR, a, b, &found) && found;
    case cc::K_STR1:
        if (!a || !b)
            return a == b;
        a--, b--;
        __attribute__((fallthrough));
    case cc::K_STR:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, cc::W_STR, a, b, &found) || !found)
            return false;
        {
            const wstr *w = &e->wst[wfind(e, cc::W_STR, a)];
            const cstr *s = &u->c->strs[b];

            return w->s.n == s->n && w->s.esz == s->esz &&
                   w->s.kind == s->kind &&
                   !memcmp(e->wb + w->bo, s->s,
                           static_cast<size_t>(s->n) * s->esz);
        }
    case cc::K_LIST1:
        if (!a || !b)
            return a == b;
        a--, b--;
        __attribute__((fallthrough));
    case cc::K_LIST:
        return pair_w(u, cc::W_LIST, a, b, &found) && found;
    default:
        return false;
    }
}

static fd ty_refs[32][8];
static uint8_t nty_refs[32];

static int ty_vx(const cc::ctype *t)
{
    return (t->flags & cc::AST_TYPE_FLAG_VLA ? 1 : 0) |
           (t->flags & cc::AST_TYPE_FLAG_ATOMIC ? 2 : 0) |
           (is_tagkind(t->kind) ? 4 : 0) |
           (t->kind == cc::AST_TYPE_FUNCTION ? 8 : 0) |
           (t->flags & cc::AST_TYPE_FLAG_ALIGNED ? 16 : 0);
}

static void vm_build(common::vspan_range<const fd> f, uint64_t *m)
{
    for (auto &entry : f)
        if (entry.kind == cc::K_IMM)
            memset(reinterpret_cast<char *>(m) + entry.off, 0xff, entry.size);
}

static void vm_init()
{
    fd f[24];
    int n;
    cc::sym s = {.name = 0};

    for (int t = 0; t < 2; t++) {
        if (t) {
            s.kind = cc::CC_SYMBOL_NAMESPACE_TAG;
        } else {
            s.kind = cc::AST_SYMBOL_VARIABLE;
        }
        n = sym_fd(&s, f);
        vm_build(common::vspan(f, n), vm_sym[t]);
    }
    n = field_fd(f);
    vm_build(common::vspan(f, n), vm_field);
    for (int v = 0; v < 32; v++) {
        cc::ctype y = {.kind = 0};

        if (v & 4) {
            y.kind = cc::AST_TYPE_STRUCT;
        } else if (v & 8) {
            y.kind = cc::AST_TYPE_FUNCTION;
        } else {
            y.kind = cc::AST_TYPE_ARRAY;
        }
        y.flags = (v & 1 ? cc::AST_TYPE_FLAG_VLA : 0) |
                  (v & 2 ? cc::AST_TYPE_FLAG_ATOMIC : 0) |
                  (v & 16 ? cc::AST_TYPE_FLAG_ALIGNED : 0);
        if ((v & 4) && (v & 8))
            continue;
        n = ty_fd(&y, f);
        vm_build(common::vspan(f, n), vm_ty[v]);
        for (const auto &entry : common::vspan(f, n))
            if (entry.kind != cc::K_IMM && entry.kind != cc::K_LOC &&
                entry.kind != cc::K_SHADOW && entry.kind != cc::K_PARAMS &&
                entry.kind != cc::K_SELF)
                ty_refs[static_cast<size_t>(v)][nty_refs[v]++] = entry;
    }
}

/* a and b equal in the bytes of m */
static inline bool vm_eq(const void *a, const void *b, const uint64_t *m,
                         size_t nw, size_t size)
{
    uint64_t d = 0;

    for (size_t i = 0; i < nw; i++) {
        uint64_t x = 0, y = 0;
        size_t k;
        if (i * 8 + 8 <= size) {
            k = 8;
        } else {
            k = size - i * 8;
        }

        memcpy(&x, static_cast<const char *>(a) + i * 8, k);
        memcpy(&y, static_cast<const char *>(b) + i * 8, k);
        d |= (x ^ y) & m[i];
    }
    return !d;
}

static bool pair(un *u, int k, uint64_t a64, uint64_t b64);

static bool un_sym(un *u, const cc::sym *a, const cc::sym *b)
{
    if (!vm_eq(a, b, vm_sym[a->kind == cc::CC_SYMBOL_NAMESPACE_TAG], SYM_W,
               sizeof(cc::sym)))
        return false;
#define X(fl, k)                                                               \
    if ((k) != cc::K_LOC && (k) != cc::K_SHADOW &&                             \
        (offsetof(cc::sym, fl) != offsetof(cc::sym, val) ||                    \
         a->kind == cc::CC_SYMBOL_NAMESPACE_TAG)) {                            \
        uint64_t av_ = rd(a, FD(cc::sym, fl, k)),                              \
                 bv_ = rd(b, FD(cc::sym, fl, k));                              \
        if ((av_ | bv_) &&                                                     \
            !pair(u, k, av_, bv_)) /* (0, 0: equal for every kind here) */     \
            return false;                                                      \
    }
    SYM_REFS(X)
#undef X
    return true;
}

static bool un_field(un *u, const cc::field *a, const cc::field *b)
{
    return vm_eq(a, b, vm_field, FIELD_W, sizeof(cc::field)) &&
           pair(u, cc::K_TYPE, a->ty, b->ty);
}

static bool un_ty(un *u, const cc::ctype *a, const cc::ctype *b)
{
    int v = ty_vx(a);

    if (!vm_eq(a, b, vm_ty[v], TY_W, sizeof(cc::ctype)))
        return false;
    for (int i = 0; i < nty_refs[static_cast<size_t>(v)]; i++) {
        uint64_t av = rd(a, ty_refs[v][i]), bv = rd(b, ty_refs[v][i]);

        if ((av | bv) &&
            !pair(u, ty_refs[v][i].kind, av, bv)) /* (no K_LIST among them) */
            return false;
    }
    return true;
}

static bool un_rec(un *u, const void *a, const void *b,
                   common::vspan_range<const fd> f)
{
    for (auto &entry : f) {
        if (!pair(u, entry.kind, rd(a, entry), rd(b, entry))) {
            return false;
        }
    }
    return true;
}

static bool unify_one(un *u, int k, uint32_t p)
{
    const drent *e = u->e;
    cc::Context *c = u->c;
    uint32_t b = u->r->slot[k][p] - 1;
    fd f[24];
    int n;

    switch (k) {
    case cc::W_SYM: {
        return un_sym(u, &e->ws[p].s, &c->syms[b]);
    }
    case cc::W_TAG: {
        const wtag *w = &e->wt[p];
        const cc::tag *bt = &c->tags[b];
        bool ok;

        if (tag_known(u, w, b, &ok))
            return ok;
        if (w->k)
            VPUSH(
                u->r->tdone,
                (uint64_t)p << 32 |
                    b); /* (compared in full: remembered if the try succeeds) */

        n = tag_fd(&w->t, f);
        if (!un_rec(u, &w->t, bt, common::vspan(f, n)))
            return false;
        if (!w->t.f != !bt->f)
            return false;
        for (uint32_t i = 0; i < w->t.nfield && w->t.f; i++)
            if (!un_field(u, &e->wf[w->fo + i], &bt->f[i]))
                return false;
        return true;
    }
    case cc::W_TY: {
        const wty *w = &e->wy[p];
        const cc::ctype *bt = &c->ty[b];

        if (!un_ty(u, &w->t, bt))
            return false;
        if (!(w->t.flags & cc::AST_TYPE_FLAG_ALIGNED) &&
            (w->t.canon != w->a || bt->canon != b))
            return false;
        if (w->t.kind == cc::AST_TYPE_FUNCTION)
            for (uint32_t i = 0; i < w->t.n; i++)
                if (!pair(u, cc::K_TYPE, e->wp[w->po + i],
                          c->params[bt->aux + i]))
                    return false;
        return true;
    }
    case cc::W_ATTR:
        n = attr_fd(f);
        return un_rec(u, &e->wa[p].r, &c->attr[b], common::vspan(f, n));
    case cc::W_LIST: {
        const wlist *w = &e->wl[p];

        if (b + w->n > c->nlist)
            return false;
        for (uint32_t i = 0; i < w->n; i++)
            if (!pair(u, cc::K_SYM, e->wv[w->vo + i], c->lists[b + i]))
                return false;
        return true;
    }
    }
    return true;
}

static bool validate(cc::Context *c, const drent *e)
{
    drrec *r = c->dr;
    un u = {.c = c, .e = e, .r = r};

    if (e->nsym_bi != r->nsym_bi || e->nty_bi != r->nty_bi ||
        e->ntag_bi != r->ntag_bi)
        return false;
    if (++r->gen == 0) {
        for (int k = 0; k < 3; k++)
            if (r->stamp[k])
                memset(r->stamp[k], 0, r->cstamp[k] * sizeof(uint32_t));
        r->gen = 1;
    }
    for (int k = 0; k < cc::W_N; k++)
        ensure(&r->slot[k], &r->cslot[k], e->nw[k] + 1, true);
    ensure(&r->stamp[cc::W_SYM], &r->cstamp[cc::W_SYM], c->nsym + 1, false);
    ensure(&r->stamp[cc::W_TAG], &r->cstamp[cc::W_TAG], c->ntag + 1, false);
    ensure(&r->stamp[cc::W_TY], &r->cstamp[cc::W_TY], c->nty + 1, false);
    r->uw.n = 0;
    r->tdone.n = 0;
    /* first the bindings themselves (bound or not, kind, flags): most variants that fail, fail here */
    for (const auto &entry : common::vspan(e->rd, e->nrd)) {
        const drread *d = &entry;
        uint32_t **selected;
        if (d->ns) {
            selected = c->tdir;
        } else {
            selected = c->odir;
        }
        uint32_t b = cc::scope_get(selected, d->id);

        if (!d->s != !b ||
            (b && (c->syms[b].kind != d->kind || c->syms[b].flags != d->flags)))
            return false;
    }
    for (const auto &entry : common::vspan(e->rd, e->nrd)) {
        const drread *d = &entry;
        uint32_t **selected_2;
        if (d->ns) {
            selected_2 = c->tdir;
        } else {
            selected_2 = c->odir;
        }
        uint32_t b = cc::scope_get(selected_2, d->id);

        if (!pair(&u, cc::K_SYM, d->s, b))
            return false;
        while (r->uw.n) {
            uint64_t x = r->uw.v[--r->uw.n];

            if (!unify_one(&u, static_cast<int>(x >> 32),
                           static_cast<uint32_t>(x)))
                return false;
        }
    }
    /* every member of W reached (types from interning: set by the log) */
    for (int k = 0; k < cc::W_N; k++)
        for (uint32_t i = 0; i < e->nw[k]; i++)
            if (!r->slot[k][i] && !(k == cc::W_TY && e->wy[i].intern))
                return false;
    for (uint32_t i = 0; i < r->tdone.n; i++)
        tk_set(r, static_cast<uint32_t>(r->tdone.v[i]),
               e->wt[r->tdone.v[i] >> 32].k);
    return true;
}

/* ---------------- replay: apply ---------------- */

static void apply(cc::Context *c, const drent *e, uint32_t baseB)
{
    drrec *r = c->dr;
    trx x = {.c = c,
             .e = e,
             .r = r,
             .check = false,
             .bad = false,
             .ds = static_cast<int64_t>(c->nsym) - e->s0,
             .dt = static_cast<int64_t>(c->ntag) - e->t0,
             .dn = static_cast<int64_t>(c->nnode) - e->n0,
             .dl = static_cast<int64_t>(c->nlist) - e->l0,
             .di = static_cast<int64_t>(c->nipool) - e->i0,
             .df = static_cast<int64_t>(c->nfpool) - e->f0,
             .dr = static_cast<int64_t>(c->nstr) - e->r0,
             .da = static_cast<int64_t>(c->nattr) - e->a0,
             .baseB = baseB,
             .heapB = nullptr};
    uint32_t ty0 = c->nty, lb = baseB - e->base;
    fd f[24];
    int n;

    ensure(&r->tymap, &r->ctymap, e->y1 - e->y0 + 1, false);
    /* 1. the type log */
    for (const auto &entry : common::vspan(e->ops, e->nops)) {
        const drop *o = &entry;
        uint32_t b;

        if (o->op == cc::OP_NEW) {
            b = cc::type_new(c, o->t.kind);
        } else if (o->op == cc::OP_FUNC) {
            r->tpar.n = 0;
            VGROW(r->tpar, o->t.n);
            for (uint32_t k = 0; k < o->t.n; k++)
                r->tpar.v[k] = static_cast<cc::ast_qualified_type>(
                    tr(&x, cc::K_TYPE, e->opar[o->po + k]));
            b = AST_QUALIFIED_TYPE_INDEX(cc::type_function(
                c, (cc::ast_qualified_type)tr(&x, cc::K_TYPE, o->t.base),
                r->tpar.v, o->t.n, o->t.flags | o->t.ext << 8));
        } else {
            cc::ctype t = o->t;

            n = ty_fd(&t, f);
            tr_rec(&x, &t, common::vspan(f, n), 0);
            b = cc::type_intern(c, &t);
        }
        if (o->a >= e->y0) {
            r->tymap[o->a - e->y0] = b;
        } else if (o->a < e->nty_bi) {
            if (b != o->a) {
                fprintf(
                    stderr,
                    "vcc: VCC_DR: type log gives another builtin type (bug)\n");
                abort();
            }
        } else {
            int64_t p = wfind(e, cc::W_TY, o->a);
            uint32_t *s = &r->slot[cc::W_TY][p];

            if (*s && *s - 1 != b) {
                fprintf(stderr,
                        "vcc: VCC_DR: type log disagrees with W (bug)\n");
                abort();
            }
            *s = b + 1;
        }
    }
    /* 2. own records */
    {
        uint32_t ns = e->s1 - e->s0;
        cc::sym *to = &c->syms[c->nsym];

        memcpy(to, e->syms, ns * sizeof(cc::sym));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RA_SYM);
        for (uint32_t i = 0; i < ns; i++) {
            REL_LOC(to[i].loc, lb);
            REL_LOC(to[i].plb, lb);
            REL_LOC(to[i].ple, lb);
        }
    }
    {
        uint32_t nt = e->t1 - e->t0;
        cc::tag *to = &c->tags[c->ntag];

        if (e->nheap) {
            x.heapB = static_cast<char *>(cc::heap_allocate(c, e->nheap + 16));
            x.heapB = reinterpret_cast<char *>(
                (reinterpret_cast<uintptr_t>(x.heapB) + 15) &
                ~static_cast<uintptr_t>(15));
            memcpy(x.heapB, e->heap, e->nheap);
            rel_apply(&x, x.heapB, cc::RA_HEAP);
            for (uint32_t i = 0; i < e->nfpc; i += 2) {
                auto *ff = reinterpret_cast<cc::field *>(x.heapB + e->fpc[i]);

                for (uint32_t k = 0; k + 1 < e->fpc[i + 1]; k++)
                    REL_LOC(ff[k].loc, lb);
            }
        }
        memcpy(to, e->tags, nt * sizeof(cc::tag));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RA_TAG);
        for (uint32_t i = 0; i < nt; i++) {
            REL_LOC(to[i].loc, lb);
            if (to[i].f)
                to[i].f = reinterpret_cast<cc::field *>(
                    x.heapB + (reinterpret_cast<uintptr_t>(to[i].f) - 1));
        }
    }
    {
        uint32_t nn = e->n1 - e->n0;
        cc::node *to = &c->nodes[c->nnode];
        pp::diag_span *sp = &c->span[c->nnode];

        memcpy(to, e->nodes, nn * sizeof(cc::node));
        memcpy(sp, e->spans, nn * sizeof(pp::diag_span));
        memcpy(&c->paren[c->nnode], e->parens, nn * sizeof(*c->paren));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RA_NODE);
        for (uint32_t i = 0; i < nn; i++) {
            REL_LOC(to[i].loc, lb);
            REL_LOC(sp[i].b, lb);
            REL_LOC(sp[i].e, lb);
        }
    }
    {
        uint32_t nl = e->l1 - e->l0, *to = &c->lists[c->nlist];

        memcpy(to, e->lists, nl * sizeof(uint32_t));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RA_LIST);
    }
    memcpy(&c->ipool[c->nipool], e->ip, (e->i1 - e->i0) * sizeof(i128));
    memcpy(&c->fpool[c->nfpool], e->fp, (e->f1 - e->f0) * sizeof(double));
    {
        uint32_t nr = e->r1 - e->r0;
        cstr *to = &c->strs[c->nstr];

        memcpy(to, e->strs, nr * sizeof(cstr));
        for (auto &entry : common::vspan(to, nr))
            if (entry.s)
                entry.s = x.heapB + (reinterpret_cast<uintptr_t>(entry.s) - 1);
    }
    {
        uint32_t na = e->a1 - e->a0;
        attrs *to = &c->attr[c->nattr];

        memcpy(to, e->attr, na * sizeof(attrs));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RA_ATTR);
    }
    /* 3. the final content of the region's records and enums (and its other cc_type_new types) */
    for (uint32_t i = 0; i < e->nops; i++)
        if (e->ops[i].op == cc::OP_NEW) {
            uint32_t b = r->tymap[e->ops[i].a - e->y0];
            cc::ctype t = e->fin[i];

            n = ty_fd(&t, f);
            tr_rec(&x, &t, common::vspan(f, n), b);
            c->ty[b] = t;
        }
    (void)ty0;
    c->nsym += e->s1 - e->s0, c->ntag += e->t1 - e->t0,
        c->nnode += e->n1 - e->n0, c->nlist += e->l1 - e->l0;
    c->nipool += e->i1 - e->i0, c->nfpool += e->f1 - e->f0,
        c->nstr += e->r1 - e->r0, c->nattr += e->a1 - e->a0;
    /* 4. writes to older records: the fields the region changed */
    for (const auto &entry : common::vspan(e->xs, e->nxs)) {
        const xrec *w = &entry;
        cc::sym *b = &c->syms[r->slot[cc::W_SYM][w->w] - 1];

        n = sym_fd(&w->u.s, f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.s, f[k])));
    }
    for (const auto &entry : common::vspan(e->xt, e->nxt)) {
        const xrec *w = &entry;
        cc::tag *b = &c->tags[r->slot[cc::W_TAG][w->w] - 1];

        tk_set(r, r->slot[cc::W_TAG][w->w] - 1, nullptr);
        n = tag_fd(&w->u.t, f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.t, f[k])));
        if (w->mask & XF_F) {
            if (w->u.t.f) {
                b->f = reinterpret_cast<cc::field *>(
                    x.heapB + (reinterpret_cast<uintptr_t>(w->u.t.f) - 1));
            } else {
                b->f = nullptr;
            }
        }
    }
    for (const auto &entry : common::vspan(e->xy, e->nxy)) {
        const xrec *w = &entry;
        cc::ctype *b = &c->ty[r->slot[cc::W_TY][w->w] - 1];

        n = ty_fd(&w->u.y, f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.y, f[k])));
    }
    for (const auto &entry : common::vspan(e->xa, e->nxa)) {
        const xrec *w = &entry;
        attrs *b = &c->attr[r->slot[cc::W_ATTR][w->w] - 1];

        n = attr_fd(f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.r, f[k])));
    }
    /* 5. file-scope bindings, toplevel, the last token */
    for (auto entry : common::vspan(e->bind, e->nbind))
        cc::symbol_bind(c, static_cast<uint32_t>(entry + x.ds));
    for (auto entry : common::vspan(e->tl, e->ntl))
        c->toplevel[c->ntoplevel++] =
            static_cast<uint32_t>(tr(&x, cc::K_SYM, entry));
    for (const auto &function : common::vspan(e->lz, e->nlz))
        c->lzf[c->nlzf++] = lz_tr(e, &function, x.ds, x.dl, lb, c->nlzt);
    if (e->nlz)
        cc::lazy_body_replayed(common::vspan(e->lz, e->nlz));
    c->prevloc = static_cast<uint32_t>(tr(&x, cc::K_LOC, e->prevloc));
    c->prevflags = e->prevflags;
}

/* ---------------- VCC_DRCHECK: replay against parse ---------------- */

static std::atomic<uint64_t> st_chk, st_chkbad;

static void chk_report(cc::Context *c, const char *what, uint32_t i, int field,
                       uint64_t want, uint64_t got)
{
    const char *nm = "?";
    uint32_t nl = 1, line = 0, col = 0;

    if (std::atomic_fetch_add(&st_chkbad, 1) > 100000)
        return;
    pp::location_describe(c->p, c->prevloc, &nm, &nl, &line, &col);
    fprintf(stderr,
            "drcheck: %.*s:%u: %s %u field %d: replay %#llx, parse %#llx\n",
            static_cast<int>(nl), nm, line, what, i, field,
            static_cast<unsigned long long>(want),
            static_cast<unsigned long long>(got));
}

static bool chk_rec(cc::Context *c, trx *x, const char *what, uint32_t i,
                    const void *a, const void *b, const fd *f, int n,
                    uint32_t self)
{
    for (int k = 0; k < n; k++) {
        uint64_t want, got;

        if (f[k].kind == cc::K_SHADOW)
            continue;
        if (f[k].kind == cc::K_SELF) {
            want = self;
        } else {
            want = tr(x, f[k].kind, rd(a, f[k]));
        }
        got = rd(b, f[k]);
        if (x->bad) {
            char w[64];

            snprintf(w, sizeof(w), "unmapped %s.%d(kind %d)", what, k,
                     f[k].kind);
            chk_report(c, w, i, 0, rd(a, f[k]), got);
            x->bad = false;
            return false;
        }
        if (want != got) {
            chk_report(c, what, i, k, want, got);
            return false;
        }
    }
    return true;
}

static void drcheck(cc::Context *c)
{
    drrec *r = c->dr;
    const drent *e = r->chk;
    trx x = {.c = c,
             .e = e,
             .r = r,
             .check = false,
             .bad = false,
             .ds = static_cast<int64_t>(r->s0) - e->s0,
             .dt = static_cast<int64_t>(r->t0) - e->t0,
             .dn = static_cast<int64_t>(r->n0) - e->n0,
             .dl = static_cast<int64_t>(r->l0) - e->l0,
             .di = static_cast<int64_t>(r->i0) - e->i0,
             .df = static_cast<int64_t>(r->f0) - e->f0,
             .dr = static_cast<int64_t>(r->st0) - e->r0,
             .da = static_cast<int64_t>(r->a0) - e->a0,
             .baseB = r->chk_base,
             .heapB = nullptr};
    fd f[24];
    int n;
    bool ok = true;

    ADD(st_chk, 1);
#define CNT(what, a, b)                                                        \
    do {                                                                       \
        if ((uint64_t)(a) != (uint64_t)(b)) {                                  \
            chk_report(c, "count " what, 0, 0, (a), (b));                      \
            return;                                                            \
        }                                                                      \
    } while (0)
    CNT("syms", e->s1 - e->s0, c->nsym - r->s0);
    CNT("tags", e->t1 - e->t0, c->ntag - r->t0);
    CNT("nodes", e->n1 - e->n0, c->nnode - r->n0);
    CNT("lists", e->l1 - e->l0, c->nlist - r->l0);
    CNT("ipool", e->i1 - e->i0, c->nipool - r->i0);
    CNT("fpool", e->f1 - e->f0, c->nfpool - r->f0);
    CNT("strs", e->r1 - e->r0, c->nstr - r->st0);
    CNT("attrs", e->a1 - e->a0, c->nattr - r->a0);
    CNT("ops", e->nops, r->ops.n);
    CNT("toplevel", e->ntl, c->ntoplevel - r->tl0);
    CNT("lazy bodies", e->nlz, c->nlzf - r->lzf0);
#undef CNT
    ensure(&r->tymap, &r->ctymap, e->y1 - e->y0 + 1, false);
    for (uint32_t i = 0; i < e->nops; i++) {
        const drop *o = &e->ops[i];
        uint32_t b = r->ops.v[i].a;

        if (o->op != r->ops.v[i].op) {
            chk_report(c, "op kind", i, 0, o->op, r->ops.v[i].op);
            return;
        }
        if (o->a >= e->y0)
            r->tymap[o->a - e->y0] = b;
        else if (o->a < e->nty_bi) {
            if (b != o->a) {
                chk_report(c, "op builtin type", i, 0, o->a, b);
                return;
            }
        } else {
            int64_t p = wfind(e, cc::W_TY, o->a);
            uint32_t *sl = &r->slot[cc::W_TY][p];

            if (*sl && *sl - 1 != b) {
                chk_report(c, "op ext type", i, 0, *sl - 1, b);
                return;
            }
            *sl = b + 1;
        }
    }
    for (uint32_t i = 0; ok && i < e->s1 - e->s0; i++) {
        n = sym_fd(&e->syms[i], f);
        ok = chk_rec(c, &x, "sym", r->s0 + i, &e->syms[i], &c->syms[r->s0 + i],
                     f, n, 0);
    }
    for (uint32_t i = 0; ok && i < e->t1 - e->t0; i++) {
        const cc::tag *a = &e->tags[i], *b = &c->tags[r->t0 + i];

        n = tag_fd(a, f);
        ok = chk_rec(c, &x, "tag", r->t0 + i, a, b, f, n, 0);
        if (ok && !a->f != !b->f) {
            chk_report(c, "tag f", r->t0 + i, 0, !!a->f, !!b->f);
            ok = false;
        }
        if (ok && a->f) {
            const auto *af = reinterpret_cast<const cc::field *>(
                e->heap + (reinterpret_cast<uintptr_t>(a->f) - 1));

            n = field_fd(f);
            for (uint32_t k = 0; ok && k < a->nfield; k++)
                ok = chk_rec(c, &x, "field", k, &af[k], &b->f[k], f, n, 0);
        }
    }
    for (uint32_t i = 0; ok && i < e->n1 - e->n0; i++) {
        pp::diag_span sp = e->spans[i];

        n = node_fd(&e->nodes[i], f);
        ok = chk_rec(c, &x, "node", r->n0 + i, &e->nodes[i],
                     &c->nodes[r->n0 + i], f, n, 0);
        if (ok && x.bad) {
            chk_report(c, "unmapped node", i, 0, 0, 0);
            ok = false;
        }
        if (ok && (static_cast<uint32_t>(tr(&x, cc::K_LOC, sp.b)) !=
                       c->span[r->n0 + i].b ||
                   static_cast<uint32_t>(tr(&x, cc::K_LOC, sp.e)) !=
                       c->span[r->n0 + i].e)) {
            chk_report(c, "span", r->n0 + i, 0, 0, 0);
            ok = false;
        }
    }
    for (uint32_t i = 0; ok && i < e->l1 - e->l0; i++) {
        uint32_t want;
        if (e->lk[i] == cc::K_IMM || e->lk[i] == LK_DEAD) {
            want = e->lists[i];
        } else {
            want = static_cast<uint32_t>(tr(&x, e->lk[i], e->lists[i]));
        }

        if (x.bad) {
            chk_report(c, "unmapped list elem", i, e->lk[i], e->lists[i],
                       c->lists[r->l0 + i]);
            ok = false;
            break;
        }
        if (e->lk[i] != LK_DEAD && want != c->lists[r->l0 + i]) {
            chk_report(c, "list", r->l0 + i, e->lk[i], want,
                       c->lists[r->l0 + i]);
            ok = false;
        }
    }
    for (uint32_t i = 0; ok && i < e->r1 - e->r0; i++) {
        const cstr *a = &e->strs[i], *b = &c->strs[r->st0 + i];

        if (a->n != b->n || a->esz != b->esz || a->kind != b->kind ||
            memcmp(e->heap + (reinterpret_cast<uintptr_t>(a->s) - 1), b->s,
                   static_cast<size_t>(a->n) * a->esz)) {
            chk_report(c, "str", r->st0 + i, 0, 0, 0);
            ok = false;
        }
    }
    n = attr_fd(f);
    for (uint32_t i = 0; ok && i < e->a1 - e->a0; i++)
        ok = chk_rec(c, &x, "attr", r->a0 + i, &e->attr[i], &c->attr[r->a0 + i],
                     f, n, 0);
    for (uint32_t i = 0; ok && i < e->nops; i++)
        if (e->ops[i].op == cc::OP_NEW) {
            uint32_t b = r->tymap[e->ops[i].a - e->y0];

            n = ty_fd(&e->fin[i], f);
            ok = chk_rec(c, &x, "type", b, &e->fin[i], &c->ty[b], f, n, b);
        }
    for (uint32_t i = 0; ok && i < e->nlz; i++) {
        cc::LazyFunction want =
            lz_tr(e, &e->lz[i], x.ds, x.dl, r->chk_base - e->base, r->lzt0);

        if (!lz_eq(&want, &c->lzf[r->lzf0 + i])) {
            chk_report(c, "lazy body", r->lzf0 + i, 0, want.sym,
                       c->lzf[r->lzf0 + i].sym);
            ok = false;
        }
    }
    for (uint32_t i = 0; ok && i < e->ntl; i++)
        if (static_cast<uint32_t>(tr(&x, cc::K_SYM, e->tl[i])) !=
            c->toplevel[r->tl0 + i]) {
            chk_report(c, "toplevel", i, 0, tr(&x, cc::K_SYM, e->tl[i]),
                       c->toplevel[r->tl0 + i]);
            ok = false;
        }
    for (uint32_t i = 0; ok && i < e->nxs; i++) {
        const xrec *w = &e->xs[i];
        const cc::sym *b = &c->syms[r->slot[cc::W_SYM][w->w] - 1];

        n = sym_fd(&w->u.s, f);
        for (int k = 0; ok && k < n; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.s, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "sym write", r->slot[cc::W_SYM][w->w] - 1, k,
                               want, rd(b, f[k]));
                    ok = false;
                }
            }
    }
    for (uint32_t i = 0; ok && i < e->nxt; i++) {
        const xrec *w = &e->xt[i];
        const cc::tag *b = &c->tags[r->slot[cc::W_TAG][w->w] - 1];

        n = tag_fd(&w->u.t, f);
        for (int k = 0; ok && k < n; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.t, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "tag write", r->slot[cc::W_TAG][w->w] - 1, k,
                               want, rd(b, f[k]));
                    ok = false;
                }
            }
    }
    for (uint32_t i = 0; ok && i < e->nxy; i++) {
        const xrec *w = &e->xy[i];
        const cc::ctype *b = &c->ty[r->slot[cc::W_TY][w->w] - 1];

        n = ty_fd(&w->u.y, f);
        for (int k = 0; ok && k < n; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.y, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "type write", r->slot[cc::W_TY][w->w] - 1, k,
                               want, rd(b, f[k]));
                    ok = false;
                }
            }
    }
    if (ok && x.bad)
        chk_report(c, "unmapped", 0, 0, 0, 0);
}

/* ---------------- boundaries ---------------- */

/* at a file-scope declaration boundary, before the declaration cache: a recording whose region ends here */
CC_PRIVATE void replay_region_close(cc::Context *c)
{
    drrec *r = c->dr;
    uint64_t pos, b;
    uint32_t n;
    const pp::Hitreg *h;
    const void *he;

    if (!r->open)
        return;
    if (c->ntk != 1) {
        rec_stop(c);
        count(cc::S_ABANDON, 0);
        return;
    }
    pos = pp::token_count(c->p) - 1;
    h = pp::hit_regions(c->p, &n);
    for (uint32_t i = n; i-- > 0 && h[i].b >= r->b;)
        if (h[i].b == r->b) {
            if (h[i].e == pos) {
                uint64_t t0 = ticks();

                rec_close(c, pos);
                ADD(tk_close, ticks() - t0);
            } else {
                if (!r->chk)
                    never_note(r->he, r->ctr, r->pack, opt_sig(c->o), 1);
                rec_stop(c);
                count(cc::S_ABANDON, h[i].e - r->b);
            }
            return;
        }
    if (pp::hit_open_get(c->p, &b, &he, nullptr, nullptr, nullptr) && b == r->b)
        return; /* still in it */
    rec_stop(c);
    count(cc::S_ABANDON, 0);
}

/* after the declaration cache: replay a region starting at tk[0], or record it; true if replayed */
CC_PRIVATE bool replay_boundary(cc::Context *c)
{
    drrec *r = c->dr;
    uint64_t pos, b;
    const void *he;
    uint32_t base, span, pack;
    unsigned ctr;

    if (r->open || c->ntk != 1 ||
        !pp::hit_open_get(c->p, &b, &he, &base, &ctr, &span))
        return false;
    pos = pp::token_count(c->p) - 1;
    if (b != pos)
        return false;
    pack = pack_key(c);
    bool any = false;
    uint32_t nvar = 0;

    if (pp::hit_skip(c->p, 1)) {
        uint64_t sig = opt_sig(c->o);
        uint32_t h = key_hash(he, ctr, pack, sig);

        std::array<drent *, DR_VARIANTS> vs;
        std::array<uint32_t, DR_VARIANTS> vh;
        uint32_t nv = 0;

        for (drent *e = std::atomic_load_explicit(&dr_tab[h],
                                                  std::memory_order_acquire);
             e && nv < DR_VARIANTS; e = std::atomic_load_explicit(
                                        &e->next, std::memory_order_acquire)) {
            if (e->he != he || e->ctr != ctr || e->pack != pack ||
                e->sig != sig)
                continue;
            uint32_t hv = std::atomic_load_explicit(&e->hits,
                                                    std::memory_order_relaxed),
                     j = nv++;

            for (; j > 0 && vh[j - 1] < hv; j--)
                vs[j] = vs[j - 1], vh[j] = vh[j - 1];
            vs[j] = e, vh[j] = hv;
        }
        for (auto entry : common::vspan(vs.data(), nv)) {
            drent *e = entry;

            any = true;
            nvar++;
            count(cc::S_TRY, 0);
            {
                uint64_t t0 = ticks();
                bool ok = validate(c, e);

                ADD(tk_val, ticks() - t0);
                if (!ok)
                    continue;
            }
            if (dr_mode == 1 && !rel_ready(e)) [[unlikely]]
                continue;
            count(cc::S_HIT, e->ntok);
            std::atomic_fetch_add_explicit(&e->hits, 1,
                                           std::memory_order_relaxed);
            if (dr_mode == 2)
                return false; /* (VCC_DRREC: would replay; parsed, not recorded) */
            if (dr_check) {
                r->chk = e, r->chk_base = base;
                r->heap0 = static_cast<size_t>(c->hp - c->heap);
                rec_open(c, b, he, base, ctr, span);
                return false;
            }
            {
                uint64_t t0 = ticks();

                apply(c, e, base);
                ADD(tk_apply, ticks() - t0);
            }
            pp::hit_skip(c->p, 0);
            cc::token_fetch_out_of_line(c, &c->tk[0]);
            return true;
        }
        int selected;
        if (any) {
            selected = cc::S_MISS;
        } else {
            selected = cc::S_NOENT;
        }
        count(selected, 0);
    } else {
        count(
            cc::S_NOSKIP,
            0); /* (and not recorded: an enclosing header being recorded changes the parse,
					   e.g. no lazy bodies from the header cache) */
        return false;
    }
    if (nvar >= DR_VARIANTS) {
        count(cc::S_NEVER, 0);
        return false;
    }
    if (std::atomic_load_explicit(&dr_mem, std::memory_order_relaxed) >=
        std::atomic_load_explicit(&dr_max, std::memory_order_relaxed)) {
        count(
            cc::S_FULL,
            0); /* (the entries' budget is spent: a recording could not publish) */
        return false;
    }
    {
        int why = never_record(he, ctr, pack, opt_sig(c->o));

        if (why) {
            count(why, 0);
            return false;
        }
    }
    r->heap0 = static_cast<size_t>(c->hp - c->heap);
    rec_open(c, b, he, base, ctr, span);
    return false;
}

/* ---------------- per TU ---------------- */

/* every schema field fits rd/wr: at most 8 bytes */
static void schema_check()
{
    fd f[24];
    int n, bad = 0;
    cc::sym s = {.name = 0};
    cc::tag t = {.nenum = 1};
    cc::ctype y = {.kind = 0};
    cc::node x = {.op = 0};

    for (int pass = 0; pass < 5; pass++) {
        if (pass == 0) {
            n = sym_fd(&s, f);
        } else if (pass == 1) {
            n = tag_fd(&t, f);
        } else if (pass == 2) {
            n = field_fd(f);
        } else if (pass == 3) {
            n = ty_fd(&y, f);
        } else {
            n = attr_fd(f);
        }
        for (const auto &entry : common::vspan(f, n))
            bad |= entry.size > 8 || !entry.size;
    }
    n = node_fd(&x, f);
    for (const auto &entry : common::vspan(f, n))
        bad |= entry.size > 8 || !entry.size;
    /* SYM_REFS, FIELD_REFS: sym_fd's and field_fd's non-value fields */
    for (int pass = 0; pass < 3; pass++) {
        fd want[24];
        int m = 0;

        if (pass == 0) {
            s.kind = cc::CC_SYMBOL_NAMESPACE_TAG;
        } else {
            s.kind = cc::AST_SYMBOL_VARIABLE;
        }
        if (pass < 2) {
            n = sym_fd(&s, f);
        } else {
            n = field_fd(f);
        }
#define X(fl, k)                                                               \
    if (offsetof(cc::sym, fl) != offsetof(cc::sym, val) ||                     \
        s.kind == cc::CC_SYMBOL_NAMESPACE_TAG)                                 \
        want[m++] = FD(cc::sym, fl, k);
#define Y(fl, k) want[m++] = FD(cc::field, fl, k);
        if (pass < 2) {
            SYM_REFS(X)
        } else {
            FIELD_REFS(Y)
        }
#undef X
#undef Y
        for (int i = 0, j = 0; i <= n; i++) {
            if (i == n) {
                bad |= j != m;
                break;
            }
            if (f[static_cast<size_t>(i)].kind == cc::K_IMM)
                continue;
            bad |= j >= m ||
                   want[static_cast<size_t>(j)].off !=
                       f[static_cast<size_t>(i)].off ||
                   want[static_cast<size_t>(j)].size !=
                       f[static_cast<size_t>(i)].size ||
                   want[j].kind != f[i].kind;
            j++;
        }
    }
    if (bad) {
        fprintf(stderr, "vcc: VCC_DR: a schema field is wider than 8 bytes, or "
                        "SYM_REFS/FIELD_REFS out of sync (bug)\n");
        abort();
    }
}

static void dr_env()
{
    const char *m = getenv("VCC_DR_MAX_MB");

    if (getenv("VCC_DR")) {
        dr_mode = 1;
    } else if (getenv("VCC_DRREC")) {
        dr_mode = 2;
    } else {
        dr_mode = 0;
    }
    dr_check = getenv("VCC_DRCHECK") != nullptr;
    if (getenv("VCC_DR_GAIN"))
        dr_gain = static_cast<uint32_t>(atoi(getenv("VCC_DR_GAIN")));
    if (dr_mode) {
        schema_check();
        vm_init();
    }
    uint64_t megabytes = 512;
    if (m)
        megabytes = static_cast<uint64_t>(atoll(m));
    dr_max.store(megabytes << 20);
}

CC_PRIVATE void replay_region_begin(cc::Context *c)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;

    pthread_once(&once, dr_env);
    c->dr = nullptr;
    c->dr_on = 0;
    if (!dr_mode || c->o->dump_layouts)
        return;
    c->dr = static_cast<drrec *>(calloc(1, sizeof(drrec)));
    c->dr->nsym_bi = c->nsym, c->dr->nty_bi = c->nty, c->dr->ntag_bi = c->ntag;
}

CC_PRIVATE void replay_region_end(cc::Context *c)
{
    drrec *r = c->dr;

    if (!r)
        return;
    if (r->open) {
        rec_stop(c);
        count(cc::S_ABANDON, 0);
    }
    free(r->hs), free(r->rds.v), free(r->wm.k), free(r->wm.v);
    free(r->ws.v), free(r->wt.v), free(r->wy.v), free(r->wa.v), free(r->wst.v),
        free(r->wl.v);
    free(r->wf.v), free(r->wp.v), free(r->wb.v), free(r->wv.v), free(r->work.v);
    free(r->ops.v), free(r->opar.v), free(r->rt), free(r->rf);
    free(r->ssym), free(r->stag), free(r->sty), free(r->sattr);
    for (auto &entry : r->slot)
        free(entry);
    for (auto &entry : r->stamp)
        free(entry);
    free(r->tymap), free(r->uw.v), free(r->tpar.v);
    free(r->tk), free(r->tdone.v);
    free(r);
    c->dr = nullptr;
    c->dr_on = 0;
}

/* a declaration-cache restore replaced the state: a recording in progress is void */
void replay_restored(cc::Context *c)
{
    if (c->dr && c->dr->ctk) /* (the tags are the snapshot's) */
        memset(c->dr->tk, 0, c->dr->ctk * sizeof(*c->dr->tk));
    if (c->dr && c->dr->open) {
        c->dr->open =
            false; /* (the snapshot's tables are in place: no swap back) */
        c->dr->chk = nullptr;
        c->ptr_lo = 1;
        c->dr_on = 0;
        count(cc::S_ABANDON, 0);
    }
}

#define M(x) ((double)std::atomic_load(&(x)) / 1e6)
#define K(x) ((unsigned long long)std::atomic_load(&(x)))

void replay_statistics(char *buf, size_t n)
{
    int k;

    if (dr_mode <= 0) {
        *buf = 0;
        return;
    }
    k = snprintf(
        buf, n,
        "%s: recorded %llu: published %llu (%.1f M tok), not %llu (%.1f M), "
        "abandoned %llu; %llu entries, %.1f MB\n"
        "  at hits: no entry %llu, tried %llu variants, %s %llu (%.1f M tok), "
        "no valid variant %llu, no skip %llu,"
        " not recorded again %llu, first sight %llu, budget spent %llu",
        dr_mode == 1 ? "decl replay" : "decl replay (record only)",
        K(st_n[cc::S_OPEN]), K(st_n[cc::S_PUB]), M(st_tok[cc::S_PUB]),
        K(st_n[cc::S_NOPUB]), M(st_tok[cc::S_NOPUB]), K(st_n[cc::S_ABANDON]),
        K(st_ents), static_cast<double>(K(st_bytes)) / (1 << 20),
        K(st_n[cc::S_NOENT]), K(st_n[cc::S_TRY]),
        dr_mode == 1 ? "replayed" : "valid", K(st_n[cc::S_HIT]),
        M(st_tok[cc::S_HIT]), K(st_n[cc::S_MISS]), K(st_n[cc::S_NOSKIP]),
        K(st_n[cc::S_NEVER]), K(st_n[cc::S_FIRST]), K(st_n[cc::S_FULL]));
    if (k > 0 && static_cast<size_t>(k) + 96 < n)
        k += snprintf(buf + k, n - static_cast<size_t>(k),
                      "\n  tags known equal %llu; %llu tag contents, %.1f MB",
                      K(st_known), K(tc_n),
                      static_cast<double>(K(tc_bytes)) / (1 << 20));
    if (k > 0 && static_cast<size_t>(k) + 96 < n)
        k += snprintf(buf + k, n - static_cast<size_t>(k),
                      "\n  ms (24 MHz ticks, all threads): validate %.0f, "
                      "apply %.0f, publish %.0f, W %.0f",
                      K(tk_val) / 24e3, K(tk_apply) / 24e3, K(tk_close) / 24e3,
                      K(tk_w) / 24e3);
    if (dr_check && dr_mode == 1 && k > 0 && static_cast<size_t>(k) + 64 < n)
        k += snprintf(buf + k, n - static_cast<size_t>(k),
                      "\n  drcheck: %llu regions compared, %llu mismatches",
                      K(st_chk), K(st_chkbad));
    if (k > 0 && static_cast<size_t>(k) + 32 < n)
        k +=
            snprintf(buf + k, n - static_cast<size_t>(k), "\n  not published:");
    for (int i = 0; i < cc::F_N && k > 0 && static_cast<size_t>(k) + 48 < n;
         i++)
        if (K(st_fail[i]))
            k += snprintf(buf + k, n - static_cast<size_t>(k),
                          " %s %llu (%.1f M)", fname[static_cast<size_t>(i)],
                          K(st_fail[i]), M(st_failtok[i]));
}

} // namespace cc
