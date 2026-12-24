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
#include "common/attributes.h"
#include "common/literal.h"
#include "port/sync.h"
#include <atomic>
#include <stddef.h>

#include "cc-internal.h"
#include "common/span.h"
#include "common/fail.h"

#define VEC(AST_TYPE)                                                          \
    struct {                                                                   \
        AST_TYPE *v;                                                           \
        uint32_t n, cap;                                                       \
    }
#define VGROW(x, k)                                                            \
    do {                                                                       \
        if ((x).n + (k) > (x).cap) {                                           \
            (x).cap = ((x).n + (k)) * 2 + 32;                                  \
            (x).v = (decltype((x).v))realloc((x).v, (size_t)(x).cap *          \
                                                        sizeof(*(x).v));       \
        }                                                                      \
    } while (0)
/* VGROW for a size_t count: the test in size_t, so a count near 4 GiB
   cannot wrap past the capacity */
#define VGROW_SIZE(x, k)                                                       \
    do {                                                                       \
        if ((x).n + (size_t)(k) > (x).cap) {                                   \
            (x).cap = (uint32_t)(((x).n + (size_t)(k)) * 2 + 32);              \
            (x).v = (decltype((x).v))realloc((x).v, (size_t)(x).cap *          \
                                                        sizeof(*(x).v));       \
        }                                                                      \
    } while (0)
#define VPUSH(x, val)                                                          \
    do {                                                                       \
        VGROW(x, 1);                                                           \
        (x).v[(x).n++] = (val);                                                \
    } while (0)

namespace cc
{

using Cvec = VEC(char);

static void *xdup(const void *p, size_t n)
{
    size_t __size = 0;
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
    KImm, /* a value */
    KLoc, /* a location (ext records: not compared) */
    KShadow, /* sym.shadow (not compared; unmappable: 0, rebound by cc_symbol_bind) */
    KSym,
    KTag,
    KType,  /* qty */
    KTidx,  /* type index */
    KSelf,  /* ctype.canon of a type that is not an aligned variant: itself */
    KNode,  /* (ext records: compared as zero / non-zero) */
    KList,  /* list index */
    KList1, /* list index + 1, 0: none */
    KListo, /* a list index if the region's, else kept */
    KIpool,
    KFpool,
    KStr,  /* string index */
    KStr1, /* string index + 1, 0: none */
    KAttr,
    KParams, /* function type's aux (by cc_type_function) */
    KBad,    /* not supported */
};

constexpr auto LK_IMM = 0xff; /* (list element marks: a value, explicitly) */
#define LK_DEAD                                                                \
    0xfe /* a list nothing in the state refers to (declarator scratch): copied as is */

struct Fd {
    uint16_t off, size;
    uint8_t kind;
};
#define FD(AST_TYPE, f, k)                                                     \
    VCC_LITERAL(Fd, offsetof(AST_TYPE, f), sizeof(((AST_TYPE *)0)->f),         \
                (uint8_t)(k))
#define FDR(AST_TYPE, f0, f1, k)                                               \
    VCC_LITERAL(Fd, offsetof(AST_TYPE, f0),                                    \
                offsetof(AST_TYPE, f1) + sizeof(((AST_TYPE *)0)->f1) -         \
                    offsetof(AST_TYPE, f0),                                    \
                (uint8_t)(k))

static int sym_fd(const cc::Sym *s, Fd *o)
{
    int n = 0;

    o[n++] = FD(cc::Sym, name, cc::KImm);
    o[n++] = FD(cc::Sym, loc, cc::KLoc);
    o[n++] = FDR(cc::Sym, kind, sc, cc::KImm);
    o[n++] = FD(cc::Sym, flags, cc::KImm);
    o[n++] = FD(cc::Sym, ty, cc::KType);
    o[n++] = FD(cc::Sym, align, cc::KImm);
    o[n++] = FD(cc::Sym, val,
                s->kind == cc::CcSymbolNamespaceTag ? cc::KTag : cc::KImm);
    o[n++] = FD(cc::Sym, body, cc::KNode);
    o[n++] = FD(cc::Sym, asmname, cc::KImm);
    o[n++] = FD(cc::Sym, attrs, cc::KAttr);
    o[n++] = FD(cc::Sym, shadow, cc::KShadow);
    o[n++] = FD(cc::Sym, depth, cc::KImm);
    o[n++] = FD(cc::Sym, next, cc::KSym);
    o[n++] = FD(cc::Sym, ovl, cc::KSym);
    o[n++] = FD(cc::Sym, plb, cc::KLoc);
    o[n++] = FD(cc::Sym, ple, cc::KLoc);
    o[n++] = FD(cc::Sym, psyms, cc::KList1);
    return n;
}

/* (f: separately) */
static int tag_fd(const cc::Tag *t, Fd *o)
{
    int n = 0;

    o[n++] = FD(cc::Tag, name, cc::KImm);
    o[n++] = FD(cc::Tag, loc, cc::KLoc);
    o[n++] = FD(cc::Tag, ty, cc::KTidx);
    o[n++] = FDR(cc::Tag, flags, nfield, cc::KImm);
    o[n++] = FD(cc::Tag, size, cc::KImm);
    o[n++] = FDR(cc::Tag, align, maxalign, cc::KImm);
    o[n++] = FD(cc::Tag, typedef_name, cc::KImm);
    o[n++] = FD(cc::Tag, enums, t->nenum ? cc::KList : cc::KImm);
    o[n++] = FD(cc::Tag, nenum, cc::KImm);
    return n;
}

static int field_fd(Fd *o)
{
    int n = 0;

    o[n++] = FD(cc::Field, name, cc::KImm);
    o[n++] = FD(cc::Field, ty, cc::KType);
    o[n++] = FD(cc::Field, off, cc::KImm);
    o[n++] = FDR(cc::Field, width, bitfield, cc::KImm);
    o[n++] = FD(cc::Field, loc, cc::KLoc);
    o[n++] = FD(cc::Field, counted_by, cc::KImm);
    return n;
}

/* the fields of sym_fd and field_fd that are not values, in order (rel_build; schema_check: in sync) */
#define SYM_REFS(X)                                                            \
    X(loc, cc::KLoc)                                                           \
    X(ty, cc::KType)                                                           \
    X(val, cc::KTag)                                                           \
    X(body, cc::KNode)                                                         \
    X(attrs, cc::KAttr)                                                        \
    X(shadow, cc::KShadow)                                                     \
    X(next, cc::KSym)                                                          \
    X(ovl, cc::KSym) X(plb, cc::KLoc) X(ple, cc::KLoc) X(psyms, cc::KList1)
#define FIELD_REFS(X) X(ty, cc::KType) X(loc, cc::KLoc)

/*
 * Value masks: the bytes of a record's K_IMM fields, per schema variant, so
 * a record's values are compared (validation) or keyed (tag contents) at
 * once and only its references one by one (set by vm_init from the schemas).
 */
#define SYM_W ((sizeof(cc::Sym) + 7) / 8)
#define FIELD_W ((sizeof(cc::Field) + 7) / 8)
#define TY_W ((sizeof(Ctype) + 7) / 8)
static uint64_t vm_sym[2][SYM_W], vm_field[FIELD_W], vm_ty[32][TY_W];

static bool is_tagkind(int k)
{
    return k == cc::AstTypeStruct || k == cc::AstTypeUnion ||
           k == cc::AstTypeEnum;
}

static int ty_fd(const cc::Ctype *t, Fd *o)
{
    int n = 0;

    o[n++] = FDR(cc::Ctype, kind, flags, cc::KImm);
    o[n++] = FD(cc::Ctype, align, cc::KImm);
    o[n++] = FD(cc::Ctype, size, cc::KImm);
    o[n++] = FD(cc::Ctype, base, cc::KType);
    o[n++] = FD(cc::Ctype, n,
                t->flags & cc::AstTypeFlagVla      ? cc::KNode
                : t->flags & cc::AstTypeFlagAtomic ? cc::KTidx
                                                   : cc::KImm);
    o[n++] = FD(cc::Ctype, aux,
                is_tagkind(t->kind)              ? cc::KTag
                : t->kind == cc::AstTypeFunction ? cc::KParams
                                                 : cc::KImm);
    o[n++] = FD(cc::Ctype, canon,
                t->flags & cc::AstTypeFlagAligned ? cc::KTidx : cc::KSelf);
    return n;
}

static int attr_fd(Fd *o)
{
    int n = 0;

    o[n++] = FD(Attrs, aligned, cc::KImm);
    o[n++] = FD(Attrs, section, cc::KStr1);
    o[n++] = FD(Attrs, alias, cc::KStr1);
    o[n++] = FD(Attrs, asmname, cc::KStr1);
    o[n++] = FD(Attrs, cleanup, cc::KSym);
    o[n++] = FDR(Attrs, mode, vecsize, cc::KImm);
    o[n++] = FD(Attrs, counted_by, cc::KImm);
    o[n++] = FD(Attrs, visibility, cc::KStr1);
    o[n++] = FD(Attrs, flags, cc::KImm);
    o[n++] = FDR(Attrs, packed, destructor, cc::KImm);
    o[n++] = FDR(Attrs, nonstring, error_fn, cc::KImm);
    o[n++] = FDR(Attrs, overloadable, noinstr, cc::KImm);
    o[n++] = FD(Attrs, enable_if, cc::KImm);
    return n;
}

/* a node's operands */
static void node_kinds(const cc::Node *x, uint8_t k[3])
{
    k[0] = k[1] = k[2] = cc::KImm;
    switch (x->op) {
    case cc::AstNodeNone:
    case cc::AstNodeZero:
    case cc::AstNodeBreak:
    case cc::AstNodeContinue:
        break;
    case cc::AstNodeNumber:
        k[0] = cc::KIpool;
        break;
    case cc::AstNodeBitintNumber:
        k[0] = cc::KList;
        break;
    case cc::AstNodeFloatNumber:
        k[0] = cc::KFpool;
        break;
    case cc::AstNodeString:
        k[0] = cc::KStr;
        break;
    case cc::AstNodeVariable:
        k[0] = cc::KSym;
        break;
    case cc::AstNodeMember:
        k[0] = cc::KNode, k[1] = cc::KTag;
        break;
    case cc::AstNodeIndex:
    case cc::AstNodeBinary:
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
    case cc::AstNodeAssign:
    case cc::AstNodeComma:
    case cc::AstNodeComplex:
    case cc::AstNodeWhile:
    case cc::AstNodeDo:
    case cc::AstNodeSwitch:
        k[0] = k[1] = cc::KNode;
        break;
    case cc::AstNodeConditional:
    case cc::AstNodeIf:
        k[0] = k[1] = k[2] = cc::KNode;
        break;
    case cc::AstNodeCall:
        k[0] = cc::KNode, k[1] = cc::KList;
        break;
    case cc::AstNodeBuiltin:
    case cc::AstNodeInitializer:
        k[1] = cc::KList;
        break;
    case cc::AstNodeCast:
        k[0] = k[2] = cc::KNode;
        break;
    case cc::AstNodeUnary:
    case cc::AstNodeAddress:
    case cc::AstNodeDereference:
    case cc::AstNodePreIncrement:
    case cc::AstNodePreDecrement:
    case cc::AstNodePostIncrement:
    case cc::AstNodePostDecrement:
    case cc::AstNodeStatementExpression:
    case cc::AstNodeVaArg:
    case cc::AstNodeExpression:
    case cc::AstNodeGotoIndirect:
    case cc::AstNodeReturn:
        k[0] = cc::KNode;
        break;
    case cc::AstNodeSizeofVla:
        k[0] = cc::KNode, k[1] = cc::KType;
        break;
    case cc::AstNodeCompoundLiteral:
        k[0] = cc::KNode, k[1] = cc::KSym;
        break;
    case cc::AstNodeBlock:
        k[0] = x->aux ? cc::KList : cc::KListo, k[1] = cc::KList;
        break;
    case cc::AstNodeDeclaration:
        k[0] = cc::KSym, k[1] = cc::KNode;
        break;
    case cc::AstNodeFor:
        k[0] = k[1] = cc::KNode, k[2] = cc::KList;
        break;
    case cc::AstNodeCase:
        k[0] = k[1] = cc::KIpool, k[2] = cc::KNode;
        break;
    case cc::AstNodeDefault:
        k[2] = cc::KNode;
        break;
    default:
        k[0] = cc::KBad;
        break; /* labels, asm, designators */
    }
}

static int node_fd(const cc::Node *x, Fd *o)
{
    uint8_t k[3];
    int n = 0;

    node_kinds(x, k);
    o[n++] = FDR(cc::Node, op, aux, cc::KImm);
    o[n++] = FD(cc::Node, ty, cc::KType);
    o[n++] = FD(cc::Node, loc, cc::KLoc);
    o[n++] = FD(cc::Node, a, k[0]);
    o[n++] = FD(cc::Node, b, k[1]);
    o[n++] = FD(cc::Node, c, k[2]);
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
        uint16_t x = 0;
        memcpy(&x, p, 2);
        return x;
    }
    case 4: {
        uint32_t x = 0;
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

static inline uint64_t rd(const void *r, Fd f)
{
    return rdz(static_cast<const char *>(r) + f.off, f.size);
}
static inline void wr(void *r, Fd f, uint64_t v)
{
    wrz(static_cast<char *>(r) + f.off, f.size, v);
}

/* ---------------- entries ---------------- */

enum { WSym, WTag, WTy, WAttr, WStr, WList, WnCount };

struct Wsym {
    uint32_t a;
    cc::Sym s;
};
/* fields at wf[fo]; k: its values interned (tc_intern), set at publish */
struct Wtag {
    uint32_t a, fo;
    const void *k;
    cc::Tag t;
};
struct Wty {
    uint32_t a, po;
    uint8_t intern;
    cc::Ctype t;
}; /* params at wp[po]; intern: only as an
									   interning result, not compared */
struct Wattr {
    uint32_t a;
    Attrs r;
};
struct Wstr {
    uint32_t a, bo;
    Cstr s;
}; /* bytes at wb[bo] */
struct Wlist {
    uint32_t a, n, vo;
}; /* syms at wv[vo] */

enum { OpIntern, OpNew, OpFunc };
struct Drop {
    uint8_t op;
    uint32_t a, po;
    cc::Ctype t;
}; /* FUNC: params at opar[po], t.n of them */
struct Drread {
    uint32_t id, s, flags;
    uint8_t ns, kind;
}; /* kind, flags: of s in A */
struct Xrec {
    uint32_t w, mask;
    union {
        cc::Sym s;
        cc::Tag t;
        Attrs r;
        cc::Ctype y;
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
enum { RaSym, RaTag, RaNode, RaSpan, RaList, RaAttr, RaHeap, RaN };
enum {
    RoDs,
    RoDt,
    RoDn,
    RoDl,
    RoDi,
    RoDf,
    RoDr,
    RoDa, /* own: + (CC_COMPLEX_BINARY start - A start) */
    RoZero,
    RoW,
    RoW1,
    RoTyown,
    RoTyw,
    RoTiown,
    RoTiw
};
struct Drrel {
    uint32_t off;
    uint8_t op, size, wk, _pad;
    uint32_t arg;
};

struct Drent {
    std::atomic<Drent *> next;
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
    Drread *rd;
    uint32_t nrd;
    /* W, per kind: (A index << 32 | position) sorted, and the records by position */
    uint64_t *wk
        [cc::WnCount]; /* per kind, open addressing: (A index + 1) << 32 | position; 0: empty */
    std::array<uint32_t, cc::WnCount> wmask;
    uint32_t nw[cc::WnCount];
    Wsym *ws;
    Wtag *wt;
    Wty *wy;
    Wattr *wa;
    Wstr *wst;
    Wlist *wl;
    cc::Field *wf;
    cc::AstQualifiedType *wp;
    char *wb;
    uint32_t *wv;
    uint32_t
        *wvp; /* per wv element: its W position (W_SYM), UINT32_MAX: none */
    /* the type log */
    Drop *ops;
    uint32_t nops;
    cc::AstQualifiedType *opar;
    cc::Ctype *fin; /* per op: the final content (NEW) */
    /* own records, A's indices; heap pointers as offset + 1 into heap */
    cc::Sym *syms;
    cc::Tag *tags;
    cc::Node *nodes;
    pp::DiagSpan *spans;
    cc::NodeParentheses *parens;
    uint32_t *lists;
    uint8_t *lk; /* per list element: K_* */
    I128 *ip;
    double *fp;
    Cstr *strs;
    Attrs *attr;
    char *heap;
    size_t nheap;
    uint32_t *fpc, nfpc; /* field pieces in heap: (offset, count) */
    Drrel
        *rel[cc::RaN]; /* the own records' references, per array (rel_build) */
    uint32_t nrel[cc::RaN];
    uint32_t *dof
        [cc::RaN]; /* 4-byte own deltas, per array: offsets by op, op RO_DS + k at [dn[k], dn[k + 1]) */
    uint32_t dn[cc::RaN][cc::RoDa + 2];
    uint32_t *bind, nbind; /* syms bound at file scope, in order */
    uint32_t *tl, ntl;     /* toplevel */
    cc::LazyFunction
        *lz; /* lazy bodies the region kept (all from the header cache), A's */
    uint32_t nlz;
    Xrec *xs, *xt, *xa, *xy;
    uint32_t nxs, nxt, nxa, nxy;
    uint32_t prevloc;
    uint8_t prevflags;
    uint64_t ntok;
    size_t bytes;
};

constexpr auto DR_NB = 65536;
constexpr auto DR_VARIANTS = 8;
static std::array<std::atomic<Drent *>, DR_NB> dr_tab;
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

/* the #pragma state a region sees: pack's depth (lazy bodies) and the alignment in effect,
   ms_struct and STDC's */
static uint32_t pack_key(const cc::Context *c)
{
    return (c->npack
                ? static_cast<uint32_t>(c->npack) << 24 | c->pack[c->npack - 1]
                : 0) |
           (static_cast<uint32_t>(c->ms_struct) << 23) |
           (static_cast<uint32_t>(c->fp_state) << 20);
}

/*
 * Per key, process-wide: how often its region was seen at a boundary, and how
 * often recording it failed.  A key is recorded at its DR_SEEN-th sight (on
 * PG half of the entries recorded at the first sight were never used), and
 * not again after NEVER_AFTER failures (or abandoned recordings), as what
 * stops it (a lazy body, a pragma, asm ...) is mostly the region's own.
 */
enum {
    SOpen,
    SPub,
    SNopub,
    SAbandon,
    STry,
    SHit,
    SMiss,
    SNoent,
    SNoskip,
    SNever,
    SFirst,
    SFull,
    SnCount
};
constexpr auto NEVER_N = 65536;
constexpr auto NEVER_AFTER = 2;
constexpr auto DR_SEEN = 2;
static struct Never {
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

static Never *never_slot(uint64_t k, bool make)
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
    Never *v = never_slot(never_key(he, ctr, pack, sig), true);

    if (v)
        std::atomic_fetch_add_explicit(&v->n, n, std::memory_order_relaxed);
}

/* 0: record; S_NEVER: failed too often; S_FIRST: not seen often enough yet (this sight counted) */
static int never_record(const void *he, unsigned ctr, uint32_t pack,
                        uint64_t sig)
{
    Never *v = never_slot(never_key(he, ctr, pack, sig), true);

    if (!v)
        return 0; /* (table full here: record) */
    if (std::atomic_load_explicit(&v->n, std::memory_order_relaxed) >=
        NEVER_AFTER)
        return cc::SNever;
    return std::atomic_fetch_add_explicit(&v->seen, 1,
                                          std::memory_order_relaxed) +
                       1 <
                   DR_SEEN
               ? cc::SFirst
               : 0;
}

/* ---------------- per-TU state ---------------- */

enum {
    FDiag,
    FPragma,
    FLazy,
    FLabel,
    FAsm,
    FCplx,
    FWeak,
    FBody,
    FTywrite,
    FListwrite,
    FUnhooked,
    FExtbind,
    FUnmapped,
    FTymut,
    FOps,
    FHeap,
    FBudget,
    FVariants,
    FGain,
    FnCount
};
/* failures from the region's own tokens: the key is not recorded again */
#define F_OWN                                                                  \
    (1u << cc::FPragma | 1u << cc::FWeak | 1u << cc::FLazy |                   \
     1u << cc::FLabel | 1u << cc::FAsm | 1u << cc::FCplx)
static std::array<const char *const, cc::FnCount> fname = {
    "diag",           "pragma",   "lazy",         "label",        "asm",
    "complex",        "pweak",    "ext-var-body", "type-write",   "list-write",
    "unhooked-write", "ext-bind", "unmapped",     "type-mutated", "type-log",
    "heap",           "budget",   "variants",     "no gain"};

struct Wmap {
    uint64_t *k;
    uint32_t *v;
    uint32_t cap, n;
}; /* (kind << 32 | A index) -> position */

struct Drrec {
    bool open;
    uint64_t b;
    const void *he;
    unsigned ctr;
    uint32_t base, span, pack;
    uint32_t nsym_bi, nty_bi, ntag_bi;
    uint32_t s0, t0, y0, n0, l0, i0, f0, r0, a0, st0, tl0, tla0, lb0, as0, lzf0,
        lzt0, lzs0, pw0, ma0;
    uint32_t lzseen; /* lazy bodies checked so far (own_fail, early) */
    uint64_t ntot;   /* the region's tokens (pp) */
    int npack0, errors0, pperr0;
    uint32_t ndiag0;
    uint32_t cplx0[cc::AstTypeKindCount];
    uint32_t fail; /* F_* bits */
    size_t heap0;  /* heap used at the start */
    /* reads */
    uint64_t *hs;
    uint32_t hcap, hn;
    VEC(Drread) rds;
    /* W */
    Wmap wm;
    VEC(Wsym) ws;
    VEC(Wtag) wt;
    VEC(Wty) wy;
    VEC(Wattr) wa;
    VEC(Wstr) wst;
    VEC(Wlist) wl;
    VEC(cc::Field) wf;
    VEC(cc::AstQualifiedType) wp;
    VEC(char) wb;
    VEC(uint32_t) wv;
    VEC(uint64_t) work; /* (kind << 32 | position) */
    /* the type log */
    VEC(Drop) ops;
    VEC(cc::AstQualifiedType) opar;
    uint32_t *rt, rcap, rn; /* the region's cc_type_intern table */
    uint32_t *real, realcap;
    uint32_t *rf, rfcap, rfn; /* the region's cc_type_function table */
    uint32_t *freal, frealcap, fnreal;
    /* VCC_DRCHECK: the state at the start */
    cc::Sym *ssym;
    cc::Tag *stag;
    cc::Ctype *sty;
    Attrs *sattr;
    uint32_t csym, ctag, cty, cattr;
    /* replay scratch */
    uint32_t *slot[cc::WnCount], cslot[cc::WnCount];
    uint32_t *stamp[3], cstamp[3], gen;
    uint32_t *tymap, ctymap;
    VEC(uint64_t) uw;
    VEC(cc::AstQualifiedType) tpar;
    /* per tag: the interned values (wtag.k) a successful validation compared it with, NULL: none or written
	   since (tag_memo) */
    const void **tk;
    uint32_t ctk;
    VEC(uint64_t)
    tdone; /* this try's fully compared tags: (W position << 32 | CC_COMPLEX_BINARY index) */
    /* VCC_DR + VCC_DRCHECK: the region is parsed and compared with what this entry's replay would do */
    const struct Drent *chk;
    uint32_t chk_base;
};

/* stats */
static std::atomic<uint64_t> st_n[cc::SnCount], st_tok[cc::SnCount],
    st_fail[cc::FnCount], st_failtok[cc::FnCount], st_bytes, st_ents;

#define ADD(x, v)                                                              \
    std::atomic_fetch_add_explicit(&(x), (v), std::memory_order_relaxed)

static std::atomic<uint64_t> tk_val, tk_apply, tk_close, tk_w;
static inline uint64_t ticks()
{
    uint64_t v = 0;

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
struct Tcont {
    Tcont *next;
    uint64_t h;
    uint32_t n;
};

static inline char *replay_content_bytes(Tcont *p)
{
    return reinterpret_cast<char *>(p + 1);
}

constexpr auto TC_NB = 65536;
static std::array<std::atomic<Tcont *>, TC_NB> tc_tab;
static port::Mutex tc_mu = PORT_MUTEX_INIT;
static std::atomic<uint64_t> tc_bytes, tc_n;

static const void *tc_intern(const char *b, uint32_t n)
{
    uint64_t h = 0xcbf29ce484222325ull;
    Tcont *x = nullptr;
    uint32_t j = 0;

    for (auto entry : common::vspan(b, n))
        h = (h ^ static_cast<unsigned char>(entry)) * 0x100000001b3ull;
    j = static_cast<uint32_t>(h >> 40) & (TC_NB - 1);
    for (x = std::atomic_load_explicit(&tc_tab[j], std::memory_order_acquire);
         x; x = x->next)
        if (x->h == h && x->n == n && !memcmp(replay_content_bytes(x), b, n))
            return x;
    port::mutex_lock(&tc_mu);
    for (x = std::atomic_load_explicit(&tc_tab[j], std::memory_order_acquire);
         x; x = x->next)
        if (x->h == h && x->n == n && !memcmp(replay_content_bytes(x), b, n))
            break;
    if (!x) {
        x = static_cast<Tcont *>(malloc(sizeof(*x) + n));
        x->h = h, x->n = n;
        memcpy(replay_content_bytes(x), b, n);
        x->next =
            std::atomic_load_explicit(&tc_tab[j], std::memory_order_relaxed);
        std::atomic_store_explicit(&tc_tab[j], x, std::memory_order_release);
        ADD(tc_bytes, sizeof(*x) + n);
        ADD(tc_n, 1);
    }
    port::mutex_unlock(&tc_mu);
    return x;
}

static void tk_set(Drrec *r, uint32_t t, const void *k)
{
    if (t >= r->ctk) {
        uint32_t nc = 0;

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

static bool rs_add(Drrec *r, uint64_t k)
{
    uint32_t m = 0;

    if (r->hn * 2 >= r->hcap) {
        uint32_t ncap = 0;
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
static uint32_t wm_get(Wmap *w, uint64_t k, uint32_t v)
{
    uint32_t m = 0;

    k++;
    if (w->n * 2 >= w->cap) {
        uint32_t ncap = 0;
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

static bool wm_has(const Wmap *w, uint64_t k)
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
static uint32_t wm_find(const Wmap *w, uint64_t k)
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

static void wm_clear(Wmap *w)
{
    if (w->n)
        memset(w->k, 0, w->cap * sizeof(uint64_t));
    w->n = 0;
}

/* ---------------- recording: the world W ---------------- */

static void w_ty(cc::Context *c, uint32_t i, bool intern);

static void w_push(Drrec *r, int kind, uint32_t pos)
{
    VPUSH(r->work, (uint64_t)kind << 32 | pos);
}

static void w_sym(cc::Context *c, uint32_t s)
{
    Drrec *r = c->dr;

    if (!s || s >= r->s0 ||
        wm_get(&r->wm, static_cast<uint64_t>(cc::WSym) << 32 | s, r->ws.n) !=
            UINT32_MAX)
        return;
    VPUSH(r->ws, (VCC_LITERAL(Wsym, s, c->syms[s])));
    w_push(r, cc::WSym, r->ws.n - 1);
}

static void w_tag(cc::Context *c, uint32_t t)
{
    Drrec *r = c->dr;
    const cc::Tag *g = &c->types.tags[t];
    Wtag w;

    if (!t || t >= r->t0 ||
        wm_get(&r->wm, static_cast<uint64_t>(cc::WTag) << 32 | t, r->wt.n) !=
            UINT32_MAX)
        return;
    w.a = t, w.t = *g, w.fo = r->wf.n;
    w.k = nullptr;
    if (g->f && g->nfield) {
        VGROW(r->wf, g->nfield);
        memcpy(r->wf.v + r->wf.n, g->f, g->nfield * sizeof(cc::Field));
        r->wf.n += g->nfield;
    }
    VPUSH(r->wt, w);
    w_push(r, cc::WTag, r->wt.n - 1);
}

static void w_attr(cc::Context *c, uint32_t a)
{
    Drrec *r = c->dr;

    if (!a || a >= r->a0 ||
        wm_get(&r->wm, static_cast<uint64_t>(cc::WAttr) << 32 | a, r->wa.n) !=
            UINT32_MAX)
        return;
    VPUSH(r->wa, (VCC_LITERAL(Wattr, a, c->attr[a])));
    w_push(r, cc::WAttr, r->wa.n - 1);
}

static void w_str(cc::Context *c, uint32_t s)
{
    Drrec *r = c->dr;
    const Cstr *x = &c->strs[s];
    size_t n = static_cast<size_t>(x->n) * x->esz;

    if (!s || s >= r->st0 ||
        wm_get(&r->wm, static_cast<uint64_t>(cc::WStr) << 32 | s, r->wst.n) !=
            UINT32_MAX)
        return;
    VPUSH(r->wst, (VCC_LITERAL(Wstr, s, r->wb.n, *x)));
    VGROW_SIZE(r->wb, n);
    memcpy(r->wb.v + r->wb.n, x->s, n);
    r->wb.n += static_cast<uint32_t>(n);
}

static void w_list(cc::Context *c, uint32_t l, uint32_t n)
{
    Drrec *r = c->dr;

    if (l >= r->l0 || wm_get(&r->wm, static_cast<uint64_t>(cc::WList) << 32 | l,
                             r->wl.n) != UINT32_MAX)
        return;
    VPUSH(r->wl, (VCC_LITERAL(Wlist, l, n, r->wv.n)));
    VGROW(r->wv, n);
    memcpy(r->wv.v + r->wv.n, &c->lists[l], n * sizeof(uint32_t));
    r->wv.n += n;
    for (uint32_t i = 0; i < n; i++)
        w_sym(c, c->lists[l + i]);
}

/* the refs of an older record */
static void w_refs(cc::Context *c, const void *rec,
                   common::VspanRange<const Fd> f)
{
    for (const auto &entry : f) {
        uint64_t v = rd(rec, entry);

        switch (entry.kind) {
        case cc::KSym:
            w_sym(c, static_cast<uint32_t>(v));
            break;
        case cc::KTag:
            w_tag(c, static_cast<uint32_t>(v));
            break;
        case cc::KType:
            w_ty(c, AST_QUALIFIED_TYPE_INDEX((uint32_t)v), false);
            break;
        case cc::KTidx:
            w_ty(c, static_cast<uint32_t>(v), false);
            break;
        case cc::KAttr:
            w_attr(c, static_cast<uint32_t>(v));
            break;
        case cc::KStr:
            w_str(c, static_cast<uint32_t>(v));
            break;
        case cc::KStr1:
            if (v)
                w_str(c, static_cast<uint32_t>(v) - 1);
            break;
        case cc::KBad:
            c->dr->fail |= 1u << cc::FUnmapped;
            break;
        default:
            break;
        }
    }
}

static void w_ty(cc::Context *c, uint32_t i, bool intern)
{
    Drrec *r = c->dr;
    const cc::Ctype *t = &c->types.ty[i];
    uint32_t p = 0;
    Wty w;

    if (i < r->nty_bi || i >= r->y0)
        return;
    p = wm_get(&r->wm, static_cast<uint64_t>(cc::WTy) << 32 | i, r->wy.n);
    if (p != UINT32_MAX) {
        if (!intern && r->wy.v[p].intern) {
            r->wy.v[p].intern = 0; /* reached from a read after all: compared */
            w_push(r, cc::WTy, p);
        }
        return;
    }
    w.a = i, w.t = *t, w.intern = intern, w.po = r->wp.n;
    if (t->kind == cc::AstTypeFunction) {
        VGROW(r->wp, t->n);
        memcpy(r->wp.v + r->wp.n, &c->types.params[t->aux],
               t->n * sizeof(cc::AstQualifiedType));
        r->wp.n += t->n;
    }
    VPUSH(r->wy, w);
    if (!intern)
        w_push(r, cc::WTy, r->wy.n - 1);
}

static void w_drain(cc::Context *c)
{
    Drrec *r = c->dr;
    Fd f[24];
    int n = 0;

    while (r->work.n) {
        uint64_t x = r->work.v[--r->work.n];
        auto p = static_cast<uint32_t>(x);

        switch (static_cast<int>(x >> 32)) {
        case cc::WSym: {
            cc::Sym s = r->ws.v[p].s;

            n = sym_fd(&s, f);
            w_refs(c, &s, common::vspan(f, n));
            if (s.body && s.kind == cc::AstSymbolVariable)
                r->fail |= 1u << cc::FBody;
            if (s.psyms) {
                const cc::Ctype *t =
                    &c->types.ty[AST_QUALIFIED_TYPE_INDEX(s.ty)];

                if (t->kind != cc::AstTypeFunction)
                    r->fail |= 1u << cc::FUnmapped;
                else
                    w_list(c, s.psyms - 1, t->n);
            }
            break;
        }
        case cc::WTag: {
            Wtag w = r->wt.v[p];

            n = tag_fd(&w.t, f);
            w_refs(c, &w.t, common::vspan(f, n));
            if (w.t.nenum)
                w_list(c, w.t.enums, w.t.nenum);
            n = field_fd(f);
            for (uint32_t i = 0; i < w.t.nfield && w.t.f; i++) {
                cc::Field q = r->wf.v[w.fo + i];

                w_refs(c, &q, common::vspan(f, n));
            }
            break;
        }
        case cc::WTy: {
            Wty w = r->wy.v[p];

            n = ty_fd(&w.t, f);
            w_refs(c, &w.t, common::vspan(f, n));
            if (w.t.flags & cc::AstTypeFlagVla)
                r->fail |= 1u << cc::FUnmapped;
            if (w.t.kind == cc::AstTypeFunction)
                for (uint32_t i = 0; i < w.t.n; i++)
                    w_ty(c, AST_QUALIFIED_TYPE_INDEX(r->wp.v[w.po + i]), false);
            break;
        }
        case cc::WAttr: {
            Attrs a = r->wa.v[p].r;

            n = attr_fd(f);
            w_refs(c, &a, common::vspan(f, n));
            break;
        }
        }
    }
}

static uint32_t own_fail(cc::Context *c, Drrec *r, bool all);
static void rec_doomed(cc::Context *c, uint32_t fail);
static bool dr_pays(uint64_t tok, uint64_t lzt, uint64_t nw, uint64_t own);
static uint64_t w_count(const struct Drrec *r);

/* a name lookup (ns 0: ordinary, 1: tag) gave s */
CC_PRIVATE VNOINLINE void replay_symbol_read(cc::Context *c, int ns,
                                             uint32_t id, uint32_t s)
{
    Drrec *r = c->dr;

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
          (VCC_LITERAL(Drread, id, s, s ? c->syms[s].flags : 0, (uint8_t)ns,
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
                        FGain); /* (W alone outweighs all of the region's tokens) */
            return;
        }
    }
}

/* ---------------- recording: the type log ---------------- */

static void rt_insert(Drrec *r, cc::Context *c, uint32_t idx)
{
    uint32_t m = 0;

    if ((r->rn + 1) * 2 > r->rcap) {
        uint32_t ncap = r->rcap * 2,
                 *nh = static_cast<uint32_t *>(calloc(ncap, sizeof(uint32_t)));

        for (auto entry : common::vspan(r->rt, r->rcap)) {
            uint32_t x = entry, k = 0;

            if (!x)
                continue;
            for (k = cc::type_hash(&c->types.ty[x]) & (ncap - 1); nh[k];
                 k = (k + 1) & (ncap - 1))
                ;
            nh[k] = x;
        }
        free(r->rt);
        r->rt = nh, r->rcap = ncap;
        c->tyhash = r->rt, c->tyhcap = r->rcap;
    }
    m = r->rcap - 1;
    for (uint32_t k = cc::type_hash(&c->types.ty[idx]) & m;; k = (k + 1) & m)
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
CC_PRIVATE VNOINLINE uint32_t replay_type_intern(cc::Context *c,
                                                 const cc::Ctype *t)
{
    Drrec *r = c->dr;
    uint32_t i = 0;

    c->tyhash = r->real, c->tyhcap = r->realcap, c->dr_on = 0;
    i = cc::type_intern(c, t);
    r->real = c->tyhash, r->realcap = c->tyhcap, c->dr_on = 1;
    c->tyhash = r->rt, c->tyhcap = r->rcap;
    rt_insert(r, c, i);
    VPUSH(r->ops, (VCC_LITERAL(Drop, cc::OpIntern, i, 0, *t)));
    if (i < r->y0)
        w_ty(c, i, true);
    return i;
}

static void rf_insert(Drrec *r, cc::Context *c, uint32_t idx)
{
    uint32_t m = 0;

    if ((r->rfn + 1) * 2 > r->rfcap) {
        uint32_t ncap = r->rfcap * 2,
                 *nh = static_cast<uint32_t *>(calloc(ncap, sizeof(uint32_t)));

        for (auto entry : common::vspan(r->rf, r->rfcap)) {
            uint32_t x = entry, k = 0;
            const cc::Ctype *f = &c->types.ty[x];

            if (!x)
                continue;
            for (k = cc::type_function_hash(f->base, &c->types.params[f->aux],
                                            f->n, f->flags | f->ext << 8) &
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
        const cc::Ctype *f = &c->types.ty[idx];

        for (uint32_t k =
                 cc::type_function_hash(f->base, &c->types.params[f->aux], f->n,
                                        f->flags | f->ext << 8) &
                 m;
             ; k = (k + 1) & m)
            if (!r->rf[k]) {
                r->rf[k] = idx, r->rfn++;
                return;
            }
    }
}

CC_PRIVATE VNOINLINE cc::AstQualifiedType
replay_type_function(cc::Context *c, cc::AstQualifiedType ret,
                     const cc::AstQualifiedType *par, uint32_t n, int flags)
{
    Drrec *r = c->dr;
    uint32_t nfn = c->nfn;
    cc::AstQualifiedType q = 0;
    Drop o = {.op = cc::OpFunc, .a = 0, .po = r->opar.n, .t = {.kind = 0}};

    c->fnhash = r->freal, c->fnhcap = r->frealcap, c->nfn = r->fnreal,
    c->dr_on = 0;
    q = cc::type_function(c, ret, par, n, flags);
    r->freal = c->fnhash, r->frealcap = c->fnhcap, r->fnreal = c->nfn,
    c->dr_on = 1;
    c->fnhash = r->rf, c->fnhcap = r->rfcap, c->nfn = nfn;
    rf_insert(r, c, AST_QUALIFIED_TYPE_INDEX(q));
    o.a = AST_QUALIFIED_TYPE_INDEX(q);
    o.t.kind = cc::AstTypeFunction, o.t.flags = static_cast<uint8_t>(flags),
    o.t.ext = static_cast<uint16_t>(flags >> 8), o.t.base = ret, o.t.n = n;
    VGROW(r->opar, n);
    if (n) /* par may be NULL (implicit, unprototyped): memcpy(_, NULL, 0) is UB */
        memcpy(r->opar.v + r->opar.n, par, n * sizeof(cc::AstQualifiedType));
    r->opar.n += n;
    VPUSH(r->ops, o);
    if (AST_QUALIFIED_TYPE_INDEX(q) < r->y0)
        w_ty(c, AST_QUALIFIED_TYPE_INDEX(q), true);
    return q;
}

CC_PRIVATE VNOINLINE void replay_type_new_log(cc::Context *c, uint32_t idx)
{
    VPUSH(c->dr->ops, (VCC_LITERAL(Drop, cc::OpNew, idx, 0, c->types.ty[idx])));
}

CC_PRIVATE VNOINLINE void replay_pragma_log(cc::Context *c, int kind)
{
    Drrec *r = c->dr;

    if (!r->open)
        return;
    r->fail |= 1u << (kind == 1 ? cc::FWeak : cc::FPragma);
}

/* CC_REPLAY_TAG_WRITE_LOG: tag ti is written by the code being parsed */
CC_PRIVATE VNOINLINE void replay_tag_write_log(cc::Context *c, uint32_t ti)
{
    Drrec *r = c->dr;

    tk_set(r, ti, nullptr);
    if (r->open && ti < r->t0 && ti >= r->ntag_bi &&
        !wm_has(&r->wm, static_cast<uint64_t>(cc::WTag) << 32 | ti))
        r->fail |=
            1u << cc::
                FUnhooked; /* (an older tag the reads did not reach: the entry would miss the write) */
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
    Drrec *r = c->dr;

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
    Drrec *r = c->dr;

    r->open = true;
    r->b = b, r->he = he, r->base = base, r->ctr = ctr, r->span = span;
    r->ntot = pp::hit_token_count(he);
    r->pack = pack_key(c);
    r->s0 = c->nsym, r->t0 = c->types.ntag, r->y0 = c->types.nty,
    r->n0 = c->nnode, r->l0 = c->nlist;
    r->i0 = c->nipool, r->f0 = c->nfpool, r->st0 = c->nstr, r->a0 = c->nattr,
    r->r0 = c->types.nparams;
    r->as0 = c->nasm, r->lb0 = c->nlabel, r->tl0 = c->ntoplevel,
    r->tla0 = c->ntlasm;
    r->lzseen = c->nlzf;
    r->lzf0 = c->nlzf, r->lzt0 = c->nlzt, r->lzs0 = c->nlzs, r->pw0 = c->npweak;
    r->ma0 = c->may_alias_count;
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
        r->ssym = static_cast<cc::Sym *>(
            grow(r->ssym, &r->csym, c->nsym, sizeof(cc::Sym)));
        memcpy(r->ssym, c->syms, c->nsym * sizeof(cc::Sym));
        r->stag = static_cast<cc::Tag *>(
            grow(r->stag, &r->ctag, c->types.ntag, sizeof(cc::Tag)));
        memcpy(r->stag, c->types.tags, c->types.ntag * sizeof(cc::Tag));
        r->sty = static_cast<cc::Ctype *>(
            grow(r->sty, &r->cty, c->types.nty, sizeof(cc::Ctype)));
        memcpy(r->sty, c->types.ty, c->types.nty * sizeof(cc::Ctype));
        r->sattr = static_cast<Attrs *>(
            grow(r->sattr, &r->cattr, c->nattr, sizeof(Attrs)));
        memcpy(r->sattr, c->attr, c->nattr * sizeof(Attrs));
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
    c->ptr_lo = c->types.nty;
    c->dr_on = 1;
    count(cc::SOpen, 0);
}

/* ---------------- translation (A's indices to CC_COMPLEX_BINARY's) ---------------- */

struct Trx {
    cc::Context *c; /* CC_COMPLEX_BINARY (check: A) */
    const Drent *e;
    Drrec *r;
    bool check, bad;
    int64_t ds, dt, dn, dl, di, df, dr,
        da; /* own records: CC_COMPLEX_BINARY start - A start */
    uint32_t base_b;
    char *heap_b;
};

static int64_t wfind(const Drent *e, int k, uint32_t a)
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
static uint32_t tr_w(Trx *x, int k, uint32_t a, bool *ok)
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

static uint32_t tr_ty(Trx *x, uint32_t a)
{
    const Drent *e = x->e;
    bool ok = false;
    uint32_t b = 0;

    if (a < e->nty_bi)
        return a;
    if (a >= e->y0 && a < e->y1) {
        if (x->check) {
            return a;
        }
        return x->r->tymap[a - e->y0];
    }
    b = tr_w(x, cc::WTy, a, &ok);
    if (!ok)
        x->bad = true;
    return b;
}

static uint64_t tr(Trx *x, int k, uint64_t v64)
{
    const Drent *e = x->e;
    uint32_t v = static_cast<uint32_t>(v64), b = 0;
    bool ok = false;

    switch (k) {
    case cc::KImm:
    case cc::KParams:
    case cc::KSelf:
        return v64;
    case cc::KLoc:
        if (!v)
            return 0;
        if (v - e->base < e->span) {
            if (x->check) {
                return v;
            }
            return x->base_b + (v - e->base);
        }
        x->bad = true;
        return 0;
    case cc::KShadow:
    case cc::KSym:
        if (!v)
            return 0;
        if (v >= e->s0 && v < e->s1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->ds);
        }
        b = tr_w(x, cc::WSym, v, &ok);
        if (ok)
            return b;
        if (v < e->nsym_bi)
            return v;
        if (k == cc::KSym)
            x->bad = true;
        return 0;
    case cc::KTag:
        if (!v)
            return 0;
        if (v >= e->t0 && v < e->t1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dt);
        }
        b = tr_w(x, cc::WTag, v, &ok);
        if (ok)
            return b;
        if (v < e->ntag_bi)
            return v;
        x->bad = true;
        return 0;
    case cc::KType:
        return AST_QUALIFIED_TYPE(tr_ty(x, AST_QUALIFIED_TYPE_INDEX(v)),
                                  AST_QUALIFIED_TYPE_QUALIFIERS(v));
    case cc::KTidx:
        return tr_ty(x, v);
    case cc::KNode:
        if (!v)
            return 0;
        if (v >= e->n0 && v < e->n1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dn);
        }
        x->bad = true;
        return 0;
    case cc::KList:
        if (v >= e->l0 && v <= e->l1) /* (as rel_one) */
        {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dl);
        }
        if (!v)
            return 0;
        b = tr_w(x, cc::WList, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    case cc::KList1: {
        if (v) {
            return tr(x, cc::KList, v - 1) + 1;
        }
        return 0;
    }
    case cc::KListo: {
        if (v >= e->l0 && v <= e->l1 && !x->check) {
            return static_cast<uint32_t>(v + x->dl);
        }
        return v;
    }
    case cc::KIpool:
        if (v >= e->i0 && v < e->i1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->di);
        }
        x->bad = true;
        return 0;
    case cc::KFpool:
        if (v >= e->f0 && v < e->f1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->df);
        }
        x->bad = true;
        return 0;
    case cc::KStr:
        if (!v)
            return 0;
        if (v >= e->r0 && v < e->r1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dr);
        }
        b = tr_w(x, cc::WStr, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    case cc::KStr1: {
        if (v) {
            return tr(x, cc::KStr, v - 1) + 1;
        }
        return 0;
    }
    case cc::KAttr:
        if (!v)
            return 0;
        if (v >= e->a0 && v < e->a1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->da);
        }
        b = tr_w(x, cc::WAttr, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    default:
        x->bad = true;
        return 0;
    }
}

/* a record's refs, in place */
static void tr_rec(Trx *x, void *rec, common::VspanRange<const Fd> f,
                   uint32_t self)
{
    for (const auto &entry : f) {
        if (entry.kind == cc::KImm)
            continue;
        if (entry.kind == cc::KSelf) {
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
    for (int i = 0; i < cc::FnCount; i++)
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
        auto sets = std::to_array<const X86Features *>(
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
static uint32_t heap_piece(Cvec *h, const cc::Context *c, size_t heap0,
                           const void *p, size_t n, bool *bad)
{
    uint32_t at = 0;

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

using Relvec = VEC(Drrel);
struct Relset {
    Relvec g;
    VEC(uint32_t) d[cc::RoDa + 1];
};

/* the relocation of field f (value v64) of an own record at byte offset off; false: unmapped */
static inline VALWAYS_INLINE bool rel_one(const Drent *e, Relset *rl,
                                          uint32_t off, Fd f, uint64_t v64)
{
    uint32_t v = static_cast<uint32_t>(v64), ix = 0;
    int64_t p = 0;
    Drrel x = {.off = off + f.off,
               .op = 0,
               .size = static_cast<uint8_t>(f.size),
               .wk = 0,
               ._pad = 0,
               .arg = 0};
    int k = f.kind;

    switch (k) {
    case cc::KImm:
    case cc::KParams:
        return true;
    case cc::KLoc: /* (rel_locs: every one in the region) */
        return !v || v - e->base < e->span;
    case cc::KShadow:
    case cc::KSym:
        if (!v)
            return true;
        if (v >= e->s0 && v < e->s1) {
            x.op = cc::RoDs;
            break;
        }
        if ((p = wfind(e, cc::WSym, v)) >= 0) {
            x.op = cc::RoW, x.wk = cc::WSym, x.arg = static_cast<uint32_t>(p);
            break;
        }
        if (v < e->nsym_bi)
            return true;
        if (k == cc::KSym)
            return false;
        x.op = cc::RoZero;
        break;
    case cc::KTag:
        if (!v)
            return true;
        if (v >= e->t0 && v < e->t1) {
            x.op = cc::RoDt;
            break;
        }
        if ((p = wfind(e, cc::WTag, v)) >= 0) {
            x.op = cc::RoW, x.wk = cc::WTag, x.arg = static_cast<uint32_t>(p);
            break;
        }
        return v < e->ntag_bi;
    case cc::KType:
    case cc::KTidx: {
        if (k == cc::KType) {
            ix = AST_QUALIFIED_TYPE_INDEX(v);
        } else {
            ix = v;
        }
    }
        if (ix < e->nty_bi)
            return true;
        if (ix >= e->y0 && ix < e->y1) {
            x.op = k == cc::KType ? cc::RoTyown : cc::RoTiown,
            x.arg = ix - e->y0;
            break;
        }
        if ((p = wfind(e, cc::WTy, ix)) < 0)
            return false;
        x.op = k == cc::KType ? cc::RoTyw : cc::RoTiw,
        x.arg = static_cast<uint32_t>(p);
        break;
    case cc::KNode:
        if (!v)
            return true;
        if (v < e->n0 || v >= e->n1)
            return false;
        x.op = cc::RoDn;
        break;
    case cc::KList:
    case cc::KList1:
    case cc::KListo:
        if (k == cc::KList1) {
            if (!v)
                return true;
            v--;
        }
        if (v >= e->l0 &&
            v <=
                e->l1) { /* (l1: an empty list at the end, e.g. f(void)'s parameters) */
            x.op = cc::RoDl;
            break;
        }
        if (!v || k == cc::KListo)
            return true;
        if ((p = wfind(e, cc::WList, v)) < 0)
            return false;
        x.op = k == cc::KList1 ? cc::RoW1 : cc::RoW, x.wk = cc::WList,
        x.arg = static_cast<uint32_t>(p);
        break;
    case cc::KIpool:
    case cc::KFpool:
        if (k == cc::KIpool ? v < e->i0 || v >= e->i1 : v < e->f0 || v >= e->f1)
            return false;
        if (k == cc::KIpool) {
            x.op = cc::RoDi;
        } else {
            x.op = cc::RoDf;
        }
        break;
    case cc::KStr:
    case cc::KStr1:
        if (!v)
            return true;
        if (k == cc::KStr1 && !--v)
            return true;
        if (v >= e->r0 && v < e->r1) {
            x.op = cc::RoDr;
            break;
        }
        if ((p = wfind(e, cc::WStr, v)) < 0)
            return false;
        x.op = k == cc::KStr1 ? cc::RoW1 : cc::RoW, x.wk = cc::WStr,
        x.arg = static_cast<uint32_t>(p);
        break;
    case cc::KAttr:
        if (!v)
            return true;
        if (v >= e->a0 && v < e->a1) {
            x.op = cc::RoDa;
            break;
        }
        if ((p = wfind(e, cc::WAttr, v)) < 0)
            return false;
        x.op = cc::RoW, x.wk = cc::WAttr, x.arg = static_cast<uint32_t>(p);
        break;
    default:
        return false;
    }
    if (x.op <= cc::RoDa && x.size == 4)
        VPUSH(rl->d[x.op], x.off);
    else
        VPUSH(rl->g, x);
    return true;
}

static inline bool rel_rec(const Drent *e, Relset *rl, uint32_t off,
                           const void *rec, common::VspanRange<const Fd> f)
{
    bool ok = true;

    for (const auto &entry : f)
        ok &= rel_one(e, rl, off, entry, rd(rec, entry));
    return ok;
}

/* the relocation lists of e's own records (e->syms ... and the field pieces of e->heap); built at the
 * entry's first valid hit (rel_ready: about 40 % of the entries never get one), at publish under VCC_DRCHECK */
static bool rel_build(Drent *e)
{
    const char *h = e->heap;
    Relset rl[cc::RaN] = {nullptr};
    Fd f[24],
        sf[2] = {FD(pp::DiagSpan, b, cc::KLoc), FD(pp::DiagSpan, e, cc::KLoc)};
    int n = 0;
    bool ok = true;

#define R1(AST_TYPE, rec, fl, k)                                               \
    (ok &=                                                                     \
     rel_one(e, rs, off, FD(AST_TYPE, fl, k), rd(rec, FD(AST_TYPE, fl, k))))
    for (uint32_t i = 0; i < e->s1 - e->s0; i++) {
        const cc::Sym *y = &e->syms[i];
        uint32_t off = i * static_cast<uint32_t>(sizeof(cc::Sym));
        Relset *rs = &rl[cc::RaSym];

#define X(fl, k)                                                               \
    if (offsetof(cc::Sym, fl) != offsetof(cc::Sym, val) ||                     \
        y->kind == cc::CcSymbolNamespaceTag)                                   \
        R1(cc::Sym, y, fl, k);
        SYM_REFS(X)
#undef X
    }
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        n = tag_fd(&e->tags[i], f);
        ok &= rel_rec(e, &rl[cc::RaTag],
                      i * static_cast<uint32_t>(sizeof(cc::Tag)), &e->tags[i],
                      common::vspan(f, n));
    }
    for (uint32_t i = 0; i < e->n1 - e->n0; i++) {
        const cc::Node *y = &e->nodes[i];
        uint32_t off = i * static_cast<uint32_t>(sizeof(cc::Node));
        Relset *rs = &rl[cc::RaNode];
        uint8_t k[3];

        node_kinds(y, k); /* (node_fd: op..aux a value) */
        R1(cc::Node, y, ty, cc::KType);
        R1(cc::Node, y, loc, cc::KLoc);
        ok &= rel_one(e, rs, off, FD(cc::Node, a, k[0]), y->a);
        ok &= rel_one(e, rs, off, FD(cc::Node, b, k[1]), y->b);
        ok &= rel_one(e, rs, off, FD(cc::Node, c, k[2]), y->c);
        ok &= rel_rec(e, &rl[cc::RaSpan],
                      i * static_cast<uint32_t>(sizeof(pp::DiagSpan)),
                      &e->spans[i], sf);
    }
    for (uint32_t i = 0; i < e->l1 - e->l0; i++)
        if (e->lk[i] != cc::KImm && e->lk[i] != LK_DEAD)
            ok &= rel_one(e, &rl[cc::RaList], i * 4,
                          VCC_LITERAL(Fd, 0, 4, e->lk[i]), e->lists[i]);
    n = attr_fd(f);
    for (uint32_t i = 0; i < e->a1 - e->a0; i++)
        ok &= rel_rec(e, &rl[cc::RaAttr],
                      i * static_cast<uint32_t>(sizeof(Attrs)), &e->attr[i],
                      common::vspan(f, n));
    for (uint32_t i = 0; i < e->nfpc; i += 2)
        for (uint32_t k = 0; k + 1 < e->fpc[i + 1]; k++) {
            uint32_t off =
                e->fpc[i] + k * static_cast<uint32_t>(sizeof(cc::Field));
            const auto *y = reinterpret_cast<const cc::Field *>(h + off);
            Relset *rs = &rl[cc::RaHeap];

#define X(fl, kk) R1(cc::Field, y, fl, kk);
            FIELD_REFS(X)
#undef X
        }
#undef R1
    for (int a = 0; a < cc::RaN; a++) {
        uint32_t t = 0;

        e->rel[static_cast<size_t>(a)] = rl[a].g.v, e->nrel[a] = rl[a].g.n;
        for (int k = 0; k <= cc::RoDa; k++)
            e->dn[static_cast<size_t>(a)][k] = t, t += rl[a].d[k].n;
        e->dn[a][cc::RoDa + 1] = t;
        e->dof[a] = static_cast<uint32_t *>(malloc((t + 1) * sizeof(uint32_t)));
        for (int k = 0; k <= cc::RoDa; k++) {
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
static bool rel_ready(Drent *e)
{
    uint8_t s = std::atomic_load_explicit(&e->rst, std::memory_order_acquire);

    if (s == 2) [[likely]]
        return true;
    if (s == 0 && std::atomic_compare_exchange_strong_explicit(
                      &e->rst, &s, 1, std::memory_order_acq_rel,
                      std::memory_order_acquire)) {
        uint64_t t0 = ticks(), b = 0;
        bool ok = rel_build(e);

        for (int k = 0; k < cc::RaN; k++)
            b += e->nrel[k] * sizeof(Drrel) + e->dn[k][cc::RoDa + 1] * 4;
        ADD(dr_mem, b);
        ADD(st_bytes, b);
        if (!ok)
            ADD(st_fail[cc::FUnmapped], 1);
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
static void rel_apply(const Trx *x, char *base, int a)
{
    const struct Drrec *r = x->r;
    std::array<const int64_t, 8> d = {x->ds, x->dt, x->dn, x->dl,
                                      x->di, x->df, x->dr, x->da};
    const Drrel *rl = x->e->rel[a];
    uint32_t n = x->e->nrel[static_cast<size_t>(a)];
    const uint32_t *dof = x->e->dof[a], *dn = x->e->dn[a];

    for (int k = 0; k <= cc::RoDa; k++) {
        auto dk = static_cast<uint32_t>(d[static_cast<size_t>(k)]);

        if (!dk)
            continue;
        for (uint32_t i = dn[k]; i < dn[k + 1]; i++) {
            uint32_t v = 0;

            memcpy(&v, base + dof[i], 4);
            v += dk;
            memcpy(base + dof[i], &v, 4);
        }
    }

    for (const auto &entry : common::vspan(rl, n)) {
        const Drrel *q = &entry;
        char *p = base + q->off;
        uint64_t v = rdz(p, q->size);

        switch (q->op) {
        case cc::RoZero:
            v = 0;
            break;
        case cc::RoW:
            v = r->slot[q->wk][q->arg] - 1;
            break;
        case cc::RoW1:
            v = r->slot[q->wk][q->arg];
            break;
        case cc::RoTyown:
            v = AST_QUALIFIED_TYPE(r->tymap[q->arg],
                                   AST_QUALIFIED_TYPE_QUALIFIERS((uint32_t)v));
            break;
        case cc::RoTyw:
            v = AST_QUALIFIED_TYPE(r->slot[cc::WTy][q->arg] - 1,
                                   AST_QUALIFIED_TYPE_QUALIFIERS((uint32_t)v));
            break;
        case cc::RoTiown:
            v = r->tymap[q->arg];
            break;
        case cc::RoTiw:
            v = r->slot[cc::WTy][q->arg] - 1;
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

static uint64_t w_count(const struct Drrec *r)
{
    return static_cast<uint64_t>(r->ws.n) + r->wt.n + r->wy.n + r->wa.n +
           r->wst.n + r->wl.n;
}

/*
 * A lazy body the region kept, in CC_COMPLEX_BINARY: its tokens are in the header cache entry
 * z.e, which is immutable and the same in every TU replaying the region, so
 * only its indices and locations move.
 */
static cc::LazyFunction lz_tr(const Drent *e, const cc::LazyFunction *a,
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
static bool lz_ok(const Drent *e, const cc::LazyFunction *a)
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
static uint32_t own_fail(cc::Context *c, Drrec *r, bool all)
{
    uint32_t fail = 0;

    if (all && (c->errors != r->errors0 || c->ndiag != r->ndiag0 ||
                pp::error_count(c->p) != r->pperr0))
        fail |= 1u << cc::FDiag;
    if (c->npack != r->npack0)
        fail |= 1u << cc::FPragma;
    if (c->nlzt != r->lzt0 || c->nlzs != r->lzs0)
        fail |=
            1u
            << cc::FLazy; /* (a body kept as tokens of its own: not replayed) */
    for (uint32_t i = all ? r->lzf0 : r->lzseen; i < c->nlzf;
         i++) /* (early: only the new ones) */
        if (!c->lzf[i].hc || c->lzf[i].done)
            fail |= 1u << cc::FLazy;
    r->lzseen = c->nlzf;
    if (c->nlabel != r->lb0)
        fail |= 1u << cc::FLabel;
    if (c->nasm != r->as0 || c->ntlasm != r->tla0)
        fail |= 1u << cc::FAsm;
    if (all && memcmp(r->cplx0, c->cplx, sizeof(r->cplx0)))
        fail |= 1u << cc::FCplx;
    if (c->npweak != r->pw0)
        fail |= 1u << cc::FWeak;
    if (c->may_alias_count != r->ma0)
        fail |= 1u << cc::FPragma; /* (may_alias: codegen reads the count) */
    return fail;
}

/* a recording that cannot publish any more (see own_fail): stopped at once, not at the region's end */
static void rec_doomed(cc::Context *c, uint32_t fail)
{
    Drrec *r = c->dr;
    uint64_t tok = pp::token_count(c->p) - 1 - r->b;

    rec_stop(c);
    count(cc::SNopub, tok);
    fail_count(fail, tok);
    never_note(r->he, r->ctr, r->pack, opt_sig(c->o),
               fail & (F_OWN | 1u << cc::FGain) ? NEVER_AFTER : 1);
}

static void rec_close(cc::Context *c, uint64_t endpos)
{
    Drrec *r = c->dr;
    uint64_t tok = endpos - r->b;
    uint32_t fail = r->fail;
    Drent *e = nullptr;
    Trx x;
    Fd f[24];
    int n = 0;
    Cvec hp = {.v = nullptr};
    size_t heap0 = r->heap0;
    VEC(uint32_t) fpc = {.v = nullptr};
    VEC(Xrec)
    xs = {.v = nullptr}, xt = {.v = nullptr}, xa = {.v = nullptr},
    xy = {.v = nullptr};
    uint32_t ownty = 0;

    {
        const Drent *chk = r->chk;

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
                     (c->nsym - r->s0) + (c->types.ntag - r->t0) +
                         (c->nnode - r->n0) + r->ops.n)) {
            fail |= 1u << cc::FGain;
            goto nopub;
        }
    }

    /* writes to W (and, with VCC_DRCHECK, to anything else older) */
    for (uint32_t i = 0; i < r->ws.n; i++) {
        const cc::Sym *a = &r->ws.v[i].s, *b = &c->syms[r->ws.v[i].a];
        Xrec w = {.w = i, .mask = 0, .u = {.s = *b}};

        if (!memcmp(a, b, sizeof(cc::Sym)))
            continue;
        n = sym_fd(a, f);
        for (int k = 0; k < n; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (w.mask)
            VPUSH(xs, w);
    }
    for (uint32_t i = 0; i < r->wt.n; i++) {
        const Wtag *a = &r->wt.v[i];
        const cc::Tag *b = &c->types.tags[a->a];
        Xrec w = {.w = i, .mask = 0, .u = {.t = *b}};

        n = tag_fd(&a->t, f);
        for (int k = 0; k < n; k++)
            if (rd(&a->t, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (a->t.f != b->f)
            w.mask |= XF_F;
        else if (b->f && a->t.nfield &&
                 memcmp(&r->wf.v[a->fo], b->f, a->t.nfield * sizeof(cc::Field)))
            fail |= 1u << cc::FTywrite;
        if (w.mask)
            VPUSH(xt, w);
    }
    for (uint32_t i = 0; i < r->wy.n; i++) {
        const cc::Ctype *a = &r->wy.v[i].t, *b = &c->types.ty[r->wy.v[i].a];
        Xrec w = {.w = i, .mask = 0, .u = {.y = *b}};

        if (!memcmp(a, b, sizeof(cc::Ctype)))
            continue;
        if (r->wy.v[i].intern || !is_tagkind(a->kind) ||
            (a->flags & (cc::AstTypeFlagAligned | cc::AstTypeFlagAtomic))) {
            fail |=
                1u
                << cc::FTywrite; /* (an interned type: its hash would change) */
            continue;
        }
        n = ty_fd(a, f);
        for (int k = 0; k < n; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        VPUSH(xy, w);
    }
    for (uint32_t i = 0; i < r->wa.n; i++) {
        const Attrs *a = &r->wa.v[i].r, *b = &c->attr[r->wa.v[i].a];
        Xrec w = {.w = i, .mask = 0, .u = {.r = *b}};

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
            fail |= 1u << cc::FListwrite;
    if (dr_check) {
        for (uint32_t i = 1; i < r->s0; i++)
            if (memcmp(&r->ssym[i], &c->syms[i], sizeof(cc::Sym)) &&
                !wm_has(&r->wm, static_cast<uint64_t>(cc::WSym) << 32 | i))
                fail |= 1u << cc::FUnhooked;
        for (uint32_t i = 1; i < r->t0; i++)
            if (memcmp(&r->stag[i], &c->types.tags[i], sizeof(cc::Tag)) &&
                !wm_has(&r->wm, static_cast<uint64_t>(cc::WTag) << 32 | i))
                fail |= 1u << cc::FUnhooked;
        for (uint32_t i = 0; i < r->y0; i++)
            if (memcmp(&r->sty[i], &c->types.ty[i], sizeof(cc::Ctype)) &&
                !wm_has(&r->wm, static_cast<uint64_t>(cc::WTy) << 32 | i))
                fail |= 1u << cc::FUnhooked;
        for (uint32_t i = 1; i < r->a0; i++)
            if (memcmp(&r->sattr[i], &c->attr[i], sizeof(Attrs)) &&
                !wm_has(&r->wm, static_cast<uint64_t>(cc::WAttr) << 32 | i))
                fail |= 1u << cc::FUnhooked;
    }
    for (uint32_t i = r->tl0; i < c->ntoplevel; i++)
        if (c->toplevel[i] < r->s0)
            fail |= 1u << cc::FExtbind;
    if (fail)
        goto nopub;

    /* the entry */
    e = static_cast<Drent *>(calloc(1, sizeof(Drent)));
    e->he = r->he, e->ctr = r->ctr, e->pack = r->pack, e->sig = opt_sig(c->o);
    e->nsym_bi = r->nsym_bi, e->nty_bi = r->nty_bi, e->ntag_bi = r->ntag_bi;
    e->base = r->base, e->span = r->span;
    e->s0 = r->s0, e->s1 = c->nsym, e->t0 = r->t0, e->t1 = c->types.ntag,
    e->y0 = r->y0, e->y1 = c->types.nty;
    e->n0 = r->n0, e->n1 = c->nnode, e->l0 = r->l0, e->l1 = c->nlist,
    e->i0 = r->i0, e->i1 = c->nipool;
    e->f0 = r->f0, e->f1 = c->nfpool, e->r0 = r->st0, e->r1 = c->nstr,
    e->a0 = r->a0, e->a1 = c->nattr;
    e->ntok = tok;
    e->prevloc = c->prevloc, e->prevflags = c->prevflags;
    e->rd = static_cast<Drread *>(xdup(r->rds.v, r->rds.n * sizeof(Drread))),
    e->nrd = r->rds.n;
    {
        uint32_t nw[cc::WnCount] = {r->ws.n, r->wt.n,  r->wy.n,
                                    r->wa.n, r->wst.n, r->wl.n};

        for (int k = 0; k < cc::WnCount; k++) {
            uint32_t cap = 2;

            while (cap < nw[k] * 2)
                cap *= 2;
            e->nw[k] = nw[k];
            e->wmask[static_cast<size_t>(k)] = cap - 1;
            e->wk[k] = static_cast<uint64_t *>(calloc(cap, sizeof(uint64_t)));
            for (uint32_t i = 0; i < nw[k]; i++) {
                uint32_t a = k == cc::WSym    ? r->ws.v[i].a
                             : k == cc::WTag  ? r->wt.v[i].a
                             : k == cc::WTy   ? r->wy.v[i].a
                             : k == cc::WAttr ? r->wa.v[i].a
                             : k == cc::WStr  ? r->wst.v[i].a
                                              : r->wl.v[i].a,
                         j = 0;

                for (j = hmix(static_cast<uint64_t>(a) + 1) & (cap - 1);
                     e->wk[k][j]; j = (j + 1) & (cap - 1))
                    ;
                e->wk[k][j] = (static_cast<uint64_t>(a) + 1) << 32 | i;
            }
        }
    }
    /* the W tags' values (tag_known): the tag, its fields, its enumerators, as A had them before the region */
    {
        Cvec cb = {.v = nullptr};

        for (uint32_t i = 0; i < r->wt.n; i++) {
            Wtag *w = &r->wt.v[i];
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
        Fd f_ = (fdx);                                                         \
        uint64_t v_ = rd((rec), f_);                                           \
        if (f_.kind == cc::KType || f_.kind == cc::KTidx) {                    \
            uint32_t ix_ = f_.kind == cc::KType                                \
                               ? AST_QUALIFIED_TYPE_INDEX((uint32_t)v_)        \
                               : (uint32_t)v_;                                 \
            if (ix_ >= r->nty_bi)                                              \
                v_ = f_.kind == cc::KType                                      \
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
            if (k_ == cc::KLoc || k_ == cc::KShadow)                           \
                continue;                                                      \
            if (k_ == cc::KType || k_ == cc::KTidx) {                          \
                uint32_t ix_ = k_ == cc::KType                                 \
                                   ? AST_QUALIFIED_TYPE_INDEX((uint32_t)v_)    \
                                   : (uint32_t)v_;                             \
                if (ix_ >= r->nty_bi)                                          \
                    v_ = k_ == cc::KType                                       \
                             ? AST_QUALIFIED_TYPE_QUALIFIERS((uint32_t)v_) |   \
                                   1ull << 40                                  \
                             : 1ull << 40;                                     \
            } else if (k_ != cc::KImm) {                                       \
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
                const cc::Field *y = &r->wf.v[w->fo + j];

                PUTM(y, vm_field, FIELD_W);
                PUTR(y, FD(cc::Field, ty, cc::KType));
            }
            if (w->t.nenum) {
                uint32_t lp =
                    wm_find(&r->wm, static_cast<uint64_t>(cc::WList) << 32 |
                                        w->t.enums);

                if (lp == UINT32_MAX)
                    ok = false;
                for (uint32_t j = 0; ok && j < r->wl.v[lp].n; j++) {
                    uint32_t sp =
                        wm_find(&r->wm, static_cast<uint64_t>(cc::WSym) << 32 |
                                            r->wv.v[r->wl.v[lp].vo + j]);

                    if (sp == UINT32_MAX) {
                        ok = false;
                        break;
                    }
                    {
                        const cc::Sym *y = &r->ws.v[sp].s;

                        if (y->kind != cc::AstSymbolEnumerator || y->attrs ||
                            y->body || y->next || y->ovl || y->psyms) {
                            ok =
                                false; /* (tag_known pairs only an enumerator's type) */
                            break;
                        }
                        PUTM(y, vm_sym[0], SYM_W); /* (AST_SYMBOL_ENUMERATOR) */
#define X(fl, k)                                                               \
    if ((k) != cc::KLoc && (k) != cc::KShadow &&                               \
        offsetof(cc::Sym, fl) != offsetof(cc::Sym, val))                       \
        PUTR(y, FD(cc::Sym, fl, k));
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
    e->ws = static_cast<Wsym *>(xdup(r->ws.v, r->ws.n * sizeof(Wsym)));
    e->wt = static_cast<Wtag *>(xdup(r->wt.v, r->wt.n * sizeof(Wtag)));
    e->wy = static_cast<Wty *>(xdup(r->wy.v, r->wy.n * sizeof(Wty)));
    e->wa = static_cast<Wattr *>(xdup(r->wa.v, r->wa.n * sizeof(Wattr)));
    e->wst = static_cast<Wstr *>(xdup(r->wst.v, r->wst.n * sizeof(Wstr)));
    e->wl = static_cast<Wlist *>(xdup(r->wl.v, r->wl.n * sizeof(Wlist)));
    e->wf =
        static_cast<cc::Field *>(xdup(r->wf.v, r->wf.n * sizeof(cc::Field)));
    e->wp = static_cast<cc::AstQualifiedType *>(
        xdup(r->wp.v, r->wp.n * sizeof(cc::AstQualifiedType)));
    e->wb = static_cast<char *>(xdup(r->wb.v, r->wb.n));
    e->wv = static_cast<uint32_t *>(xdup(r->wv.v, r->wv.n * sizeof(uint32_t)));
    e->wvp = static_cast<uint32_t *>(malloc((r->wv.n + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < r->wv.n; i++)
        e->wvp[i] =
            r->wv.v[i] ? wm_find(&r->wm, static_cast<uint64_t>(cc::WSym) << 32 |
                                             r->wv.v[i])
                       : UINT32_MAX;
    e->ops = static_cast<Drop *>(xdup(r->ops.v, r->ops.n * sizeof(Drop))),
    e->nops = r->ops.n;
    e->opar = static_cast<cc::AstQualifiedType *>(
        xdup(r->opar.v, r->opar.n * sizeof(cc::AstQualifiedType)));
    e->fin =
        static_cast<cc::Ctype *>(malloc((r->ops.n + 1) * sizeof(cc::Ctype)));
    x = VCC_LITERAL(Trx, c, e, r, true, false, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);

    /* the type log: every own type made by one op, content mappable */
    for (uint32_t i = 0; i < e->nops; i++) {
        Drop *o = &e->ops[i];
        const cc::Ctype *now = &c->types.ty[o->a];

        e->fin[i] = *now;
        if (o->a >= e->y0)
            ownty++;
        if (o->op == cc::OpNew) {
            if (o->a < e->y0 || now->kind == cc::AstTypeFunction)
                fail |= 1u << cc::FOps;
            n = ty_fd(now, f);
            tr_rec(&x, &e->fin[i], common::vspan(f, n), o->a);
        } else if (o->op == cc::OpFunc) {
            tr(&x, cc::KType, o->t.base);
            for (uint32_t k = 0; k < o->t.n; k++)
                tr(&x, cc::KType, e->opar[o->po + k]);
            if (o->a >= e->y0 &&
                (now->kind != cc::AstTypeFunction || now->flags != o->t.flags ||
                 now->base != o->t.base || now->n != o->t.n || now->size != 1 ||
                 now->align != 4))
                fail |= 1u << cc::FTymut;
        } else {
            cc::Ctype t = o->t;

            if (t.kind == cc::AstTypeFunction)
                fail |= 1u << cc::FOps;
            n = ty_fd(&t, f);
            tr_rec(&x, &t, common::vspan(f, n), o->a);
            if (o->a >= e->y0) {
                cc::Ctype a = o->t, b = *now;

                if (!(a.flags & cc::AstTypeFlagAligned))
                    a.canon = b.canon = 0;
                if (memcmp(&a, &b, sizeof(cc::Ctype)))
                    fail |= 1u << cc::FTymut;
            }
        }
    }
    if (ownty != e->y1 - e->y0)
        fail |= 1u << cc::FOps;

    /* own records */
    /* (rel_build checks that their references map) */
    e->syms = static_cast<cc::Sym *>(
        xdup(&c->syms[e->s0], (e->s1 - e->s0) * sizeof(cc::Sym)));
    e->tags = static_cast<cc::Tag *>(
        xdup(&c->types.tags[e->t0], (e->t1 - e->t0) * sizeof(cc::Tag)));
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        cc::Tag *t = &e->tags[i];

        if (t->f) {
            uint32_t at =
                heap_piece(&hp, c, heap0, t->f,
                           (t->nfield + 1) * sizeof(cc::Field), &x.bad);

            VPUSH(fpc, at - 1);
            VPUSH(fpc, t->nfield + 1);
            t->f = reinterpret_cast<cc::Field *>(static_cast<uintptr_t>(at));
        }
    }
    e->nodes = static_cast<cc::Node *>(
        xdup(&c->nodes[e->n0], (e->n1 - e->n0) * sizeof(cc::Node)));
    e->spans = static_cast<pp::DiagSpan *>(
        xdup(&c->span[e->n0], (e->n1 - e->n0) * sizeof(pp::DiagSpan)));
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
        cc::Node *d = &e->nodes[i];
        pp::DiagSpan *s = &e->spans[i];

        switch (d->op) {
        case cc::AstNodeCall:
        case cc::AstNodeBuiltin:
            MARK(d->b, d->c, cc::KNode, false);
            break;
        case cc::AstNodeBlock:
            MARK(d->b, d->c, cc::KNode, false);
            if (d->aux)
                MARK(d->a, d->aux, cc::KSym, false);
            break;
        case cc::AstNodeBitintNumber:
            MARK(d->a, d->b, LK_IMM, false);
            break;
        case cc::AstNodeInitializer:
            if (d->aux == 1)
                MARK(d->b, d->c * 3, j_ % 3 == 2 ? cc::KNode : LK_IMM, false);
            else
                MARK(d->b, d->c, cc::KNode, false);
            break;
        case cc::AstNodeFor:
            MARK(d->c, 2, cc::KNode, false);
            break;
        }
        (void)s;
    }
    for (uint32_t i = 0; i < e->s1 - e->s0; i++) {
        const cc::Sym *s = &c->syms[e->s0 + i];

        if (s->psyms) {
            const cc::Ctype *t = &c->types.ty[AST_QUALIFIED_TYPE_INDEX(s->ty)];

            if (t->kind != cc::AstTypeFunction)
                x.bad = true;
            else
                MARK(s->psyms - 1, t->n, cc::KSym, true);
        }
    }
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        const cc::Tag *t = &c->types.tags[e->t0 + i];

        if (t->nenum)
            MARK(t->enums, t->nenum, cc::KSym, true);
    }
    for (uint32_t i = r->lzf0; i < c->nlzf;
         i++) /* (the lazy bodies' parameters) */
        if (c->lzf[i].npsyms)
            MARK(c->lzf[i].psyms, c->lzf[i].npsyms, cc::KSym, false);
    for (uint32_t i = 0; i < r->wt.n;
         i++) /* (written ext tags: their new enum lists) */
        if (c->types.tags[r->wt.v[i].a].nenum)
            MARK(c->types.tags[r->wt.v[i].a].enums,
                 c->types.tags[r->wt.v[i].a].nenum, cc::KSym, true);
    for (const auto &item : common::vspan(r->ws.v, r->ws.n)) {
        const cc::Sym *s = &c->syms[item.a];

        if (s->psyms && s->psyms - 1 >= e->l0) {
            const cc::Ctype *t = &c->types.ty[AST_QUALIFIED_TYPE_INDEX(s->ty)];

            if (t->kind != cc::AstTypeFunction)
                x.bad = true;
            else
                MARK(s->psyms - 1, t->n, cc::KSym, true);
        }
    }
#undef MARK
    for (uint32_t i = 0; i < e->l1 - e->l0; i++) {
        if (e->lk[i] == LK_IMM)
            e->lk[i] = cc::KImm;
        else if (!e->lk[i])
            e->lk[i] = LK_DEAD;
    }
    e->ip = static_cast<I128 *>(
        xdup(&c->ipool[e->i0], (e->i1 - e->i0) * sizeof(I128)));
    e->fp = static_cast<double *>(
        xdup(&c->fpool[e->f0], (e->f1 - e->f0) * sizeof(double)));
    e->strs = static_cast<Cstr *>(
        xdup(&c->strs[e->r0], (e->r1 - e->r0) * sizeof(Cstr)));
    for (uint32_t i = 0; i < e->r1 - e->r0; i++) {
        Cstr *s = &e->strs[i];

        s->s = reinterpret_cast<const char *>(static_cast<uintptr_t>(heap_piece(
            &hp, c, heap0, s->s, static_cast<size_t>(s->n) * s->esz, &x.bad)));
    }
    e->attr = static_cast<Attrs *>(
        xdup(&c->attr[e->a0], (e->a1 - e->a0) * sizeof(Attrs)));

    /* writes: the changed fields must map */
    for (auto &item : common::vspan(xs.v, xs.n)) {
        n = sym_fd(&item.u.s, f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x,
                   f[k].kind == cc::KShadow ? static_cast<uint32_t>(cc::KBad)
                                            : f[k].kind,
                   rd(&item.u.s, f[k]));
    }
    for (auto &item : common::vspan(xt.v, xt.n)) {
        cc::Tag *t = &item.u.t;

        n = tag_fd(t, f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x, f[k].kind, rd(t, f[k]));
        if (item.mask & XF_F) {
            Fd g[8];
            int m = field_fd(g);
            uint32_t at =
                heap_piece(&hp, c, heap0, t->f,
                           (t->nfield + 1) * sizeof(cc::Field), &x.bad);

            for (uint32_t k = 0; k < t->nfield && t->f; k++) {
                cc::Field q = t->f[k];

                tr_rec(&x, &q, common::vspan(g, m), 0);
            }
            if (at) {
                VPUSH(fpc, at - 1);
                VPUSH(fpc, t->nfield + 1);
            }
            t->f = reinterpret_cast<cc::Field *>(static_cast<uintptr_t>(at));
        }
    }
    for (auto &item : common::vspan(xy.v, xy.n)) {
        n = ty_fd(&item.u.y, f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x,
                   f[k].kind == cc::KSelf ? static_cast<uint32_t>(cc::KBad)
                                          : f[k].kind,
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
    tr(&x, cc::KLoc, e->prevloc);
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
        fail |= 1u << cc::FUnmapped;
    e->bytes = sizeof(Drent) + e->nrd * sizeof(Drread) +
               r->ws.n * sizeof(Wsym) + r->wt.n * sizeof(Wtag) +
               r->wy.n * sizeof(Wty) + r->wa.n * sizeof(Wattr) +
               r->wst.n * sizeof(Wstr) + r->wl.n * sizeof(Wlist) +
               r->wf.n * sizeof(cc::Field) + r->wp.n * 4 + r->wb.n +
               r->wv.n * 8 + e->nops * (sizeof(Drop) + sizeof(cc::Ctype)) +
               r->opar.n * 4 + (e->s1 - e->s0) * sizeof(cc::Sym) +
               (e->t1 - e->t0) * sizeof(cc::Tag) +
               (e->n1 - e->n0) * (sizeof(cc::Node) + sizeof(pp::DiagSpan)) +
               (e->l1 - e->l0) * 5 + (e->i1 - e->i0) * 16 +
               (e->f1 - e->f0) * 8 + (e->r1 - e->r0) * sizeof(Cstr) +
               (e->a1 - e->a0) * sizeof(Attrs) + e->nheap + e->nfpc * 4 +
               e->nbind * 4 + e->ntl * 4 + e->nlz * sizeof(cc::LazyFunction) +
               (e->nxs + e->nxt + e->nxa + e->nxy) * sizeof(Xrec);
    for (int k = 0; k < cc::RaN; k++)
        e->bytes += e->nrel[k] * sizeof(Drrel) + e->dn[k][cc::RoDa + 1] * 4;
    for (auto entry : e->wmask)
        e->bytes += (entry + 1) * 8;
    if (!fail) {
        uint64_t m = std::atomic_fetch_add_explicit(&dr_mem, e->bytes,
                                                    std::memory_order_relaxed);

        if (m + e->bytes >
            std::atomic_load_explicit(&dr_max, std::memory_order_relaxed))
            fail |= 1u << cc::FBudget;
    }
    if (!fail) {
        uint32_t h = key_hash(e->he, e->ctr, e->pack, e->sig), nv = 0;
        Drent *head =
            std::atomic_load_explicit(&dr_tab[h], std::memory_order_acquire);

        for (Drent *q = head; q;
             q = std::atomic_load_explicit(&q->next, std::memory_order_acquire))
            nv += q->he == e->he && q->ctr == e->ctr && q->pack == e->pack &&
                  q->sig == e->sig;
        if (nv >= DR_VARIANTS)
            fail |= 1u << cc::FVariants;
        else {
            std::atomic_store_explicit(&e->next, head,
                                       std::memory_order_relaxed);
            while (!std::atomic_compare_exchange_weak_explicit(
                &dr_tab[h], &head, e, std::memory_order_release,
                std::memory_order_acquire))
                std::atomic_store_explicit(&e->next, head,
                                           std::memory_order_relaxed);
            count(cc::SPub, tok);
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
    for (int k = 0; k < cc::RaN; k++)
        free(e->rel[k]), free(e->dof[k]);
    free(e->attr), free(e->heap), free(e->fpc), free(e->bind), free(e->tl),
        free(e->lz), free(e->xs), free(e->xt), free(e->xa), free(e->xy);
    free(e);
    hp.v = nullptr, fpc.v = nullptr;
nopub:
    free(hp.v), free(fpc.v), free(xs.v), free(xt.v), free(xa.v), free(xy.v);
    count(cc::SNopub, tok);
    fail_count(fail, tok);
    /* (what the region's own tokens do stops it every time: no second recording) */
    if (!(fail & (1u << cc::FBudget | 1u << cc::FVariants)))
        never_note(r->he, r->ctr, r->pack, opt_sig(c->o),
                   fail & (F_OWN | 1u << cc::FGain) ? NEVER_AFTER : 1);
}

/* ---------------- replay: validation ---------------- */

struct Un {
    cc::Context *c;
    const Drent *e;
    Drrec *r;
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
static bool pair_wp(Un *u, int k, uint32_t a, uint32_t b, bool *found,
                    bool push);

static bool pair_w(Un *u, int k, uint32_t a, uint32_t b, bool *found)
{
    return pair_wp(u, k, a, b, found, true);
}

static bool pair_wp(Un *u, int k, uint32_t a, uint32_t b, bool *found,
                    bool push)
{
    int64_t p = wfind(u->e, k, a);
    uint32_t *s = nullptr;

    *found = p >= 0;
    if (p < 0)
        return true;
    s = &u->r->slot[k][p];
    if (*s)
        return *s - 1 == b;
    *s = b + 1;
    if (k <= cc::WTy) {
        uint32_t lim = 0;
        if (k == cc::WSym) {
            lim = u->c->nsym;
        } else if (k == cc::WTag) {
            lim = u->c->types.ntag;
        } else {
            lim = u->c->types.nty;
        }
        uint32_t *st = u->r->stamp[k]; /* (validate: sized) */

        if (b >= lim)
            return false;
        if (st[b] == u->r->gen)
            return false; /* (two A records for one of CC_COMPLEX_BINARY's) */
        st[b] = u->r->gen;
    }
    if (push && (k != cc::WTy || !u->e->wy[p].intern))
        VPUSH(u->r->uw, (uint64_t)k << 32 | (uint32_t)p);
    return true;
}

static std::atomic<uint64_t> st_known;
static bool pair(Un *u, int k, uint64_t a64, uint64_t b64);

/* pair a record's references that tc_intern did not take as values (types not builtin, refs not 0) */
static bool refs_rest(Un *u, const void *a, const void *b,
                      common::VspanRange<const Fd> f)
{
    for (const auto &entry : f) {
        int k = entry.kind;
        uint64_t v = 0;

        if (k == cc::KImm || k == cc::KLoc || k == cc::KShadow)
            continue;
        v = rd(a, entry);
        if (k == cc::KType
                ? AST_QUALIFIED_TYPE_INDEX((uint32_t)v) < u->e->nty_bi
            : k == cc::KTidx ? v < u->e->nty_bi
                             : !v)
            continue;
        if (!pair(u, k, v, rd(b, entry)))
            return false;
    }
    return true;
}

/* map W member p (kind k) to CC_COMPLEX_BINARY's b without comparing it (pair_wp with the position known) */
static bool slot_set(Un *u, int k, uint32_t p, uint32_t b)
{
    uint32_t *s = &u->r->slot[k][p], lim = 0, *st = nullptr;

    if (*s)
        return *s - 1 == b;
    *s = b + 1;
    if (k == cc::WSym) {
        lim = u->c->nsym;
    } else if (k == cc::WTag) {
        lim = u->c->types.ntag;
    } else {
        lim = u->c->types.nty;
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
static bool tag_known(Un *u, const Wtag *w, uint32_t b, bool *ok)
{
    Drrec *r = u->r;
    const cc::Tag *bt = &u->c->types.tags[b];
    const Drent *e = u->e;
    Fd f[24];
    int n = 0;
    bool found = false;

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
        cc::AstQualifiedType a = e->wf[w->fo + i].ty;

        if (AST_QUALIFIED_TYPE_INDEX(a) >= e->nty_bi &&
            !pair(u, cc::KType, a, bt->f[i].ty))
            return true;
    }
    if (w->t.nenum) {
        int64_t q = wfind(e, cc::WList, w->t.enums);
        const Wlist *l = nullptr;
        const uint32_t *bl = &u->c->lists[bt->enums];

        if (q < 0 || bt->enums + bt->nenum > u->c->nlist ||
            !pair_wp(u, cc::WList, w->t.enums, bt->enums, &found, false))
            return true;
        l = &e->wl[q];
        for (uint32_t i = 0; i < l->n; i++) {
            uint32_t sp = e->wvp[l->vo + i];
            cc::AstQualifiedType a = 0;

            if (sp == UINT32_MAX || !slot_set(u, cc::WSym, sp, bl[i]))
                return true;
            a = e->ws[sp].s.ty; /* (the rest of an enumerator: values, or 0) */
            if (AST_QUALIFIED_TYPE_INDEX(a) >= e->nty_bi &&
                !pair(u, cc::KType, a, u->c->syms[bl[i]].ty))
                return true;
        }
    }
    *ok = true;
    return true;
}

static bool pair(Un *u, int k, uint64_t a64, uint64_t b64)
{
    const Drent *e = u->e;
    auto a = static_cast<uint32_t>(a64), b = static_cast<uint32_t>(b64);
    bool found = false;

    switch (k) {
    case cc::KImm:
        return a64 == b64;
    case cc::KLoc:
    case cc::KShadow:
    case cc::KParams:
    case cc::KSelf:
        return true;
    case cc::KNode:
        return !a == !b;
    case cc::KSym:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, cc::WSym, a, b, &found))
            return false;
        return found || (a < e->nsym_bi && a == b);
    case cc::KTag:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, cc::WTag, a, b, &found))
            return false;
        return found || (a < e->ntag_bi && a == b);
    case cc::KType:
        if (AST_QUALIFIED_TYPE_QUALIFIERS(a) !=
            AST_QUALIFIED_TYPE_QUALIFIERS(b))
            return false;
        a = AST_QUALIFIED_TYPE_INDEX(a), b = AST_QUALIFIED_TYPE_INDEX(b);
        [[fallthrough]];
    case cc::KTidx:
        if (a < e->nty_bi || b < e->nty_bi)
            return a == b;
        if (!pair_w(u, cc::WTy, a, b, &found))
            return false;
        return found;
    case cc::KAttr:
        if (!a || !b)
            return a == b;
        return pair_w(u, cc::WAttr, a, b, &found) && found;
    case cc::KStr1:
        if (!a || !b)
            return a == b;
        a--, b--;
        [[fallthrough]];
    case cc::KStr:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, cc::WStr, a, b, &found) || !found)
            return false;
        {
            const Wstr *w = &e->wst[wfind(e, cc::WStr, a)];
            const Cstr *s = &u->c->strs[b];

            return w->s.n == s->n && w->s.esz == s->esz &&
                   w->s.kind == s->kind &&
                   !memcmp(e->wb + w->bo, s->s,
                           static_cast<size_t>(s->n) * s->esz);
        }
    case cc::KList1:
        if (!a || !b)
            return a == b;
        a--, b--;
        [[fallthrough]];
    case cc::KList:
        return pair_w(u, cc::WList, a, b, &found) && found;
    default:
        return false;
    }
}

static Fd ty_refs[32][8];
static uint8_t nty_refs[32];

static int ty_vx(const cc::Ctype *t)
{
    return (t->flags & cc::AstTypeFlagVla ? 1 : 0) |
           (t->flags & cc::AstTypeFlagAtomic ? 2 : 0) |
           (is_tagkind(t->kind) ? 4 : 0) |
           (t->kind == cc::AstTypeFunction ? 8 : 0) |
           (t->flags & cc::AstTypeFlagAligned ? 16 : 0);
}

static void vm_build(common::VspanRange<const Fd> f, uint64_t *m)
{
    for (const auto &entry : f)
        if (entry.kind == cc::KImm)
            memset(reinterpret_cast<char *>(m) + entry.off, 0xff, entry.size);
}

static void vm_init()
{
    Fd f[24];
    int n = 0;
    cc::Sym s = {.name = 0};

    for (int t = 0; t < 2; t++) {
        if (t) {
            s.kind = cc::CcSymbolNamespaceTag;
        } else {
            s.kind = cc::AstSymbolVariable;
        }
        n = sym_fd(&s, f);
        vm_build(common::vspan(f, n), vm_sym[t]);
    }
    n = field_fd(f);
    vm_build(common::vspan(f, n), vm_field);
    for (int v = 0; v < 32; v++) {
        cc::Ctype y = {.kind = 0};

        if (v & 4) {
            y.kind = cc::AstTypeStruct;
        } else if (v & 8) {
            y.kind = cc::AstTypeFunction;
        } else {
            y.kind = cc::AstTypeArray;
        }
        y.flags = (v & 1 ? cc::AstTypeFlagVla : 0) |
                  (v & 2 ? cc::AstTypeFlagAtomic : 0) |
                  (v & 16 ? cc::AstTypeFlagAligned : 0);
        if ((v & 4) && (v & 8))
            continue;
        n = ty_fd(&y, f);
        vm_build(common::vspan(f, n), vm_ty[v]);
        for (const auto &entry : common::vspan(f, n))
            if (entry.kind != cc::KImm && entry.kind != cc::KLoc &&
                entry.kind != cc::KShadow && entry.kind != cc::KParams &&
                entry.kind != cc::KSelf)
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
        size_t k = 0;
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

static bool un_sym(Un *u, const cc::Sym *a, const cc::Sym *b)
{
    if (!vm_eq(a, b, vm_sym[a->kind == cc::CcSymbolNamespaceTag], SYM_W,
               sizeof(cc::Sym)))
        return false;
#define X(fl, k)                                                               \
    if ((k) != cc::KLoc && (k) != cc::KShadow &&                               \
        (offsetof(cc::Sym, fl) != offsetof(cc::Sym, val) ||                    \
         a->kind == cc::CcSymbolNamespaceTag)) {                               \
        uint64_t av_ = rd(a, FD(cc::Sym, fl, k)),                              \
                 bv_ = rd(b, FD(cc::Sym, fl, k));                              \
        if ((av_ | bv_) &&                                                     \
            !pair(u, k, av_, bv_)) /* (0, 0: equal for every kind here) */     \
            return false;                                                      \
    }
    SYM_REFS(X)
#undef X
    return true;
}

static bool un_field(Un *u, const cc::Field *a, const cc::Field *b)
{
    return vm_eq(a, b, vm_field, FIELD_W, sizeof(cc::Field)) &&
           pair(u, cc::KType, a->ty, b->ty);
}

static bool un_ty(Un *u, const cc::Ctype *a, const cc::Ctype *b)
{
    int v = ty_vx(a);

    if (!vm_eq(a, b, vm_ty[v], TY_W, sizeof(cc::Ctype)))
        return false;
    for (int i = 0; i < nty_refs[static_cast<size_t>(v)]; i++) {
        uint64_t av = rd(a, ty_refs[v][i]), bv = rd(b, ty_refs[v][i]);

        if ((av | bv) &&
            !pair(u, ty_refs[v][i].kind, av, bv)) /* (no K_LIST among them) */
            return false;
    }
    return true;
}

static bool un_rec(Un *u, const void *a, const void *b,
                   common::VspanRange<const Fd> f)
{
    for (const auto &entry : f) {
        if (!pair(u, entry.kind, rd(a, entry), rd(b, entry))) {
            return false;
        }
    }
    return true;
}

static bool unify_one(Un *u, int k, uint32_t p)
{
    const Drent *e = u->e;
    cc::Context *c = u->c;
    uint32_t b = u->r->slot[k][p] - 1;
    Fd f[24];
    int n = 0;

    switch (k) {
    case cc::WSym: {
        return un_sym(u, &e->ws[p].s, &c->syms[b]);
    }
    case cc::WTag: {
        const Wtag *w = &e->wt[p];
        const cc::Tag *bt = &c->types.tags[b];
        bool ok = false;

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
    case cc::WTy: {
        const Wty *w = &e->wy[p];
        const cc::Ctype *bt = &c->types.ty[b];

        if (!un_ty(u, &w->t, bt))
            return false;
        if (!(w->t.flags & cc::AstTypeFlagAligned) &&
            (w->t.canon != w->a || bt->canon != b))
            return false;
        if (w->t.kind == cc::AstTypeFunction)
            for (uint32_t i = 0; i < w->t.n; i++)
                if (!pair(u, cc::KType, e->wp[w->po + i],
                          c->types.params[bt->aux + i]))
                    return false;
        return true;
    }
    case cc::WAttr:
        n = attr_fd(f);
        return un_rec(u, &e->wa[p].r, &c->attr[b], common::vspan(f, n));
    case cc::WList: {
        const Wlist *w = &e->wl[p];

        if (b + w->n > c->nlist)
            return false;
        for (uint32_t i = 0; i < w->n; i++)
            if (!pair(u, cc::KSym, e->wv[w->vo + i], c->lists[b + i]))
                return false;
        return true;
    }
    }
    return true;
}

static bool validate(cc::Context *c, const Drent *e)
{
    Drrec *r = c->dr;
    Un u = {.c = c, .e = e, .r = r};

    if (e->nsym_bi != r->nsym_bi || e->nty_bi != r->nty_bi ||
        e->ntag_bi != r->ntag_bi)
        return false;
    if (++r->gen == 0) {
        for (int k = 0; k < 3; k++)
            if (r->stamp[k])
                memset(r->stamp[k], 0, r->cstamp[k] * sizeof(uint32_t));
        r->gen = 1;
    }
    for (int k = 0; k < cc::WnCount; k++)
        ensure(&r->slot[k], &r->cslot[k], e->nw[k] + 1, true);
    ensure(&r->stamp[cc::WSym], &r->cstamp[cc::WSym], c->nsym + 1, false);
    ensure(&r->stamp[cc::WTag], &r->cstamp[cc::WTag], c->types.ntag + 1, false);
    ensure(&r->stamp[cc::WTy], &r->cstamp[cc::WTy], c->types.nty + 1, false);
    r->uw.n = 0;
    r->tdone.n = 0;
    /* first the bindings themselves (bound or not, kind, flags): most variants that fail, fail here */
    for (const auto &entry : common::vspan(e->rd, e->nrd)) {
        const Drread *d = &entry;
        uint32_t **selected = nullptr;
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
        const Drread *d = &entry;
        uint32_t **selected_2 = nullptr;
        if (d->ns) {
            selected_2 = c->tdir;
        } else {
            selected_2 = c->odir;
        }
        uint32_t b = cc::scope_get(selected_2, d->id);

        if (!pair(&u, cc::KSym, d->s, b))
            return false;
        while (r->uw.n) {
            uint64_t x = r->uw.v[--r->uw.n];

            if (!unify_one(&u, static_cast<int>(x >> 32),
                           static_cast<uint32_t>(x)))
                return false;
        }
    }
    /* every member of W reached (types from interning: set by the log) */
    for (int k = 0; k < cc::WnCount; k++)
        for (uint32_t i = 0; i < e->nw[k]; i++)
            if (!r->slot[k][i] && !(k == cc::WTy && e->wy[i].intern))
                return false;
    for (uint32_t i = 0; i < r->tdone.n; i++)
        tk_set(r, static_cast<uint32_t>(r->tdone.v[i]),
               e->wt[r->tdone.v[i] >> 32].k);
    return true;
}

/* ---------------- replay: apply ---------------- */

static void apply(cc::Context *c, const Drent *e, uint32_t base_b)
{
    Drrec *r = c->dr;
    Trx x = {.c = c,
             .e = e,
             .r = r,
             .check = false,
             .bad = false,
             .ds = static_cast<int64_t>(c->nsym) - e->s0,
             .dt = static_cast<int64_t>(c->types.ntag) - e->t0,
             .dn = static_cast<int64_t>(c->nnode) - e->n0,
             .dl = static_cast<int64_t>(c->nlist) - e->l0,
             .di = static_cast<int64_t>(c->nipool) - e->i0,
             .df = static_cast<int64_t>(c->nfpool) - e->f0,
             .dr = static_cast<int64_t>(c->nstr) - e->r0,
             .da = static_cast<int64_t>(c->nattr) - e->a0,
             .base_b = base_b,
             .heap_b = nullptr};
    uint32_t ty0 = c->types.nty, lb = base_b - e->base;
    Fd f[24];
    int n = 0;

    ensure(&r->tymap, &r->ctymap, e->y1 - e->y0 + 1, false);
    /* 1. the type log */
    for (const auto &entry : common::vspan(e->ops, e->nops)) {
        const Drop *o = &entry;
        uint32_t b = 0;

        if (o->op == cc::OpNew) {
            b = cc::type_new(c, o->t.kind);
        } else if (o->op == cc::OpFunc) {
            r->tpar.n = 0;
            VGROW(r->tpar, o->t.n);
            for (uint32_t k = 0; k < o->t.n; k++)
                r->tpar.v[k] = static_cast<cc::AstQualifiedType>(
                    tr(&x, cc::KType, e->opar[o->po + k]));
            b = AST_QUALIFIED_TYPE_INDEX(cc::type_function(
                c, (cc::AstQualifiedType)tr(&x, cc::KType, o->t.base),
                r->tpar.v, o->t.n, o->t.flags | o->t.ext << 8));
        } else {
            cc::Ctype t = o->t;

            n = ty_fd(&t, f);
            tr_rec(&x, &t, common::vspan(f, n), 0);
            b = cc::type_intern(c, &t);
        }
        if (o->a >= e->y0) {
            r->tymap[o->a - e->y0] = b;
        } else if (o->a < e->nty_bi) {
            if (b != o->a) {
                VBUG("vcc: VCC_DR: type log gives another builtin type (bug)");
            }
        } else {
            int64_t p = wfind(e, cc::WTy, o->a);
            uint32_t *s = &r->slot[cc::WTy][p];

            if (*s && *s - 1 != b) {
                VBUG("vcc: VCC_DR: type log disagrees with W (bug)");
            }
            *s = b + 1;
        }
    }
    /* 2. own records */
    {
        uint32_t ns = e->s1 - e->s0;
        cc::Sym *to = &c->syms[c->nsym];

        memcpy(to, e->syms, ns * sizeof(cc::Sym));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RaSym);
        for (uint32_t i = 0; i < ns; i++) {
            REL_LOC(to[i].loc, lb);
            REL_LOC(to[i].plb, lb);
            REL_LOC(to[i].ple, lb);
        }
    }
    {
        uint32_t nt = e->t1 - e->t0;
        cc::Tag *to = &c->types.tags[c->types.ntag];

        if (e->nheap) {
            x.heap_b = static_cast<char *>(cc::heap_allocate(c, e->nheap + 16));
            x.heap_b = reinterpret_cast<char *>(
                (reinterpret_cast<uintptr_t>(x.heap_b) + 15) &
                ~static_cast<uintptr_t>(15));
            memcpy(x.heap_b, e->heap, e->nheap);
            rel_apply(&x, x.heap_b, cc::RaHeap);
            for (uint32_t i = 0; i < e->nfpc; i += 2) {
                auto *ff = reinterpret_cast<cc::Field *>(x.heap_b + e->fpc[i]);

                for (uint32_t k = 0; k + 1 < e->fpc[i + 1]; k++)
                    REL_LOC(ff[k].loc, lb);
            }
        }
        memcpy(to, e->tags, nt * sizeof(cc::Tag));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RaTag);
        for (uint32_t i = 0; i < nt; i++) {
            REL_LOC(to[i].loc, lb);
            if (to[i].f)
                to[i].f = reinterpret_cast<cc::Field *>(
                    x.heap_b + (reinterpret_cast<uintptr_t>(to[i].f) - 1));
        }
    }
    {
        uint32_t nn = e->n1 - e->n0;
        cc::Node *to = &c->nodes[c->nnode];
        pp::DiagSpan *sp = &c->span[c->nnode];

        memcpy(to, e->nodes, nn * sizeof(cc::Node));
        memcpy(sp, e->spans, nn * sizeof(pp::DiagSpan));
        memcpy(&c->paren[c->nnode], e->parens, nn * sizeof(*c->paren));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RaNode);
        for (uint32_t i = 0; i < nn; i++) {
            REL_LOC(to[i].loc, lb);
            REL_LOC(sp[i].b, lb);
            REL_LOC(sp[i].e, lb);
        }
    }
    {
        uint32_t nl = e->l1 - e->l0, *to = &c->lists[c->nlist];

        memcpy(to, e->lists, nl * sizeof(uint32_t));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RaList);
    }
    memcpy(&c->ipool[c->nipool], e->ip, (e->i1 - e->i0) * sizeof(I128));
    memcpy(&c->fpool[c->nfpool], e->fp, (e->f1 - e->f0) * sizeof(double));
    {
        uint32_t nr = e->r1 - e->r0;
        Cstr *to = &c->strs[c->nstr];

        memcpy(to, e->strs, nr * sizeof(Cstr));
        for (auto &entry : common::vspan(to, nr))
            if (entry.s)
                entry.s = x.heap_b + (reinterpret_cast<uintptr_t>(entry.s) - 1);
    }
    {
        uint32_t na = e->a1 - e->a0;
        Attrs *to = &c->attr[c->nattr];

        memcpy(to, e->attr, na * sizeof(Attrs));
        rel_apply(&x, reinterpret_cast<char *>(to), cc::RaAttr);
    }
    /* 3. the final content of the region's records and enums (and its other cc_type_new types) */
    for (uint32_t i = 0; i < e->nops; i++)
        if (e->ops[i].op == cc::OpNew) {
            uint32_t b = r->tymap[e->ops[i].a - e->y0];
            cc::Ctype t = e->fin[i];

            n = ty_fd(&t, f);
            tr_rec(&x, &t, common::vspan(f, n), b);
            c->types.ty[b] = t;
        }
    (void)ty0;
    c->nsym += e->s1 - e->s0, c->types.ntag += e->t1 - e->t0,
        c->nnode += e->n1 - e->n0, c->nlist += e->l1 - e->l0;
    c->nipool += e->i1 - e->i0, c->nfpool += e->f1 - e->f0,
        c->nstr += e->r1 - e->r0, c->nattr += e->a1 - e->a0;
    /* 4. writes to older records: the fields the region changed */
    for (const auto &entry : common::vspan(e->xs, e->nxs)) {
        const Xrec *w = &entry;
        cc::Sym *b = &c->syms[r->slot[cc::WSym][w->w] - 1];

        n = sym_fd(&w->u.s, f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.s, f[k])));
    }
    for (const auto &entry : common::vspan(e->xt, e->nxt)) {
        const Xrec *w = &entry;
        cc::Tag *b = &c->types.tags[r->slot[cc::WTag][w->w] - 1];

        tk_set(r, r->slot[cc::WTag][w->w] - 1, nullptr);
        n = tag_fd(&w->u.t, f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.t, f[k])));
        if (w->mask & XF_F) {
            if (w->u.t.f) {
                b->f = reinterpret_cast<cc::Field *>(
                    x.heap_b + (reinterpret_cast<uintptr_t>(w->u.t.f) - 1));
            } else {
                b->f = nullptr;
            }
        }
    }
    for (const auto &entry : common::vspan(e->xy, e->nxy)) {
        const Xrec *w = &entry;
        cc::Ctype *b = &c->types.ty[r->slot[cc::WTy][w->w] - 1];

        n = ty_fd(&w->u.y, f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.y, f[k])));
    }
    for (const auto &entry : common::vspan(e->xa, e->nxa)) {
        const Xrec *w = &entry;
        Attrs *b = &c->attr[r->slot[cc::WAttr][w->w] - 1];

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
            static_cast<uint32_t>(tr(&x, cc::KSym, entry));
    for (const auto &function : common::vspan(e->lz, e->nlz))
        c->lzf[c->nlzf++] = lz_tr(e, &function, x.ds, x.dl, lb, c->nlzt);
    if (e->nlz)
        cc::lazy_body_replayed(common::vspan(e->lz, e->nlz));
    c->prevloc = static_cast<uint32_t>(tr(&x, cc::KLoc, e->prevloc));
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

static bool chk_rec(cc::Context *c, Trx *x, const char *what, uint32_t i,
                    const void *a, const void *b, const Fd *f, int n,
                    uint32_t self)
{
    for (int k = 0; k < n; k++) {
        uint64_t want = 0, got = 0;

        if (f[k].kind == cc::KShadow)
            continue;
        if (f[k].kind == cc::KSelf) {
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
    Drrec *r = c->dr;
    const Drent *e = r->chk;
    Trx x = {.c = c,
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
             .base_b = r->chk_base,
             .heap_b = nullptr};
    Fd f[24];
    int n = 0;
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
    CNT("tags", e->t1 - e->t0, c->types.ntag - r->t0);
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
        const Drop *o = &e->ops[i];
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
            int64_t p = wfind(e, cc::WTy, o->a);
            uint32_t *sl = &r->slot[cc::WTy][p];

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
        const cc::Tag *a = &e->tags[i], *b = &c->types.tags[r->t0 + i];

        n = tag_fd(a, f);
        ok = chk_rec(c, &x, "tag", r->t0 + i, a, b, f, n, 0);
        if (ok && !a->f != !b->f) {
            chk_report(c, "tag f", r->t0 + i, 0, !!a->f, !!b->f);
            ok = false;
        }
        if (ok && a->f) {
            const auto *af = reinterpret_cast<const cc::Field *>(
                e->heap + (reinterpret_cast<uintptr_t>(a->f) - 1));

            n = field_fd(f);
            for (uint32_t k = 0; ok && k < a->nfield; k++)
                ok = chk_rec(c, &x, "field", k, &af[k], &b->f[k], f, n, 0);
        }
    }
    for (uint32_t i = 0; ok && i < e->n1 - e->n0; i++) {
        pp::DiagSpan sp = e->spans[i];

        n = node_fd(&e->nodes[i], f);
        ok = chk_rec(c, &x, "node", r->n0 + i, &e->nodes[i],
                     &c->nodes[r->n0 + i], f, n, 0);
        if (ok && x.bad) {
            chk_report(c, "unmapped node", i, 0, 0, 0);
            ok = false;
        }
        if (ok && (static_cast<uint32_t>(tr(&x, cc::KLoc, sp.b)) !=
                       c->span[r->n0 + i].b ||
                   static_cast<uint32_t>(tr(&x, cc::KLoc, sp.e)) !=
                       c->span[r->n0 + i].e)) {
            chk_report(c, "span", r->n0 + i, 0, 0, 0);
            ok = false;
        }
    }
    for (uint32_t i = 0; ok && i < e->l1 - e->l0; i++) {
        uint32_t want = 0;
        if (e->lk[i] == cc::KImm || e->lk[i] == LK_DEAD) {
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
        const Cstr *a = &e->strs[i], *b = &c->strs[r->st0 + i];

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
        if (e->ops[i].op == cc::OpNew) {
            uint32_t b = r->tymap[e->ops[i].a - e->y0];

            n = ty_fd(&e->fin[i], f);
            ok =
                chk_rec(c, &x, "type", b, &e->fin[i], &c->types.ty[b], f, n, b);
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
        if (static_cast<uint32_t>(tr(&x, cc::KSym, e->tl[i])) !=
            c->toplevel[r->tl0 + i]) {
            chk_report(c, "toplevel", i, 0, tr(&x, cc::KSym, e->tl[i]),
                       c->toplevel[r->tl0 + i]);
            ok = false;
        }
    for (uint32_t i = 0; ok && i < e->nxs; i++) {
        const Xrec *w = &e->xs[i];
        const cc::Sym *b = &c->syms[r->slot[cc::WSym][w->w] - 1];

        n = sym_fd(&w->u.s, f);
        for (int k = 0; ok && k < n; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.s, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "sym write", r->slot[cc::WSym][w->w] - 1, k,
                               want, rd(b, f[k]));
                    ok = false;
                }
            }
    }
    for (uint32_t i = 0; ok && i < e->nxt; i++) {
        const Xrec *w = &e->xt[i];
        const cc::Tag *b = &c->types.tags[r->slot[cc::WTag][w->w] - 1];

        n = tag_fd(&w->u.t, f);
        for (int k = 0; ok && k < n; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.t, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "tag write", r->slot[cc::WTag][w->w] - 1, k,
                               want, rd(b, f[k]));
                    ok = false;
                }
            }
    }
    for (uint32_t i = 0; ok && i < e->nxy; i++) {
        const Xrec *w = &e->xy[i];
        const cc::Ctype *b = &c->types.ty[r->slot[cc::WTy][w->w] - 1];

        n = ty_fd(&w->u.y, f);
        for (int k = 0; ok && k < n; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.y, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "type write", r->slot[cc::WTy][w->w] - 1, k,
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
    Drrec *r = c->dr;
    uint64_t pos = 0, b = 0;
    uint32_t n = 0;
    const pp::Hitreg *h = nullptr;
    const void *he = nullptr;

    if (!r->open)
        return;
    if (c->ntk != 1) {
        rec_stop(c);
        count(cc::SAbandon, 0);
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
                count(cc::SAbandon, h[i].e - r->b);
            }
            return;
        }
    if (pp::hit_open_get(c->p, &b, &he, nullptr, nullptr, nullptr) && b == r->b)
        return; /* still in it */
    rec_stop(c);
    count(cc::SAbandon, 0);
}

/* after the declaration cache: replay a region starting at tk[0], or record it; true if replayed */
CC_PRIVATE bool replay_boundary(cc::Context *c)
{
    Drrec *r = c->dr;
    uint64_t pos = 0, b = 0;
    const void *he = nullptr;
    uint32_t base = 0, span = 0, pack = 0;
    unsigned ctr = 0;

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

        std::array<Drent *, DR_VARIANTS> vs;
        std::array<uint32_t, DR_VARIANTS> vh;
        uint32_t nv = 0;

        for (Drent *e = std::atomic_load_explicit(&dr_tab[h],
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
        for (auto *entry : common::vspan(vs.data(), nv)) {
            Drent *e = entry;

            any = true;
            nvar++;
            count(cc::STry, 0);
            {
                uint64_t t0 = ticks();
                bool ok = validate(c, e);

                ADD(tk_val, ticks() - t0);
                if (!ok)
                    continue;
            }
            if (dr_mode == 1 && !rel_ready(e)) [[unlikely]]
                continue;
            count(cc::SHit, e->ntok);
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
        int selected = 0;
        if (any) {
            selected = cc::SMiss;
        } else {
            selected = cc::SNoent;
        }
        count(selected, 0);
    } else {
        count(
            cc::SNoskip,
            0); /* (and not recorded: an enclosing header being recorded changes the parse,
					   e.g. no lazy bodies from the header cache) */
        return false;
    }
    if (nvar >= DR_VARIANTS) {
        count(cc::SNever, 0);
        return false;
    }
    if (std::atomic_load_explicit(&dr_mem, std::memory_order_relaxed) >=
        std::atomic_load_explicit(&dr_max, std::memory_order_relaxed)) {
        count(
            cc::SFull,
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
    Fd f[24];
    int n = 0, bad = 0;
    cc::Sym s = {.name = 0};
    cc::Tag t = {.nenum = 1};
    cc::Ctype y = {.kind = 0};
    cc::Node x = {.op = 0};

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
        Fd want[24];
        int m = 0;

        if (pass == 0) {
            s.kind = cc::CcSymbolNamespaceTag;
        } else {
            s.kind = cc::AstSymbolVariable;
        }
        if (pass < 2) {
            n = sym_fd(&s, f);
        } else {
            n = field_fd(f);
        }
#define X(fl, k)                                                               \
    if (offsetof(cc::Sym, fl) != offsetof(cc::Sym, val) ||                     \
        s.kind == cc::CcSymbolNamespaceTag)                                    \
        want[m++] = FD(cc::Sym, fl, k);
#define Y(fl, k) want[m++] = FD(cc::Field, fl, k);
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
            if (f[static_cast<size_t>(i)].kind == cc::KImm)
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
        VBUG("vcc: VCC_DR: a schema field is wider than 8 bytes, or "
             "SYM_REFS/FIELD_REFS out of sync (bug)");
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
    static port::Once once = PORT_ONCE_INIT;

    port::once(&once, dr_env);
    c->dr = nullptr;
    c->dr_on = 0;
    if (!dr_mode || c->o->dump_layouts)
        return;
    c->dr = static_cast<Drrec *>(calloc(1, sizeof(Drrec)));
    c->dr->nsym_bi = c->nsym, c->dr->nty_bi = c->types.nty,
    c->dr->ntag_bi = c->types.ntag;
}

CC_PRIVATE void replay_region_end(cc::Context *c)
{
    Drrec *r = c->dr;

    if (!r)
        return;
    if (r->open) {
        rec_stop(c);
        count(cc::SAbandon, 0);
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
        count(cc::SAbandon, 0);
    }
}

#define M(x) ((double)std::atomic_load(&(x)) / 1e6)
#define K(x) ((unsigned long long)std::atomic_load(&(x)))

void replay_statistics(char *buf, size_t n)
{
    int k = 0;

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
        K(st_n[cc::SOpen]), K(st_n[cc::SPub]), M(st_tok[cc::SPub]),
        K(st_n[cc::SNopub]), M(st_tok[cc::SNopub]), K(st_n[cc::SAbandon]),
        K(st_ents), static_cast<double>(K(st_bytes)) / (1 << 20),
        K(st_n[cc::SNoent]), K(st_n[cc::STry]),
        dr_mode == 1 ? "replayed" : "valid", K(st_n[cc::SHit]),
        M(st_tok[cc::SHit]), K(st_n[cc::SMiss]), K(st_n[cc::SNoskip]),
        K(st_n[cc::SNever]), K(st_n[cc::SFirst]), K(st_n[cc::SFull]));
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
    for (int i = 0; i < cc::FnCount && k > 0 && static_cast<size_t>(k) + 48 < n;
         i++)
        if (K(st_fail[i]))
            k += snprintf(buf + k, n - static_cast<size_t>(k),
                          " %s %llu (%.1f M)", fname[static_cast<size_t>(i)],
                          K(st_fail[i]), M(st_failtok[i]));
}

} // namespace cc
