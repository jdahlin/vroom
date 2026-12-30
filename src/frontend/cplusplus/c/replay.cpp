/*
 * vcc front end: declaration replay per region.  Runs only with VCC_DR=1.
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
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "common/fail.h"
#include "common/literal.h"
#include "frontend/lex/keywords.h"
#include "port/sync.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

static void *xdup(const void *p, size_t n)
{
    void *q = common::HeapAllocator::allocate(std::max<size_t>(n, 1));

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

static constexpr auto LK_IMM =
    0xff; /* (list element marks: a value, explicitly) */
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

static int sym_fd(const Sym *s, Fd *o)
{
    int n = 0;

    o[n++] = FD(Sym, name, KImm);
    o[n++] = FD(Sym, loc, KLoc);
    o[n++] = FDR(Sym, kind, sc, KImm);
    o[n++] = FD(Sym, flags, KImm);
    o[n++] = FD(Sym, ty, KType);
    o[n++] = FD(Sym, align, KImm);
    o[n++] = FD(Sym, val, s->kind == CcSymbolNamespaceTag ? KTag : KImm);
    o[n++] = FD(Sym, body, KNode);
    o[n++] = FD(Sym, asmname, KImm);
    o[n++] = FD(Sym, attrs, KAttr);
    o[n++] = FD(Sym, shadow, KShadow);
    o[n++] = FD(Sym, depth, KImm);
    o[n++] = FD(Sym, next, KSym);
    o[n++] = FD(Sym, ovl, KSym);
    o[n++] = FD(Sym, plb, KLoc);
    o[n++] = FD(Sym, ple, KLoc);
    o[n++] = FD(Sym, psyms, KList1);
    return n;
}

/* (f: separately) */
static int tag_fd(const Tag *t, Fd *o)
{
    int n = 0;

    o[n++] = FD(Tag, name, KImm);
    o[n++] = FD(Tag, loc, KLoc);
    o[n++] = FD(Tag, ty, KTidx);
    o[n++] = FDR(Tag, flags, nfield, KImm);
    o[n++] = FD(Tag, size, KImm);
    o[n++] = FDR(Tag, align, maxalign, KImm);
    o[n++] = FD(Tag, typedef_name, KImm);
    o[n++] = FD(Tag, enums, t->nenum ? KList : KImm);
    o[n++] = FD(Tag, nenum, KImm);
    return n;
}

static int field_fd(Fd *o)
{
    int n = 0;

    o[n++] = FD(Field, name, KImm);
    o[n++] = FD(Field, ty, KType);
    o[n++] = FD(Field, off, KImm);
    o[n++] = FDR(Field, width, bitfield, KImm);
    o[n++] = FD(Field, loc, KLoc);
    o[n++] = FD(Field, counted_by, KImm);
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
    return k == AstTypeStruct || k == AstTypeUnion || k == AstTypeEnum;
}

static int ty_fd(const Ctype *t, Fd *o)
{
    int n = 0;

    o[n++] = FDR(Ctype, kind, flags, KImm);
    o[n++] = FD(Ctype, align, KImm);
    o[n++] = FD(Ctype, size, KImm);
    o[n++] = FD(Ctype, base, KType);
    o[n++] = FD(Ctype, n,
                t->flags & AstTypeFlagVla      ? KNode
                : t->flags & AstTypeFlagAtomic ? KTidx
                                               : KImm);
    o[n++] = FD(Ctype, aux,
                is_tagkind(t->kind)          ? KTag
                : t->kind == AstTypeFunction ? KParams
                                             : KImm);
    o[n++] = FD(Ctype, canon, t->flags & AstTypeFlagAligned ? KTidx : KSelf);
    return n;
}

static int attr_fd(Fd *o)
{
    int n = 0;

    o[n++] = FD(Attrs, aligned, KImm);
    o[n++] = FD(Attrs, section, KStr1);
    o[n++] = FD(Attrs, alias, KStr1);
    o[n++] = FD(Attrs, asmname, KStr1);
    o[n++] = FD(Attrs, cleanup, KSym);
    o[n++] = FDR(Attrs, mode, vecsize, KImm);
    o[n++] = FD(Attrs, counted_by, KImm);
    o[n++] = FD(Attrs, visibility, KStr1);
    o[n++] = FD(Attrs, flags, KImm);
    o[n++] = FDR(Attrs, packed, destructor, KImm);
    o[n++] = FDR(Attrs, nonstring, error_fn, KImm);
    o[n++] = FDR(Attrs, overloadable, noinstr, KImm);
    o[n++] = FD(Attrs, enable_if, KImm);
    return n;
}

/* a node's operands */
static void node_kinds(const Node *x, uint8_t k[3])
{
    k[0] = k[1] = k[2] = KImm;
    switch (x->op) {
    case AstNodeNone:
    case AstNodeZero:
    case AstNodeBreak:
    case AstNodeContinue:
        break;
    case AstNodeNumber:
        k[0] = KIpool;
        break;
    case AstNodeBitintNumber:
        k[0] = KList;
        break;
    case AstNodeFloatNumber:
        k[0] = KFpool;
        break;
    case AstNodeString:
        k[0] = KStr;
        break;
    case AstNodeVariable:
        k[0] = KSym;
        break;
    case AstNodeMember:
        k[0] = KNode, k[1] = KTag;
        break;
    case AstNodeIndex:
    case AstNodeBinary:
    case AstNodeLogicalAnd:
    case AstNodeLogicalOr:
    case AstNodeAssign:
    case AstNodeComma:
    case AstNodeComplex:
    case AstNodeWhile:
    case AstNodeDo:
    case AstNodeSwitch:
        k[0] = k[1] = KNode;
        break;
    case AstNodeConditional:
    case AstNodeIf:
        k[0] = k[1] = k[2] = KNode;
        break;
    case AstNodeCall:
        k[0] = KNode, k[1] = KList;
        break;
    case AstNodeBuiltin:
    case AstNodeInitializer:
        k[1] = KList;
        break;
    case AstNodeCast:
        k[0] = k[2] = KNode;
        break;
    case AstNodeUnary:
    case AstNodeAddress:
    case AstNodeDereference:
    case AstNodePreIncrement:
    case AstNodePreDecrement:
    case AstNodePostIncrement:
    case AstNodePostDecrement:
    case AstNodeStatementExpression:
    case AstNodeVaArg:
    case AstNodeExpression:
    case AstNodeGotoIndirect:
    case AstNodeReturn:
        k[0] = KNode;
        break;
    case AstNodeSizeofVla:
        k[0] = KNode, k[1] = KType;
        break;
    case AstNodeCompoundLiteral:
        k[0] = KNode, k[1] = KSym;
        break;
    case AstNodeBlock:
        k[0] = x->aux ? KList : KListo, k[1] = KList;
        break;
    case AstNodeDeclaration:
        k[0] = KSym, k[1] = KNode;
        break;
    case AstNodeFor:
        k[0] = k[1] = KNode, k[2] = KList;
        break;
    case AstNodeCase:
        k[0] = k[1] = KIpool, k[2] = KNode;
        break;
    case AstNodeDefault:
        k[2] = KNode;
        break;
    default:
        k[0] = KBad;
        break; /* labels, asm, designators */
    }
}

static int node_fd(const Node *x, Fd *o)
{
    uint8_t k[3];
    int n = 0;

    node_kinds(x, k);
    o[n++] = FDR(Node, op, aux, KImm);
    o[n++] = FD(Node, ty, KType);
    o[n++] = FD(Node, loc, KLoc);
    o[n++] = FD(Node, a, k[0]);
    o[n++] = FD(Node, b, k[1]);
    o[n++] = FD(Node, c, k[2]);
    return n;
}

/* a field of up to 8 bytes, little-endian (schema_check: no wider ones) */
static inline uint64_t rdz(const char *p, unsigned size)
{
    uint64_t v = 0;

    switch (size) {
    case 1:
        return static_cast<uint8_t>(*p);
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
        *p = static_cast<char>(v);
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
    Sym s;
};
/* fields at wf[fo]; k: its values interned (tc_intern), set at publish */
struct Wtag {
    uint32_t a, fo;
    const void *k;
    Tag t;
};
struct Wty {
    uint32_t a, po;
    uint8_t intern;
    Ctype t;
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
    Ctype t;
}; /* FUNC: params at opar[po], t.n of them */
struct Drread {
    uint32_t id, s, flags;
    uint8_t ns, kind;
}; /* kind, flags: of s in A */
struct Xrec {
    uint32_t w, mask;
    union {
        Sym s;
        Tag t;
        Attrs r;
        Ctype y;
    } u;
}; /* a write: W position,
											   changed fields */
static constexpr auto XF_F = 1u << 31; /* tag.f changed */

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
    /* W, per kind: A index -> position, and the records by position */
    std::array<common::unordered_map<uint32_t, uint32_t>, WnCount> positions;
    uint32_t nw[WnCount];
    Wsym *ws;
    Wtag *wt;
    Wty *wy;
    Wattr *wa;
    Wstr *wst;
    Wlist *wl;
    Field *wf;
    AstQualifiedType *wp;
    char *wb;
    uint32_t *wv;
    uint32_t
        *wvp; /* per wv element: its W position (W_SYM), UINT32_MAX: none */
    /* the type log */
    Drop *ops;
    uint32_t nops;
    AstQualifiedType *opar;
    Ctype *fin; /* per op: the final content (NEW) */
    /* own records, A's indices; heap pointers as offset + 1 into heap */
    Sym *syms;
    Tag *tags;
    Node *nodes;
    diag::Span *spans;
    NodeParentheses *parens;
    uint32_t *lists;
    uint8_t *lk; /* per list element: K_* */
    I128 *ip;
    double *fp;
    Cstr *strs;
    Attrs *attr;
    char *heap;
    size_t nheap;
    uint32_t *fpc, nfpc; /* field pieces in heap: (offset, count) */
    Drrel *rel[RaN]; /* the own records' references, per array (rel_build) */
    uint32_t nrel[RaN];
    uint32_t *dof
        [RaN]; /* 4-byte own deltas, per array: offsets by op, op RO_DS + k at [dn[k], dn[k + 1]) */
    uint32_t dn[RaN][RoDa + 2];
    uint32_t *bind, nbind; /* syms bound at file scope, in order */
    uint32_t *tl, ntl;     /* toplevel */
    LazyFunction
        *lz; /* lazy bodies the region kept (all from the header cache), A's */
    uint32_t nlz;
    Xrec *xs, *xt, *xa, *xy;
    uint32_t nxs, nxt, nxa, nxy;
    uint32_t prevloc;
    uint8_t prevflags;
    uint64_t ntok;
    size_t bytes;
};

static constexpr auto DR_NB = 65536;
static constexpr auto DR_VARIANTS = 8;
static std::array<std::atomic<Drent *>, DR_NB> dr_tab;
static std::atomic<uint64_t> dr_mem, dr_max;
static int dr_mode =
    -1; /* 0 off, 1 record + replay (VCC_DR), 2 record only (VCC_DRREC) */
static int dr_check;
static uint32_t dr_gain =
    10; /* VCC_DR_GAIN: publish if the estimated saving is at least gain/10 of the cost */
/* (estimated instructions: parsing a token; per W record, own record and try of a replay, recording included;
   fitted so that gain 10 is best on PG and the kernel) */
static constexpr auto DR_TOKCOST = 270;
static constexpr auto DR_WCOST = 1200;
static constexpr auto DR_OWNCOST = 320;
static constexpr auto DR_FIXCOST = 24000;

static uint64_t region_hash(const void *he, unsigned ctr, uint32_t pack,
                            uint64_t sig)
{
    uint64_t h = common::hash_combine(0, heap_offset_value(he));
    h = common::hash_combine(h, common::pair_key(ctr, pack));
    return common::hash_combine(h, sig);
}

static uint32_t key_hash(const void *he, unsigned ctr, uint32_t pack,
                         uint64_t sig)
{
    return static_cast<uint32_t>(region_hash(he, ctr, pack, sig)) & (DR_NB - 1);
}

/* the #pragma state a region sees: pack's depth (lazy bodies) and the alignment in effect,
   ms_struct and STDC's */
static uint32_t pack_key(const Context *c)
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
static constexpr auto NEVER_N = 65536;
static constexpr auto NEVER_AFTER = 2;
static constexpr auto DR_SEEN = 2;
static struct Never {
    std::atomic<uint64_t> key;
    std::atomic<uint32_t> n, seen;
} never_tab[NEVER_N];

static uint64_t never_key(const void *he, unsigned ctr, uint32_t pack,
                          uint64_t sig)
{
    return region_hash(he, ctr, pack, sig) | 1;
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
        return SNever;
    return std::atomic_fetch_add_explicit(&v->seen, 1,
                                          std::memory_order_relaxed) +
                       1 <
                   DR_SEEN
               ? SFirst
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
static std::array<const char *const, FnCount> fname = {
    "diag",           "pragma",   "lazy",         "label",        "asm",
    "complex",        "pweak",    "ext-var-body", "type-write",   "list-write",
    "unhooked-write", "ext-bind", "unmapped",     "type-mutated", "type-log",
    "heap",           "budget",   "variants",     "no gain"};

struct Drrec {
    bool open{};
    uint64_t b{};
    const void *he{};
    unsigned ctr{};
    uint32_t base{}, span{}, pack{};
    uint32_t nsym_bi{}, nty_bi{}, ntag_bi{};
    uint32_t s0{}, t0{}, y0{}, n0{}, l0{}, i0{}, f0{}, r0{}, a0{}, st0{}, tl0{},
        tla0{}, lb0{}, as0{}, lzf0{}, lzt0{}, lzs0{}, pw0{}, ma0{};
    uint32_t lzseen{}; /* lazy bodies checked so far (own_fail, early) */
    uint64_t ntot{};   /* the region's tokens (pp) */
    int npack0{}, errors0{}, pperr0{};
    uint32_t ndiag0{};
    uint32_t cplx0[AstTypeKindCount]{};
    uint32_t fail{}; /* F_* bits */
    size_t heap0{};  /* heap used at the start */
    /* reads */
    common::unordered_set<uint64_t> names; /* (name space << 31 | identifier) */
    common::vector<Drread> rds;
    /* W */
    common::unordered_map<uint64_t, uint32_t>
        world; /* (world_key) -> position */
    common::vector<Wsym> ws;
    common::vector<Wtag> wt;
    common::vector<Wty> wy;
    common::vector<Wattr> wa;
    common::vector<Wstr> wst;
    common::vector<Wlist> wl;
    common::vector<Field> wf;
    common::vector<AstQualifiedType> wp;
    common::vector<char> wb;
    common::vector<uint32_t> wv;
    common::vector<uint64_t> work; /* (kind << 32 | position) */
    /* the type log */
    common::vector<Drop> ops;
    common::vector<AstQualifiedType> opar;
    /* the types the region interned, by content */
    common::ClearableHashIndex types, function_types;
    /* VCC_DRCHECK: the state at the start */
    common::vector<Sym> ssym;
    common::vector<Tag> stag;
    common::vector<Ctype> sty;
    common::vector<Attrs> sattr;
    /* replay scratch */
    common::vector<uint32_t> slot[WnCount];
    common::vector<uint32_t> stamp[3];
    uint32_t gen{};
    common::vector<uint32_t> tymap;
    common::vector<uint64_t> uw;
    common::vector<AstQualifiedType> tpar;
    /* per tag: the interned values (wtag.k) a successful validation compared it with, NULL: none or written
	   since (tag_memo) */
    common::vector<const void *> tk;
    common::vector<uint64_t>
        tdone; /* this try's fully compared tags: (W position << 32 | CC_COMPLEX_BINARY index) */
    /* VCC_DR + VCC_DRCHECK: the region is parsed and compared with what this entry's replay would do */
    const struct Drent *chk{};
    uint32_t chk_base{};
};

/* stats */
static std::atomic<uint64_t> st_n[SnCount], st_tok[SnCount], st_fail[FnCount],
    st_failtok[FnCount], st_bytes, st_ents;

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
    return static_cast<char *>(static_cast<void *>(p + 1));
}

static constexpr auto TC_NB = 65536;
static std::array<std::atomic<Tcont *>, TC_NB> tc_tab;
static port::Mutex tc_mu = PORT_MUTEX_INIT;
static std::atomic<uint64_t> tc_bytes, tc_n;

static const void *tc_intern(const char *b, uint32_t n)
{
    uint64_t h = common::hash_fnv1a(b, n);
    Tcont *x = nullptr;
    uint32_t j = 0;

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
        x = static_cast<Tcont *>(
            common::HeapAllocator::allocate(sizeof(*x) + n));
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
    if (t >= r->tk.size()) {
        if (!k)
            return;
        r->tk.resize(size_t{t} + t / 2 + 1024);
    }
    r->tk[t] = k;
}

/* ---------------- the records of W by A index ---------------- */

static uint64_t world_key(int kind, uint32_t a)
{
    return static_cast<uint64_t>(kind) << 32 | a;
}

/* the position of the record of the kind's entry a, UINT32_MAX without one */
static uint32_t world_position(const Drrec *r, int kind, uint32_t a)
{
    auto at = r->world.find(world_key(kind, a));
    if (at == r->world.end())
        return UINT32_MAX;
    return at->second;
}

/* ---------------- recording: the world W ---------------- */

static void w_ty(Context *c, uint32_t i, bool intern);

static void w_push(Drrec *r, int kind, uint32_t pos)
{
    r->work.push_back(static_cast<uint64_t>(kind) << 32 | pos);
}

static void w_sym(Context *c, uint32_t s)
{
    Drrec *r = c->dr;

    if (!s || s >= r->s0 ||
        !r->world.try_emplace(world_key(WSym, s), r->ws.size()).second)
        return;
    r->ws.push_back(VCC_LITERAL(Wsym, s, c->syms[s]));
    w_push(r, WSym, r->ws.size() - 1);
}

static void w_tag(Context *c, uint32_t t)
{
    Drrec *r = c->dr;
    const Tag *g = &c->types.tags[t];
    Wtag w{};

    if (!t || t >= r->t0 ||
        !r->world.try_emplace(world_key(WTag, t), r->wt.size()).second)
        return;
    w.a = t, w.t = *g, w.fo = r->wf.size();
    w.k = nullptr;
    if (g->f && g->nfield) {
        memcpy(r->wf.extend(g->nfield), g->f, g->nfield * sizeof(Field));
    }
    r->wt.push_back(w);
    w_push(r, WTag, r->wt.size() - 1);
}

static void w_attr(Context *c, uint32_t a)
{
    Drrec *r = c->dr;

    if (!a || a >= r->a0 ||
        !r->world.try_emplace(world_key(WAttr, a), r->wa.size()).second)
        return;
    r->wa.push_back(VCC_LITERAL(Wattr, a, c->attr[a]));
    w_push(r, WAttr, r->wa.size() - 1);
}

static void w_str(Context *c, uint32_t s)
{
    Drrec *r = c->dr;
    const Cstr *x = &c->strs[s];
    size_t n = static_cast<size_t>(x->n) * x->esz;

    if (!s || s >= r->st0 ||
        !r->world.try_emplace(world_key(WStr, s), r->wst.size()).second)
        return;
    r->wst.push_back(VCC_LITERAL(Wstr, s, r->wb.size(), *x));
    if (n)
        memcpy(r->wb.extend(n), x->s, n);
}

static void w_list(Context *c, uint32_t l, uint32_t n)
{
    Drrec *r = c->dr;

    if (l >= r->l0 ||
        !r->world.try_emplace(world_key(WList, l), r->wl.size()).second)
        return;
    r->wl.push_back(VCC_LITERAL(Wlist, l, n, r->wv.size()));
    if (n)
        memcpy(r->wv.extend(n), &c->lists[l], n * sizeof(uint32_t));
    for (uint32_t i = 0; i < n; i++)
        w_sym(c, c->lists[l + i]);
}

/* the refs of an older record */
static void w_refs(Context *c, const void *rec, common::VspanRange<const Fd> f)
{
    for (const auto &entry : f) {
        uint64_t v = rd(rec, entry);

        switch (entry.kind) {
        case KSym:
            w_sym(c, static_cast<uint32_t>(v));
            break;
        case KTag:
            w_tag(c, static_cast<uint32_t>(v));
            break;
        case KType:
            w_ty(c, ast_type_index(static_cast<uint32_t>(v)), false);
            break;
        case KTidx:
            w_ty(c, static_cast<uint32_t>(v), false);
            break;
        case KAttr:
            w_attr(c, static_cast<uint32_t>(v));
            break;
        case KStr:
            w_str(c, static_cast<uint32_t>(v));
            break;
        case KStr1:
            if (v)
                w_str(c, static_cast<uint32_t>(v) - 1);
            break;
        case KBad:
            c->dr->fail |= 1u << FUnmapped;
            break;
        default:
            break;
        }
    }
}

static void w_ty(Context *c, uint32_t i, bool intern)
{
    Drrec *r = c->dr;
    const Ctype *t = &c->types.ty[i];
    Wty w{};

    if (i < r->nty_bi || i >= r->y0)
        return;
    if (auto [at, added] =
            r->world.try_emplace(world_key(WTy, i), r->wy.size());
        !added) {
        uint32_t p = at->second;
        if (!intern && r->wy[p].intern) {
            r->wy[p].intern = 0; /* reached from a read after all: compared */
            w_push(r, WTy, p);
        }
        return;
    }
    w.a = i, w.t = *t, w.intern = intern, w.po = r->wp.size();
    if (t->kind == AstTypeFunction && t->n)
        memcpy(r->wp.extend(t->n), &c->types.params[t->aux],
               t->n * sizeof(AstQualifiedType));
    r->wy.push_back(w);
    if (!intern)
        w_push(r, WTy, r->wy.size() - 1);
}

static void w_drain(Context *c)
{
    Drrec *r = c->dr;
    Fd f[24];
    int n = 0;

    while (!r->work.empty()) {
        uint64_t x = r->work.back();
        r->work.pop_back();
        auto p = static_cast<uint32_t>(x);

        switch (static_cast<int>(x >> 32)) {
        case WSym: {
            Sym s = r->ws[p].s;

            n = sym_fd(&s, f);
            w_refs(c, &s, common::vspan(f, n));
            if (s.body && s.kind == AstSymbolVariable)
                r->fail |= 1u << FBody;
            if (s.psyms) {
                const Ctype *t = &c->types.ty[ast_type_index(s.ty)];

                if (t->kind != AstTypeFunction)
                    r->fail |= 1u << FUnmapped;
                else
                    w_list(c, s.psyms - 1, t->n);
            }
            break;
        }
        case WTag: {
            Wtag w = r->wt[p];

            n = tag_fd(&w.t, f);
            w_refs(c, &w.t, common::vspan(f, n));
            if (w.t.nenum)
                w_list(c, w.t.enums, w.t.nenum);
            n = field_fd(f);
            for (uint32_t i = 0; i < w.t.nfield && w.t.f; i++) {
                Field q = r->wf[w.fo + i];

                w_refs(c, &q, common::vspan(f, n));
            }
            break;
        }
        case WTy: {
            Wty w = r->wy[p];

            n = ty_fd(&w.t, f);
            w_refs(c, &w.t, common::vspan(f, n));
            if (w.t.flags & AstTypeFlagVla)
                r->fail |= 1u << FUnmapped;
            if (w.t.kind == AstTypeFunction)
                for (uint32_t i = 0; i < w.t.n; i++)
                    w_ty(c, ast_type_index(r->wp[w.po + i]), false);
            break;
        }
        case WAttr: {
            Attrs a = r->wa[p].r;

            n = attr_fd(f);
            w_refs(c, &a, common::vspan(f, n));
            break;
        }
        }
    }
}

static uint32_t own_fail(Context *c, Drrec *r, bool all);
static void rec_doomed(Context *c, uint32_t fail);
static bool dr_pays(uint64_t tok, uint64_t lzt, uint64_t nw, uint64_t own);
static uint64_t w_count(const struct Drrec *r);

/* a name lookup (ns 0: ordinary, 1: tag) gave s */
VNOINLINE void replay_symbol_read(Context *c, int ns, uint32_t id, uint32_t s)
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
    if (!r->names.insert(static_cast<uint64_t>(ns) << 31 | id).second)
        return;
    r->rds.push_back(VCC_LITERAL(Drread, id, s, s ? c->syms[s].flags : 0,
                                 (uint8_t)ns,
                                 (uint8_t)(s ? c->syms[s].kind : 0)));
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

/*
 * While a region is recorded, cc_type_intern and cc_type_function go to
 * cc_replay_type_intern / cc_replay_type_function, which look in tables of the
 * region's own first and so reach the unit's once per structural type
 * the region interns: its type log.  cc_type_pointer's
 * cache ignores pointer types from before the region (ptr_lo).
 */
VNOINLINE uint32_t replay_type_intern(Context *c, const Ctype *t)
{
    Drrec *r = c->dr;
    uint32_t hash = type_hash(t);
    uint32_t i = r->types.find(
        hash, [&](uint32_t e) { return type_equal(&c->types.ty[e], t); });

    if (i != common::no_index)
        return i;
    c->dr_on = 0;
    i = type_intern(c, t);
    c->dr_on = 1;
    r->types.insert(hash, i);
    r->ops.push_back(VCC_LITERAL(Drop, OpIntern, i, 0, *t));
    if (i < r->y0)
        w_ty(c, i, true);
    return i;
}

VNOINLINE AstQualifiedType replay_type_function(Context *c,
                                                AstQualifiedType ret,
                                                const AstQualifiedType *par,
                                                uint32_t n, int flags)
{
    Drrec *r = c->dr;
    uint32_t hash = type_function_hash(ret, par, n, flags);
    uint32_t known = r->function_types.find(hash, [&](uint32_t e) {
        return type_is_function(c, e, ret, par, n, flags);
    });
    AstQualifiedType q = 0;
    Drop o = {.op = OpFunc, .a = 0, .po = r->opar.size(), .t = {.kind = 0}};

    if (known != common::no_index)
        return ast_qualified_type(known, 0);
    c->dr_on = 0;
    q = type_function(c, ret, par, n, flags);
    c->dr_on = 1;
    r->function_types.insert(hash, ast_type_index(q));
    o.a = ast_type_index(q);
    o.t.kind = AstTypeFunction, o.t.flags = static_cast<uint8_t>(flags),
    o.t.ext = static_cast<uint16_t>(flags >> 8), o.t.base = ret, o.t.n = n;
    if (n) /* par may be NULL (implicit, unprototyped): memcpy(_, NULL, 0) is UB */
        memcpy(r->opar.extend(n), par, n * sizeof(AstQualifiedType));
    r->ops.push_back(o);
    if (ast_type_index(q) < r->y0)
        w_ty(c, ast_type_index(q), true);
    return q;
}

VNOINLINE void replay_type_new_log(Context *c, uint32_t idx)
{
    c->dr->ops.push_back(VCC_LITERAL(Drop, OpNew, idx, 0, c->types.ty[idx]));
}

VNOINLINE void replay_pragma_log(Context *c, int kind)
{
    Drrec *r = c->dr;

    if (!r->open)
        return;
    r->fail |= 1u << (kind == 1 ? FWeak : FPragma);
}

/* CC_REPLAY_TAG_WRITE_LOG: tag ti is written by the code being parsed */
VNOINLINE void replay_tag_write_log(Context *c, uint32_t ti)
{
    Drrec *r = c->dr;

    tk_set(r, ti, nullptr);
    if (r->open && ti < r->t0 && ti >= r->ntag_bi &&
        !r->world.contains(world_key(WTag, ti)))
        r->fail |=
            1u << cc::
                FUnhooked; /* (an older tag the reads did not reach: the entry would miss the write) */
}

/* ---------------- opening and closing ---------------- */

/* the state that is there now */
template <typename T>
static void state_copy(common::vector<T> *to, const T *from, uint32_t n)
{
    to->resize_for_overwrite(n);
    if (n)
        memcpy(static_cast<void *>(to->data()), from, n * sizeof(T));
}

static void rec_stop(Context *c)
{
    Drrec *r = c->dr;

    c->ptr_lo = 1;
    c->dr_on = 0;
    r->open = false;
    r->chk = nullptr;
}

static void rec_open(Context *c, uint64_t b, const void *he, uint32_t base,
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
    r->lzf0 = c->nlzf, r->lzt0 = c->nlzt, r->lzs0 = c->nlzs,
    r->pw0 = c->pweak.size();
    r->ma0 = c->may_alias_count;
    r->npack0 = c->npack, r->errors0 = c->errors, r->ndiag0 = c->ndiag,
    r->pperr0 = pp::error_count(c->p);
    memcpy(r->cplx0, c->cplx, sizeof(r->cplx0));
    r->fail = 0;
    r->names.clear();
    r->rds.clear();
    r->world.clear();
    r->ws.clear();
    r->wt.clear();
    r->wy.clear();
    r->wa.clear();
    r->wst.clear();
    r->wl.clear();
    r->wf.clear();
    r->wp.clear();
    r->wb.clear();
    r->wv.clear();
    r->work.clear();
    r->ops.clear();
    r->opar.clear();
    if (dr_check) {
        state_copy(&r->ssym, c->syms, c->nsym);
        state_copy(&r->stag, c->types.tags, c->types.ntag);
        state_copy(&r->sty, c->types.ty, c->types.nty);
        state_copy(&r->sattr, c->attr, c->nattr);
    }
    r->types.clear();
    r->function_types.clear();
    c->ptr_lo = c->types.nty;
    c->dr_on = 1;
    count(SOpen, 0);
}

/* ---------------- translation (A's indices to CC_COMPLEX_BINARY's) ---------------- */

struct Trx {
    Context *c; /* CC_COMPLEX_BINARY (check: A) */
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
    const auto &positions = e->positions[static_cast<size_t>(k)];
    auto at = positions.find(a);

    if (at == positions.end())
        return -1;
    return at->second;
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
    b = tr_w(x, WTy, a, &ok);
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
    case KImm:
    case KParams:
    case KSelf:
        return v64;
    case KLoc:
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
    case KShadow:
    case KSym:
        if (!v)
            return 0;
        if (v >= e->s0 && v < e->s1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->ds);
        }
        b = tr_w(x, WSym, v, &ok);
        if (ok)
            return b;
        if (v < e->nsym_bi)
            return v;
        if (k == KSym)
            x->bad = true;
        return 0;
    case KTag:
        if (!v)
            return 0;
        if (v >= e->t0 && v < e->t1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dt);
        }
        b = tr_w(x, WTag, v, &ok);
        if (ok)
            return b;
        if (v < e->ntag_bi)
            return v;
        x->bad = true;
        return 0;
    case KType:
        return ast_qualified_type(tr_ty(x, ast_type_index(v)),
                                  ast_type_qualifiers(v));
    case KTidx:
        return tr_ty(x, v);
    case KNode:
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
    case KList:
        if (v >= e->l0 && v <= e->l1) /* (as rel_one) */
        {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dl);
        }
        if (!v)
            return 0;
        b = tr_w(x, WList, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    case KList1: {
        if (v) {
            return tr(x, KList, v - 1) + 1;
        }
        return 0;
    }
    case KListo: {
        if (v >= e->l0 && v <= e->l1 && !x->check) {
            return static_cast<uint32_t>(v + x->dl);
        }
        return v;
    }
    case KIpool:
        if (v >= e->i0 && v < e->i1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->di);
        }
        x->bad = true;
        return 0;
    case KFpool:
        if (v >= e->f0 && v < e->f1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->df);
        }
        x->bad = true;
        return 0;
    case KStr:
        if (!v)
            return 0;
        if (v >= e->r0 && v < e->r1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dr);
        }
        b = tr_w(x, WStr, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    case KStr1: {
        if (v) {
            return tr(x, KStr, v - 1) + 1;
        }
        return 0;
    }
    case KAttr:
        if (!v)
            return 0;
        if (v >= e->a0 && v < e->a1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->da);
        }
        b = tr_w(x, WAttr, v, &ok);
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
        if (entry.kind == KImm)
            continue;
        if (entry.kind == KSelf) {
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
    for (int i = 0; i < FnCount; i++)
        if (fail & (1u << i)) {
            ADD(st_fail[i], 1);
            ADD(st_failtok[i], tok);
            return; /* (the first reason) */
        }
}

static uint64_t opt_sig(const Options *o)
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
                   static_cast<uint64_t>(!!o->ms_bitfields) << 31 |
                   static_cast<uint64_t>(!!o->ms_extensions) << 32 |
                   static_cast<uint64_t>(o->vector_conversions) << 33;
    for (auto disabled_builtin : o->disabled_builtins)
        sig = common::hash_combine(sig, disabled_builtin);
    if (pp::target_is_x86_64(o->target)) {
        auto sets = std::to_array<const X86Features *>(
            {&o->x86_features, &o->x86_disabled, &o->x86_raw,
             &o->x86_override_on, &o->x86_override_off});
        sig = common::hash_combine(sig,
                                   static_cast<uint64_t>(o->x86_features_set));
        for (auto &set : sets)
            for (unsigned long bit : set->bits)
                sig = common::hash_combine(sig, bit);
    }
    return sig;
}

/* copy n bytes of the A heap at p into the entry heap: its offset + 1; 0 if p is not the region's */
static uint32_t heap_piece(common::vector<char> *h, const Context *c,
                           size_t heap0, const void *p, size_t n, bool *bad)
{
    uint32_t at = 0;

    if (!p)
        return 0;
    if (static_cast<const char *>(p) < c->heap + heap0 ||
        static_cast<const char *>(p) + n > c->hp) {
        *bad = true;
        return 0;
    }
    at = (h->size() + 15) & ~15u;
    h->resize(at);
    if (n)
        memcpy(h->extend(n), p, n);
    return at + 1;
}

struct Relset {
    common::vector<Drrel> g;
    common::vector<uint32_t> d[RoDa + 1];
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
    case KImm:
    case KParams:
        return true;
    case KLoc: /* (rel_locs: every one in the region) */
        return !v || v - e->base < e->span;
    case KShadow:
    case KSym:
        if (!v)
            return true;
        if (v >= e->s0 && v < e->s1) {
            x.op = RoDs;
            break;
        }
        if ((p = wfind(e, WSym, v)) >= 0) {
            x.op = RoW, x.wk = WSym, x.arg = static_cast<uint32_t>(p);
            break;
        }
        if (v < e->nsym_bi)
            return true;
        if (k == KSym)
            return false;
        x.op = RoZero;
        break;
    case KTag:
        if (!v)
            return true;
        if (v >= e->t0 && v < e->t1) {
            x.op = RoDt;
            break;
        }
        if ((p = wfind(e, WTag, v)) >= 0) {
            x.op = RoW, x.wk = WTag, x.arg = static_cast<uint32_t>(p);
            break;
        }
        return v < e->ntag_bi;
    case KType:
    case KTidx: {
        if (k == KType) {
            ix = ast_type_index(v);
        } else {
            ix = v;
        }
    }
        if (ix < e->nty_bi)
            return true;
        if (ix >= e->y0 && ix < e->y1) {
            x.op = k == KType ? RoTyown : RoTiown, x.arg = ix - e->y0;
            break;
        }
        if ((p = wfind(e, WTy, ix)) < 0)
            return false;
        x.op = k == KType ? RoTyw : RoTiw, x.arg = static_cast<uint32_t>(p);
        break;
    case KNode:
        if (!v)
            return true;
        if (v < e->n0 || v >= e->n1)
            return false;
        x.op = RoDn;
        break;
    case KList:
    case KList1:
    case KListo:
        if (k == KList1) {
            if (!v)
                return true;
            v--;
        }
        if (v >= e->l0 &&
            v <=
                e->l1) { /* (l1: an empty list at the end, e.g. f(void)'s parameters) */
            x.op = RoDl;
            break;
        }
        if (!v || k == KListo)
            return true;
        if ((p = wfind(e, WList, v)) < 0)
            return false;
        x.op = k == KList1 ? RoW1 : RoW, x.wk = WList,
        x.arg = static_cast<uint32_t>(p);
        break;
    case KIpool:
    case KFpool:
        if (k == KIpool ? v < e->i0 || v >= e->i1 : v < e->f0 || v >= e->f1)
            return false;
        if (k == KIpool) {
            x.op = RoDi;
        } else {
            x.op = RoDf;
        }
        break;
    case KStr:
    case KStr1:
        if (!v)
            return true;
        if (k == KStr1 && !--v)
            return true;
        if (v >= e->r0 && v < e->r1) {
            x.op = RoDr;
            break;
        }
        if ((p = wfind(e, WStr, v)) < 0)
            return false;
        x.op = k == KStr1 ? RoW1 : RoW, x.wk = WStr,
        x.arg = static_cast<uint32_t>(p);
        break;
    case KAttr:
        if (!v)
            return true;
        if (v >= e->a0 && v < e->a1) {
            x.op = RoDa;
            break;
        }
        if ((p = wfind(e, WAttr, v)) < 0)
            return false;
        x.op = RoW, x.wk = WAttr, x.arg = static_cast<uint32_t>(p);
        break;
    default:
        return false;
    }
    if (x.op <= RoDa && x.size == 4)
        rl->d[x.op].push_back(x.off);
    else
        rl->g.push_back(x);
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
    Relset rl[RaN];
    Fd f[24], sf[2] = {FD(diag::Span, b, KLoc), FD(diag::Span, e, KLoc)};
    int n = 0;
    bool ok = true;

#define R1(AST_TYPE, rec, fl, k)                                               \
    (ok &=                                                                     \
     rel_one(e, rs, off, FD(AST_TYPE, fl, k), rd(rec, FD(AST_TYPE, fl, k))))
    for (uint32_t i = 0; i < e->s1 - e->s0; i++) {
        const Sym *y = &e->syms[i];
        uint32_t off = i * static_cast<uint32_t>(sizeof(Sym));
        Relset *rs = &rl[RaSym];

#define X(fl, k)                                                               \
    if (offsetof(cc::Sym, fl) != offsetof(cc::Sym, val) ||                     \
        y->kind == cc::CcSymbolNamespaceTag)                                   \
        R1(cc::Sym, y, fl, k);
        SYM_REFS(X)
#undef X
    }
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        n = tag_fd(&e->tags[i], f);
        ok &= rel_rec(e, &rl[RaTag], i * static_cast<uint32_t>(sizeof(Tag)),
                      &e->tags[i], common::vspan(f, n));
    }
    for (uint32_t i = 0; i < e->n1 - e->n0; i++) {
        const Node *y = &e->nodes[i];
        uint32_t off = i * static_cast<uint32_t>(sizeof(Node));
        Relset *rs = &rl[RaNode];
        uint8_t k[3];

        node_kinds(y, k); /* (node_fd: op..aux a value) */
        R1(Node, y, ty, KType);
        R1(Node, y, loc, KLoc);
        ok &= rel_one(e, rs, off, FD(Node, a, k[0]), y->a);
        ok &= rel_one(e, rs, off, FD(Node, b, k[1]), y->b);
        ok &= rel_one(e, rs, off, FD(Node, c, k[2]), y->c);
        ok &= rel_rec(e, &rl[RaSpan],
                      i * static_cast<uint32_t>(sizeof(diag::Span)),
                      &e->spans[i], sf);
    }
    for (uint32_t i = 0; i < e->l1 - e->l0; i++)
        if (e->lk[i] != KImm && e->lk[i] != LK_DEAD)
            ok &= rel_one(e, &rl[RaList], i * 4,
                          VCC_LITERAL(Fd, 0, 4, e->lk[i]), e->lists[i]);
    n = attr_fd(f);
    for (uint32_t i = 0; i < e->a1 - e->a0; i++)
        ok &= rel_rec(e, &rl[RaAttr], i * static_cast<uint32_t>(sizeof(Attrs)),
                      &e->attr[i], common::vspan(f, n));
    for (uint32_t i = 0; i < e->nfpc; i += 2)
        for (uint32_t k = 0; k + 1 < e->fpc[i + 1]; k++) {
            uint32_t off = e->fpc[i] + k * static_cast<uint32_t>(sizeof(Field));
            const auto *y = heap_object<Field>(h + off);
            Relset *rs = &rl[RaHeap];

#define X(fl, kk) R1(cc::Field, y, fl, kk);
            FIELD_REFS(X)
#undef X
        }
#undef R1
    for (int a = 0; a < RaN; a++) {
        uint32_t t = 0;

        e->rel[static_cast<size_t>(a)] = rl[a].g.data(),
        e->nrel[a] = rl[a].g.size();
        for (int k = 0; k <= RoDa; k++)
            e->dn[static_cast<size_t>(a)][k] = t, t += rl[a].d[k].size();
        e->dn[a][RoDa + 1] = t;
        e->dof[a] = static_cast<uint32_t *>(
            common::HeapAllocator::allocate((t + 1) * sizeof(uint32_t)));
        for (int k = 0; k <= RoDa; k++) {
            if (!rl[a].d[k].empty())
                memcpy(e->dof[static_cast<size_t>(a)] + e->dn[a][k],
                       rl[a].d[k].data(), rl[a].d[k].size() * sizeof(uint32_t));
            rl[a].d[k].release();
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

        for (int k = 0; k < RaN; k++)
            b += e->nrel[k] * sizeof(Drrel) + e->dn[k][RoDa + 1] * 4;
        ADD(dr_mem, b);
        ADD(st_bytes, b);
        if (!ok)
            ADD(st_fail[FUnmapped], 1);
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
static void rel_apply(const Trx *x, void *records, int a)
{
    char *base = static_cast<char *>(records);
    const struct Drrec *r = x->r;
    std::array<const int64_t, 8> d = {x->ds, x->dt, x->dn, x->dl,
                                      x->di, x->df, x->dr, x->da};
    const Drrel *rl = x->e->rel[a];
    uint32_t n = x->e->nrel[static_cast<size_t>(a)];
    const uint32_t *dof = x->e->dof[a], *dn = x->e->dn[a];

    for (int k = 0; k <= RoDa; k++) {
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
        case RoZero:
            v = 0;
            break;
        case RoW:
            v = r->slot[q->wk][q->arg] - 1;
            break;
        case RoW1:
            v = r->slot[q->wk][q->arg];
            break;
        case RoTyown:
            v = ast_qualified_type(
                r->tymap[q->arg],
                ast_type_qualifiers(static_cast<uint32_t>(v)));
            break;
        case RoTyw:
            v = ast_qualified_type(
                r->slot[WTy][q->arg] - 1,
                ast_type_qualifiers(static_cast<uint32_t>(v)));
            break;
        case RoTiown:
            v = r->tymap[q->arg];
            break;
        case RoTiw:
            v = r->slot[WTy][q->arg] - 1;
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

static void drcheck(Context *c);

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
    return static_cast<uint64_t>(r->ws.size()) + r->wt.size() + r->wy.size() +
           r->wa.size() + r->wst.size() + r->wl.size();
}

/*
 * A lazy body the region kept, in CC_COMPLEX_BINARY: its tokens are in the header cache entry
 * z.e, which is immutable and the same in every TU replaying the region, so
 * only its indices and locations move.
 */
static LazyFunction lz_tr(const Drent *e, const LazyFunction *a, int64_t ds,
                          int64_t dl, uint32_t lb, uint32_t nlzt)
{
    LazyFunction b = *a;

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
static bool lz_ok(const Drent *e, const LazyFunction *a)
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

static bool lz_eq(const LazyFunction *a, const LazyFunction *b)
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
static uint32_t own_fail(Context *c, Drrec *r, bool all)
{
    uint32_t fail = 0;

    if (all && (c->errors != r->errors0 || c->ndiag != r->ndiag0 ||
                pp::error_count(c->p) != r->pperr0))
        fail |= 1u << FDiag;
    if (c->npack != r->npack0)
        fail |= 1u << FPragma;
    if (c->nlzt != r->lzt0 || c->nlzs != r->lzs0)
        fail |=
            1u << FLazy; /* (a body kept as tokens of its own: not replayed) */
    for (uint32_t i = all ? r->lzf0 : r->lzseen; i < c->nlzf;
         i++) /* (early: only the new ones) */
        if (!c->lzf[i].hc || c->lzf[i].done)
            fail |= 1u << FLazy;
    r->lzseen = c->nlzf;
    if (c->nlabel != r->lb0)
        fail |= 1u << FLabel;
    if (c->nasm != r->as0 || c->ntlasm != r->tla0)
        fail |= 1u << FAsm;
    if (all && memcmp(r->cplx0, c->cplx, sizeof(r->cplx0)))
        fail |= 1u << FCplx;
    if (c->pweak.size() != r->pw0)
        fail |= 1u << FWeak;
    if (c->may_alias_count != r->ma0)
        fail |= 1u << FPragma; /* (may_alias: codegen reads the count) */
    return fail;
}

/* a recording that cannot publish any more (see own_fail): stopped at once, not at the region's end */
static void rec_doomed(Context *c, uint32_t fail)
{
    Drrec *r = c->dr;
    uint64_t tok = pp::token_count(c->p) - 1 - r->b;

    rec_stop(c);
    count(SNopub, tok);
    fail_count(fail, tok);
    never_note(r->he, r->ctr, r->pack, opt_sig(c->o),
               fail & (F_OWN | 1u << FGain) ? NEVER_AFTER : 1);
}

static void rec_close(Context *c, uint64_t endpos)
{
    Drrec *r = c->dr;
    uint64_t tok = endpos - r->b;
    uint32_t fail = r->fail;
    Drent *e = nullptr;
    Trx x{};
    Fd f[24];
    int n = 0;
    common::vector<char> hp;
    size_t heap0 = r->heap0;
    common::vector<uint32_t> fpc;
    common::vector<Xrec> xs, xt, xa, xy;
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
                         (c->nnode - r->n0) + r->ops.size())) {
            fail |= 1u << FGain;
            goto nopub;
        }
    }

    /* writes to W (and, with VCC_DRCHECK, to anything else older) */
    for (uint32_t i = 0; i < r->ws.size(); i++) {
        const Sym *a = &r->ws[i].s, *b = &c->syms[r->ws[i].a];
        Xrec w = {.w = i, .mask = 0, .u = {.s = *b}};

        if (!memcmp(a, b, sizeof(Sym)))
            continue;
        n = sym_fd(a, f);
        for (int k = 0; k < n; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (w.mask)
            xs.push_back(w);
    }
    for (uint32_t i = 0; i < r->wt.size(); i++) {
        const Wtag *a = &r->wt[i];
        const Tag *b = &c->types.tags[a->a];
        Xrec w = {.w = i, .mask = 0, .u = {.t = *b}};

        n = tag_fd(&a->t, f);
        for (int k = 0; k < n; k++)
            if (rd(&a->t, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (a->t.f != b->f)
            w.mask |= XF_F;
        else if (b->f && a->t.nfield &&
                 memcmp(r->wf.data() + a->fo, b->f,
                        a->t.nfield * sizeof(Field)))
            fail |= 1u << FTywrite;
        if (w.mask)
            xt.push_back(w);
    }
    for (uint32_t i = 0; i < r->wy.size(); i++) {
        const Ctype *a = &r->wy[i].t, *b = &c->types.ty[r->wy[i].a];
        Xrec w = {.w = i, .mask = 0, .u = {.y = *b}};

        if (!memcmp(a, b, sizeof(Ctype)))
            continue;
        if (r->wy[i].intern || !is_tagkind(a->kind) ||
            (a->flags & (AstTypeFlagAligned | AstTypeFlagAtomic))) {
            fail |=
                1u << FTywrite; /* (an interned type: its hash would change) */
            continue;
        }
        n = ty_fd(a, f);
        for (int k = 0; k < n; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        xy.push_back(w);
    }
    for (uint32_t i = 0; i < r->wa.size(); i++) {
        const Attrs *a = &r->wa[i].r, *b = &c->attr[r->wa[i].a];
        Xrec w = {.w = i, .mask = 0, .u = {.r = *b}};

        n = attr_fd(f);
        for (int k = 0; k < n; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (w.mask)
            xa.push_back(w);
    }
    for (const auto &item : r->wl)
        if (memcmp(r->wv.data() + item.vo, &c->lists[item.a],
                   item.n * sizeof(uint32_t)))
            fail |= 1u << FListwrite;
    if (dr_check) {
        for (uint32_t i = 1; i < r->s0; i++)
            if (memcmp(&r->ssym[i], &c->syms[i], sizeof(Sym)) &&
                !r->world.contains(world_key(WSym, i)))
                fail |= 1u << FUnhooked;
        for (uint32_t i = 1; i < r->t0; i++)
            if (memcmp(&r->stag[i], &c->types.tags[i], sizeof(Tag)) &&
                !r->world.contains(world_key(WTag, i)))
                fail |= 1u << FUnhooked;
        for (uint32_t i = 0; i < r->y0; i++)
            if (memcmp(&r->sty[i], &c->types.ty[i], sizeof(Ctype)) &&
                !r->world.contains(world_key(WTy, i)))
                fail |= 1u << FUnhooked;
        for (uint32_t i = 1; i < r->a0; i++)
            if (memcmp(&r->sattr[i], &c->attr[i], sizeof(Attrs)) &&
                !r->world.contains(world_key(WAttr, i)))
                fail |= 1u << FUnhooked;
    }
    for (uint32_t i = r->tl0; i < c->ntoplevel; i++)
        if (c->toplevel[i] < r->s0)
            fail |= 1u << FExtbind;
    if (fail)
        goto nopub;

    /* the entry */
    e = static_cast<Drent *>(
        common::HeapAllocator::allocate_zeroed(sizeof(Drent)));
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
    e->prevloc = c->previous.loc, e->prevflags = c->previous.flags;
    e->rd = static_cast<Drread *>(
        xdup(r->rds.data(), r->rds.size() * sizeof(Drread))),
    e->nrd = r->rds.size();
    {
        uint32_t nw[WnCount] = {r->ws.size(), r->wt.size(),  r->wy.size(),
                                r->wa.size(), r->wst.size(), r->wl.size()};

        for (int k = 0; k < WnCount; k++) {
            auto &positions = e->positions[static_cast<size_t>(k)];

            e->nw[k] = nw[k];
            positions.reserve(nw[k]);
            for (uint32_t i = 0; i < nw[k]; i++) {
                uint32_t a = k == WSym    ? r->ws[i].a
                             : k == WTag  ? r->wt[i].a
                             : k == WTy   ? r->wy[i].a
                             : k == WAttr ? r->wa[i].a
                             : k == WStr  ? r->wst[i].a
                                          : r->wl[i].a;

                positions.try_emplace(a, i);
            }
        }
    }
    /* the W tags' values (tag_known): the tag, its fields, its enumerators, as A had them before the region */
    {
        common::vector<char> cb;

        for (uint32_t i = 0; i < r->wt.size(); i++) {
            Wtag *w = &r->wt[i];
            bool ok = true;

            if (w->a < r->tk.size() && r->tk[w->a]) {
                w->k =
                    r->tk
                        [w->a]; /* (known, and not written since: also before the region) */
                continue;
            }
            cb.clear();
#define PUTM(rec, m, nw)                                                       \
    do {                                                                       \
        for (size_t q_ = 0; q_ < (nw); q_++) {                                 \
            uint64_t v_ = 0;                                                   \
            size_t k_ =                                                        \
                q_ * 8 + 8 <= sizeof(*(rec)) ? 8 : sizeof(*(rec)) - q_ * 8;    \
            memcpy(&v_, (const char *)(rec) + q_ * 8, k_);                     \
            v_ &= (m)[q_];                                                     \
            memcpy(cb.extend(8), &v_, 8);                                      \
        }                                                                      \
    } while (0)
#define PUTR(rec, fdx)                                                         \
    do {                                                                       \
        Fd f_ = (fdx);                                                         \
        uint64_t v_ = rd((rec), f_);                                           \
        if (f_.kind == cc::KType || f_.kind == cc::KTidx) {                    \
            uint32_t ix_ = f_.kind == cc::KType                                \
                               ? cc::ast_type_index(static_cast<uint32_t>(v_)) \
                               : (uint32_t)v_;                                 \
            if (ix_ >= r->nty_bi)                                              \
                v_ = f_.kind == cc::KType                                      \
                         ? static_cast<uint64_t>(cc::ast_type_qualifiers(      \
                               static_cast<uint32_t>(v_))) |                   \
                               1ull << 40                                      \
                         : 1ull << 40;                                         \
        } else {                                                               \
            v_ = v_ ? 1ull << 41 : 0;                                          \
        }                                                                      \
        memcpy(cb.extend(8), &v_, 8);                                          \
    } while (0)
#define CC_EXPRESSION_OPERAND_NAME_APPEND(rec, fds, nf)                        \
    do {                                                                       \
        for (int q_ = 0; q_ < (nf); q_++) {                                    \
            uint64_t v_ = rd((rec), (fds)[q_]);                                \
            int k_ = (fds)[q_].kind;                                           \
            if (k_ == cc::KLoc || k_ == cc::KShadow)                           \
                continue;                                                      \
            if (k_ == cc::KType || k_ == cc::KTidx) {                          \
                uint32_t ix_ =                                                 \
                    k_ == cc::KType                                            \
                        ? cc::ast_type_index(static_cast<uint32_t>(v_))        \
                        : (uint32_t)v_;                                        \
                if (ix_ >= r->nty_bi)                                          \
                    v_ = k_ == cc::KType                                       \
                             ? static_cast<uint64_t>(cc::ast_type_qualifiers(  \
                                   static_cast<uint32_t>(v_))) |               \
                                   1ull << 40                                  \
                             : 1ull << 40;                                     \
            } else if (k_ != cc::KImm) {                                       \
                v_ = v_ ? 1ull << 41 : 0;                                      \
            }                                                                  \
            memcpy(cb.extend(8), &v_, 8);                                      \
        }                                                                      \
    } while (0)
            n = tag_fd(&w->t, f);
            CC_EXPRESSION_OPERAND_NAME_APPEND(&w->t, f, n);
            for (uint32_t j = 0; j < w->t.nfield && w->t.f; j++) {
                const Field *y = &r->wf[w->fo + j];

                PUTM(y, vm_field, FIELD_W);
                PUTR(y, FD(Field, ty, KType));
            }
            if (w->t.nenum) {
                uint32_t lp = world_position(r, WList, w->t.enums);

                if (lp == UINT32_MAX)
                    ok = false;
                for (uint32_t j = 0; ok && j < r->wl[lp].n; j++) {
                    uint32_t sp =
                        world_position(r, WSym, r->wv[r->wl[lp].vo + j]);

                    if (sp == UINT32_MAX) {
                        ok = false;
                        break;
                    }
                    {
                        const Sym *y = &r->ws[sp].s;

                        if (y->kind != AstSymbolEnumerator || y->attrs ||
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
                w->k = tc_intern(cb.data(), cb.size());
            } else {
                w->k = nullptr;
            }
            if (w->k) { /* (A's tag has these values now too unless the region wrote it) */
                bool wrote = false;

                for (uint32_t j = 0; j < xt.size() && !wrote; j++)
                    wrote = xt[j].w == i;
                if (!wrote)
                    tk_set(r, w->a, w->k);
            }
        }
        cb.release();
    }
    e->ws =
        static_cast<Wsym *>(xdup(r->ws.data(), r->ws.size() * sizeof(Wsym)));
    e->wt =
        static_cast<Wtag *>(xdup(r->wt.data(), r->wt.size() * sizeof(Wtag)));
    e->wy = static_cast<Wty *>(xdup(r->wy.data(), r->wy.size() * sizeof(Wty)));
    e->wa =
        static_cast<Wattr *>(xdup(r->wa.data(), r->wa.size() * sizeof(Wattr)));
    e->wst =
        static_cast<Wstr *>(xdup(r->wst.data(), r->wst.size() * sizeof(Wstr)));
    e->wl =
        static_cast<Wlist *>(xdup(r->wl.data(), r->wl.size() * sizeof(Wlist)));
    e->wf =
        static_cast<Field *>(xdup(r->wf.data(), r->wf.size() * sizeof(Field)));
    e->wp = static_cast<AstQualifiedType *>(
        xdup(r->wp.data(), r->wp.size() * sizeof(AstQualifiedType)));
    e->wb = static_cast<char *>(xdup(r->wb.data(), r->wb.size()));
    e->wv = static_cast<uint32_t *>(
        xdup(r->wv.data(), r->wv.size() * sizeof(uint32_t)));
    e->wvp = static_cast<uint32_t *>(
        common::HeapAllocator::allocate((r->wv.size() + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < r->wv.size(); i++)
        e->wvp[i] = r->wv[i] ? world_position(r, WSym, r->wv[i]) : UINT32_MAX;
    e->ops =
        static_cast<Drop *>(xdup(r->ops.data(), r->ops.size() * sizeof(Drop))),
    e->nops = r->ops.size();
    e->opar = static_cast<AstQualifiedType *>(
        xdup(r->opar.data(), r->opar.size() * sizeof(AstQualifiedType)));
    e->fin = static_cast<Ctype *>(
        common::HeapAllocator::allocate((r->ops.size() + 1) * sizeof(Ctype)));
    x = VCC_LITERAL(Trx, c, e, r, true, false, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);

    /* the type log: every own type made by one op, content mappable */
    for (uint32_t i = 0; i < e->nops; i++) {
        Drop *o = &e->ops[i];
        const Ctype *now = &c->types.ty[o->a];

        e->fin[i] = *now;
        if (o->a >= e->y0)
            ownty++;
        if (o->op == OpNew) {
            if (o->a < e->y0 || now->kind == AstTypeFunction)
                fail |= 1u << FOps;
            n = ty_fd(now, f);
            tr_rec(&x, &e->fin[i], common::vspan(f, n), o->a);
        } else if (o->op == OpFunc) {
            tr(&x, KType, o->t.base);
            for (uint32_t k = 0; k < o->t.n; k++)
                tr(&x, KType, e->opar[o->po + k]);
            if (o->a >= e->y0 &&
                (now->kind != AstTypeFunction || now->flags != o->t.flags ||
                 now->base != o->t.base || now->n != o->t.n || now->size != 1 ||
                 now->align != 4))
                fail |= 1u << FTymut;
        } else {
            Ctype t = o->t;

            if (t.kind == AstTypeFunction)
                fail |= 1u << FOps;
            n = ty_fd(&t, f);
            tr_rec(&x, &t, common::vspan(f, n), o->a);
            if (o->a >= e->y0) {
                Ctype a = o->t, b = *now;

                if (!(a.flags & AstTypeFlagAligned))
                    a.canon = b.canon = 0;
                if (memcmp(&a, &b, sizeof(Ctype)))
                    fail |= 1u << FTymut;
            }
        }
    }
    if (ownty != e->y1 - e->y0)
        fail |= 1u << FOps;

    /* own records */
    /* (rel_build checks that their references map) */
    e->syms = static_cast<Sym *>(
        xdup(&c->syms[e->s0], (e->s1 - e->s0) * sizeof(Sym)));
    e->tags = static_cast<Tag *>(
        xdup(&c->types.tags[e->t0], (e->t1 - e->t0) * sizeof(Tag)));
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        Tag *t = &e->tags[i];

        if (t->f) {
            uint32_t at = heap_piece(&hp, c, heap0, t->f,
                                     (t->nfield + 1) * sizeof(Field), &x.bad);

            fpc.push_back(at - 1);
            fpc.push_back(t->nfield + 1);
            t->f = heap_offset_pointer<Field>(at);
        }
    }
    e->nodes = static_cast<Node *>(
        xdup(&c->nodes[e->n0], (e->n1 - e->n0) * sizeof(Node)));
    e->spans = static_cast<diag::Span *>(
        xdup(&c->span[e->n0], (e->n1 - e->n0) * sizeof(diag::Span)));
    e->parens = static_cast<NodeParentheses *>(
        xdup(&c->paren[e->n0], (e->n1 - e->n0) * sizeof(*c->paren)));
    e->lists = static_cast<uint32_t *>(
        xdup(&c->lists[e->l0], (e->l1 - e->l0) * sizeof(uint32_t)));
    e->lk = static_cast<uint8_t *>(
        common::HeapAllocator::allocate_zeroed(e->l1 - e->l0 + 1));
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
        Node *d = &e->nodes[i];
        diag::Span *s = &e->spans[i];

        switch (d->op) {
        case AstNodeCall:
        case AstNodeBuiltin:
            MARK(d->b, d->c, KNode, false);
            break;
        case AstNodeBlock:
            MARK(d->b, d->c, KNode, false);
            if (d->aux)
                MARK(d->a, d->aux, KSym, false);
            break;
        case AstNodeBitintNumber:
            MARK(d->a, d->b, LK_IMM, false);
            break;
        case AstNodeInitializer:
            if (d->aux == 1)
                MARK(d->b, d->c * 3, j_ % 3 == 2 ? KNode : LK_IMM, false);
            else
                MARK(d->b, d->c, KNode, false);
            break;
        case AstNodeFor:
            MARK(d->c, 2, KNode, false);
            break;
        }
        (void)s;
    }
    for (uint32_t i = 0; i < e->s1 - e->s0; i++) {
        const Sym *s = &c->syms[e->s0 + i];

        if (s->psyms) {
            const Ctype *t = &c->types.ty[ast_type_index(s->ty)];

            if (t->kind != AstTypeFunction)
                x.bad = true;
            else
                MARK(s->psyms - 1, t->n, KSym, true);
        }
    }
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        const Tag *t = &c->types.tags[e->t0 + i];

        if (t->nenum)
            MARK(t->enums, t->nenum, KSym, true);
    }
    for (uint32_t i = r->lzf0; i < c->nlzf;
         i++) /* (the lazy bodies' parameters) */
        if (c->lzf[i].npsyms)
            MARK(c->lzf[i].psyms, c->lzf[i].npsyms, KSym, false);
    for (auto &i : r->wt) /* (written ext tags: their new enum lists) */
        if (c->types.tags[i.a].nenum)
            MARK(c->types.tags[i.a].enums, c->types.tags[i.a].nenum, KSym,
                 true);
    for (const auto &item : r->ws) {
        const Sym *s = &c->syms[item.a];

        if (s->psyms && s->psyms - 1 >= e->l0) {
            const Ctype *t = &c->types.ty[ast_type_index(s->ty)];

            if (t->kind != AstTypeFunction)
                x.bad = true;
            else
                MARK(s->psyms - 1, t->n, KSym, true);
        }
    }
#undef MARK
    for (uint32_t i = 0; i < e->l1 - e->l0; i++) {
        if (e->lk[i] == LK_IMM)
            e->lk[i] = KImm;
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

        s->s = heap_offset_pointer<const char>((heap_piece(
            &hp, c, heap0, s->s, static_cast<size_t>(s->n) * s->esz, &x.bad)));
    }
    e->attr = static_cast<Attrs *>(
        xdup(&c->attr[e->a0], (e->a1 - e->a0) * sizeof(Attrs)));

    /* writes: the changed fields must map */
    for (auto &item : xs) {
        n = sym_fd(&item.u.s, f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x,
                   f[k].kind == KShadow ? static_cast<uint32_t>(KBad)
                                        : f[k].kind,
                   rd(&item.u.s, f[k]));
    }
    for (auto &item : xt) {
        Tag *t = &item.u.t;

        n = tag_fd(t, f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x, f[k].kind, rd(t, f[k]));
        if (item.mask & XF_F) {
            Fd g[8];
            int m = field_fd(g);
            uint32_t at = heap_piece(&hp, c, heap0, t->f,
                                     (t->nfield + 1) * sizeof(Field), &x.bad);

            for (uint32_t k = 0; k < t->nfield && t->f; k++) {
                Field q = t->f[k];

                tr_rec(&x, &q, common::vspan(g, m), 0);
            }
            if (at) {
                fpc.push_back(at - 1);
                fpc.push_back(t->nfield + 1);
            }
            t->f = heap_offset_pointer<Field>(at);
        }
    }
    for (auto &item : xy) {
        n = ty_fd(&item.u.y, f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x,
                   f[k].kind == KSelf ? static_cast<uint32_t>(KBad) : f[k].kind,
                   rd(&item.u.y, f[k]));
    }
    for (auto &item : xa) {
        n = attr_fd(f);
        for (int k = 0; k < n; k++)
            if (item.mask & (1u << k))
                tr(&x, f[k].kind, rd(&item.u.r, f[k]));
    }
    /* file-scope bindings: own syms only */
    {
        common::vector<uint32_t> bind;

        for (uint32_t i = c->nsstack; i-- > 0 && c->sstack[i] >= e->s0;)
            bind.push_back(c->sstack[i]);
        /* (the sstack's tail of own syms: everything bound at file scope by the region) */
        e->nbind = bind.size();
        e->bind = static_cast<uint32_t *>(common::HeapAllocator::allocate(
            (bind.size() + 1) * sizeof(uint32_t)));
        for (uint32_t i = 0; i < bind.size(); i++)
            e->bind[i] = bind[bind.size() - 1 - i];
        bind.release();
    }
    e->ntl = c->ntoplevel - r->tl0;
    e->tl = static_cast<uint32_t *>(
        xdup(&c->toplevel[r->tl0], e->ntl * sizeof(uint32_t)));
    e->nlz = c->nlzf - r->lzf0;
    e->lz = static_cast<LazyFunction *>(
        xdup(&c->lzf[r->lzf0], e->nlz * sizeof(LazyFunction)));
    for (uint32_t i = 0; i < e->nlz; i++)
        if (!lz_ok(e, &e->lz[i]))
            x.bad = true;
    tr(&x, KLoc, e->prevloc);
    e->heap = hp.data(), e->nheap = hp.size();
    e->fpc = fpc.data(), e->nfpc = fpc.size();
    if (dr_check) { /* (VCC_DRCHECK: the lists at publish, so that every recording checks they map) */
        if (!rel_build(e))
            x.bad = true;
        std::atomic_store_explicit(&e->rst, 2, std::memory_order_relaxed);
    }
    e->xs = xs.data(), e->nxs = xs.size(), e->xt = xt.data(),
    e->nxt = xt.size(), e->xa = xa.data(), e->nxa = xa.size(),
    e->xy = xy.data(), e->nxy = xy.size();
    xs = xt = xa = xy = {};
    if (x.bad)
        fail |= 1u << FUnmapped;
    e->bytes = sizeof(Drent) + e->nrd * sizeof(Drread) +
               r->ws.size() * sizeof(Wsym) + r->wt.size() * sizeof(Wtag) +
               r->wy.size() * sizeof(Wty) + r->wa.size() * sizeof(Wattr) +
               r->wst.size() * sizeof(Wstr) + r->wl.size() * sizeof(Wlist) +
               r->wf.size() * sizeof(Field) + r->wp.size() * 4 + r->wb.size() +
               r->wv.size() * 8 + e->nops * (sizeof(Drop) + sizeof(Ctype)) +
               r->opar.size() * 4 + (e->s1 - e->s0) * sizeof(Sym) +
               (e->t1 - e->t0) * sizeof(Tag) +
               (e->n1 - e->n0) * (sizeof(Node) + sizeof(diag::Span)) +
               (e->l1 - e->l0) * 5 + (e->i1 - e->i0) * 16 +
               (e->f1 - e->f0) * 8 + (e->r1 - e->r0) * sizeof(Cstr) +
               (e->a1 - e->a0) * sizeof(Attrs) + e->nheap + e->nfpc * 4 +
               e->nbind * 4 + e->ntl * 4 + e->nlz * sizeof(LazyFunction) +
               (e->nxs + e->nxt + e->nxa + e->nxy) * sizeof(Xrec);
    for (int k = 0; k < RaN; k++)
        e->bytes += e->nrel[k] * sizeof(Drrel) + e->dn[k][RoDa + 1] * 4;
    for (const auto &positions : e->positions)
        e->bytes += positions.bucket_count() * positions.slot_size();
    if (!fail) {
        uint64_t m = std::atomic_fetch_add_explicit(&dr_mem, e->bytes,
                                                    std::memory_order_relaxed);

        if (m + e->bytes >
            std::atomic_load_explicit(&dr_max, std::memory_order_relaxed))
            fail |= 1u << FBudget;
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
            fail |= 1u << FVariants;
        else {
            std::atomic_store_explicit(&e->next, head,
                                       std::memory_order_relaxed);
            while (!std::atomic_compare_exchange_weak_explicit(
                &dr_tab[h], &head, e, std::memory_order_release,
                std::memory_order_acquire))
                std::atomic_store_explicit(&e->next, head,
                                           std::memory_order_relaxed);
            count(SPub, tok);
            ADD(st_bytes, e->bytes);
            ADD(st_ents, 1);
            return;
        }
    }
    /* not published */
    common::HeapAllocator::release(e->rd);
    for (auto &positions : e->positions)
        positions.release();
    common::HeapAllocator::release(e->ws),
        common::HeapAllocator::release(e->wt),
        common::HeapAllocator::release(e->wy),
        common::HeapAllocator::release(e->wa),
        common::HeapAllocator::release(e->wst),
        common::HeapAllocator::release(e->wl),
        common::HeapAllocator::release(e->wf),
        common::HeapAllocator::release(e->wp);
    common::HeapAllocator::release(e->wb),
        common::HeapAllocator::release(e->wv),
        common::HeapAllocator::release(e->wvp),
        common::HeapAllocator::release(e->ops),
        common::HeapAllocator::release(e->opar),
        common::HeapAllocator::release(e->fin),
        common::HeapAllocator::release(e->syms),
        common::HeapAllocator::release(e->tags);
    common::HeapAllocator::release(e->nodes),
        common::HeapAllocator::release(e->spans),
        common::HeapAllocator::release(e->parens),
        common::HeapAllocator::release(e->lists),
        common::HeapAllocator::release(e->lk),
        common::HeapAllocator::release(e->ip),
        common::HeapAllocator::release(e->fp),
        common::HeapAllocator::release(e->strs);
    for (int k = 0; k < RaN; k++)
        common::HeapAllocator::release(e->rel[k]),
            common::HeapAllocator::release(e->dof[k]);
    common::HeapAllocator::release(e->attr),
        common::HeapAllocator::release(e->heap),
        common::HeapAllocator::release(e->fpc),
        common::HeapAllocator::release(e->bind),
        common::HeapAllocator::release(e->tl),
        common::HeapAllocator::release(e->lz),
        common::HeapAllocator::release(e->xs),
        common::HeapAllocator::release(e->xt),
        common::HeapAllocator::release(e->xa),
        common::HeapAllocator::release(e->xy);
    common::HeapAllocator::release(e);
    hp = {}, fpc = {};
nopub:
    hp.release(), fpc.release(), xs.release(), xt.release(), xa.release(),
        xy.release();
    count(SNopub, tok);
    fail_count(fail, tok);
    /* (what the region's own tokens do stops it every time: no second recording) */
    if (!(fail & (1u << FBudget | 1u << FVariants)))
        never_note(r->he, r->ctr, r->pack, opt_sig(c->o),
                   fail & (F_OWN | 1u << FGain) ? NEVER_AFTER : 1);
}

/* ---------------- replay: validation ---------------- */

struct Un {
    Context *c;
    const Drent *e;
    Drrec *r;
};

/* n entries at least, new ones 0; all of them 0 with zero */
static void ensure(common::vector<uint32_t> *a, uint32_t n, bool zero)
{
    if (n > a->size())
        a->resize(size_t{n} + n / 2 + 1024);
    if (zero)
        memset(a->data(), 0, static_cast<size_t>(n) * sizeof(uint32_t));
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
    if (k <= WTy) {
        uint32_t lim = 0;
        if (k == WSym) {
            lim = u->c->nsym;
        } else if (k == WTag) {
            lim = u->c->types.ntag;
        } else {
            lim = u->c->types.nty;
        }
        uint32_t *st = u->r->stamp[k].data(); /* (validate: sized) */

        if (b >= lim)
            return false;
        if (st[b] == u->r->gen)
            return false; /* (two A records for one of CC_COMPLEX_BINARY's) */
        st[b] = u->r->gen;
    }
    if (push && (k != WTy || !u->e->wy[p].intern))
        u->r->uw.push_back(static_cast<uint64_t>(k) << 32 |
                           static_cast<uint32_t>(p));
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

        if (k == KImm || k == KLoc || k == KShadow)
            continue;
        v = rd(a, entry);
        if (k == KType ? ast_type_index(static_cast<uint32_t>(v)) < u->e->nty_bi
            : k == KTidx ? v < u->e->nty_bi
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
    if (k == WSym) {
        lim = u->c->nsym;
    } else if (k == WTag) {
        lim = u->c->types.ntag;
    } else {
        lim = u->c->types.nty;
    }
    if (b >= lim)
        return false;
    st = u->r->stamp[k].data();
    if (st[b] == u->r->gen)
        return false;
    st[b] = u->r->gen;
    return true;
}

/* a W tag that CC_COMPLEX_BINARY's tag b was already found equal to (tk): pair the references of it, its fields and enumerators */
static bool tag_known(Un *u, const Wtag *w, uint32_t b, bool *ok)
{
    Drrec *r = u->r;
    const Tag *bt = &u->c->types.tags[b];
    const Drent *e = u->e;
    Fd f[24];
    int n = 0;
    bool found = false;

    if (!w->k || b >= r->tk.size() || r->tk[b] != w->k)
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
        AstQualifiedType a = e->wf[w->fo + i].ty;

        if (ast_type_index(a) >= e->nty_bi && !pair(u, KType, a, bt->f[i].ty))
            return true;
    }
    if (w->t.nenum) {
        int64_t q = wfind(e, WList, w->t.enums);
        const Wlist *l = nullptr;
        const uint32_t *bl = &u->c->lists[bt->enums];

        if (q < 0 || bt->enums + bt->nenum > u->c->nlist ||
            !pair_wp(u, WList, w->t.enums, bt->enums, &found, false))
            return true;
        l = &e->wl[q];
        for (uint32_t i = 0; i < l->n; i++) {
            uint32_t sp = e->wvp[l->vo + i];
            AstQualifiedType a = 0;

            if (sp == UINT32_MAX || !slot_set(u, WSym, sp, bl[i]))
                return true;
            a = e->ws[sp].s.ty; /* (the rest of an enumerator: values, or 0) */
            if (ast_type_index(a) >= e->nty_bi &&
                !pair(u, KType, a, u->c->syms[bl[i]].ty))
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
    case KImm:
        return a64 == b64;
    case KLoc:
    case KShadow:
    case KParams:
    case KSelf:
        return true;
    case KNode:
        return !a == !b;
    case KSym:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, WSym, a, b, &found))
            return false;
        return found || (a < e->nsym_bi && a == b);
    case KTag:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, WTag, a, b, &found))
            return false;
        return found || (a < e->ntag_bi && a == b);
    case KType:
        if (ast_type_qualifiers(a) != ast_type_qualifiers(b))
            return false;
        a = ast_type_index(a), b = ast_type_index(b);
        [[fallthrough]];
    case KTidx:
        if (a < e->nty_bi || b < e->nty_bi)
            return a == b;
        if (!pair_w(u, WTy, a, b, &found))
            return false;
        return found;
    case KAttr:
        if (!a || !b)
            return a == b;
        return pair_w(u, WAttr, a, b, &found) && found;
    case KStr1:
        if (!a || !b)
            return a == b;
        a--, b--;
        [[fallthrough]];
    case KStr:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, WStr, a, b, &found) || !found)
            return false;
        {
            const Wstr *w = &e->wst[wfind(e, WStr, a)];
            const Cstr *s = &u->c->strs[b];

            return w->s.n == s->n && w->s.esz == s->esz &&
                   w->s.kind == s->kind &&
                   !memcmp(e->wb + w->bo, s->s,
                           static_cast<size_t>(s->n) * s->esz);
        }
    case KList1:
        if (!a || !b)
            return a == b;
        a--, b--;
        [[fallthrough]];
    case KList:
        return pair_w(u, WList, a, b, &found) && found;
    default:
        return false;
    }
}

static Fd ty_refs[32][8];
static uint8_t nty_refs[32];

static int ty_vx(const Ctype *t)
{
    return (t->flags & AstTypeFlagVla ? 1 : 0) |
           (t->flags & AstTypeFlagAtomic ? 2 : 0) |
           (is_tagkind(t->kind) ? 4 : 0) |
           (t->kind == AstTypeFunction ? 8 : 0) |
           (t->flags & AstTypeFlagAligned ? 16 : 0);
}

static void vm_build(common::VspanRange<const Fd> f, uint64_t *m)
{
    for (const auto &entry : f)
        if (entry.kind == KImm)
            memset(static_cast<char *>(static_cast<void *>(m)) + entry.off,
                   0xff, entry.size);
}

static void vm_init()
{
    Fd f[24];
    int n = 0;
    Sym s = {.name = 0};

    for (int t = 0; t < 2; t++) {
        if (t) {
            s.kind = CcSymbolNamespaceTag;
        } else {
            s.kind = AstSymbolVariable;
        }
        n = sym_fd(&s, f);
        vm_build(common::vspan(f, n), vm_sym[t]);
    }
    n = field_fd(f);
    vm_build(common::vspan(f, n), vm_field);
    for (int v = 0; v < 32; v++) {
        Ctype y = {.kind = 0};

        if (v & 4) {
            y.kind = AstTypeStruct;
        } else if (v & 8) {
            y.kind = AstTypeFunction;
        } else {
            y.kind = AstTypeArray;
        }
        y.flags = (v & 1 ? AstTypeFlagVla : 0) |
                  (v & 2 ? AstTypeFlagAtomic : 0) |
                  (v & 16 ? AstTypeFlagAligned : 0);
        if ((v & 4) && (v & 8))
            continue;
        n = ty_fd(&y, f);
        vm_build(common::vspan(f, n), vm_ty[v]);
        for (const auto &entry : common::vspan(f, n))
            if (entry.kind != KImm && entry.kind != KLoc &&
                entry.kind != KShadow && entry.kind != KParams &&
                entry.kind != KSelf)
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

static bool un_sym(Un *u, const Sym *a, const Sym *b)
{
    if (!vm_eq(a, b, vm_sym[a->kind == CcSymbolNamespaceTag], SYM_W,
               sizeof(Sym)))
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

static bool un_field(Un *u, const Field *a, const Field *b)
{
    return vm_eq(a, b, vm_field, FIELD_W, sizeof(Field)) &&
           pair(u, KType, a->ty, b->ty);
}

static bool un_ty(Un *u, const Ctype *a, const Ctype *b)
{
    int v = ty_vx(a);

    if (!vm_eq(a, b, vm_ty[v], TY_W, sizeof(Ctype)))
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
    Context *c = u->c;
    uint32_t b = u->r->slot[k][p] - 1;
    Fd f[24];
    int n = 0;

    switch (k) {
    case WSym: {
        return un_sym(u, &e->ws[p].s, &c->syms[b]);
    }
    case WTag: {
        const Wtag *w = &e->wt[p];
        const Tag *bt = &c->types.tags[b];
        bool ok = false;

        if (tag_known(u, w, b, &ok))
            return ok;
        if (w->k)
            u->r->tdone.push_back(
                static_cast<uint64_t>(p) << 32 |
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
    case WTy: {
        const Wty *w = &e->wy[p];
        const Ctype *bt = &c->types.ty[b];

        if (!un_ty(u, &w->t, bt))
            return false;
        if (!(w->t.flags & AstTypeFlagAligned) &&
            (w->t.canon != w->a || bt->canon != b))
            return false;
        if (w->t.kind == AstTypeFunction)
            for (uint32_t i = 0; i < w->t.n; i++)
                if (!pair(u, KType, e->wp[w->po + i],
                          c->types.params[bt->aux + i]))
                    return false;
        return true;
    }
    case WAttr:
        n = attr_fd(f);
        return un_rec(u, &e->wa[p].r, &c->attr[b], common::vspan(f, n));
    case WList: {
        const Wlist *w = &e->wl[p];

        if (b + w->n > c->nlist)
            return false;
        for (uint32_t i = 0; i < w->n; i++)
            if (!pair(u, KSym, e->wv[w->vo + i], c->lists[b + i]))
                return false;
        return true;
    }
    }
    return true;
}

static bool validate(Context *c, const Drent *e)
{
    Drrec *r = c->dr;
    Un u = {.c = c, .e = e, .r = r};

    if (e->nsym_bi != r->nsym_bi || e->nty_bi != r->nty_bi ||
        e->ntag_bi != r->ntag_bi)
        return false;
    if (++r->gen == 0) {
        for (auto &k : r->stamp)
            k.assign(k.size(), 0);
        r->gen = 1;
    }
    for (int k = 0; k < WnCount; k++)
        ensure(&r->slot[k], e->nw[k] + 1, true);
    ensure(&r->stamp[WSym], c->nsym + 1, false);
    ensure(&r->stamp[WTag], c->types.ntag + 1, false);
    ensure(&r->stamp[WTy], c->types.nty + 1, false);
    r->uw.clear();
    r->tdone.clear();
    /* first the bindings themselves (bound or not, kind, flags): most variants that fail, fail here */
    for (const auto &entry : common::vspan(e->rd, e->nrd)) {
        const Drread *d = &entry;
        uint32_t **selected = nullptr;
        if (d->ns) {
            selected = c->tdir;
        } else {
            selected = c->odir;
        }
        uint32_t b = scope_get(selected, d->id);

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
        uint32_t b = scope_get(selected_2, d->id);

        if (!pair(&u, KSym, d->s, b))
            return false;
        while (!r->uw.empty()) {
            uint64_t x = r->uw.back();
            r->uw.pop_back();

            if (!unify_one(&u, static_cast<int>(x >> 32),
                           static_cast<uint32_t>(x)))
                return false;
        }
    }
    /* every member of W reached (types from interning: set by the log) */
    for (int k = 0; k < WnCount; k++)
        for (uint32_t i = 0; i < e->nw[k]; i++)
            if (!r->slot[k][i] && !(k == WTy && e->wy[i].intern))
                return false;
    for (uint32_t i = 0; i < r->tdone.size(); i++)
        tk_set(r, static_cast<uint32_t>(r->tdone[i]),
               e->wt[r->tdone[i] >> 32].k);
    return true;
}

/* ---------------- replay: apply ---------------- */

static void apply(Context *c, const Drent *e, uint32_t base_b)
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

    ensure(&r->tymap, e->y1 - e->y0 + 1, false);
    /* 1. the type log */
    for (const auto &entry : common::vspan(e->ops, e->nops)) {
        const Drop *o = &entry;
        uint32_t b = 0;

        if (o->op == OpNew) {
            b = type_new(c, o->t.kind);
        } else if (o->op == OpFunc) {
            r->tpar.resize_for_overwrite(o->t.n);
            for (uint32_t k = 0; k < o->t.n; k++)
                r->tpar[k] = static_cast<AstQualifiedType>(
                    tr(&x, KType, e->opar[o->po + k]));
            b = ast_type_index(type_function(
                c, static_cast<AstQualifiedType>(tr(&x, KType, o->t.base)),
                r->tpar.data(), o->t.n, o->t.flags | o->t.ext << 8));
        } else {
            Ctype t = o->t;

            n = ty_fd(&t, f);
            tr_rec(&x, &t, common::vspan(f, n), 0);
            b = type_intern(c, &t);
        }
        if (o->a >= e->y0) {
            r->tymap[o->a - e->y0] = b;
        } else if (o->a < e->nty_bi) {
            if (b != o->a) {
                VBUG("vcc: VCC_DR: type log gives another builtin type (bug)");
            }
        } else {
            int64_t p = wfind(e, WTy, o->a);
            uint32_t *s = &r->slot[WTy][p];

            if (*s && *s - 1 != b) {
                VBUG("vcc: VCC_DR: type log disagrees with W (bug)");
            }
            *s = b + 1;
        }
    }
    /* 2. own records */
    {
        uint32_t ns = e->s1 - e->s0;
        Sym *to = &c->syms[c->nsym];

        memcpy(to, e->syms, ns * sizeof(Sym));
        rel_apply(&x, to, RaSym);
        for (uint32_t i = 0; i < ns; i++) {
            REL_LOC(to[i].loc, lb);
            REL_LOC(to[i].plb, lb);
            REL_LOC(to[i].ple, lb);
        }
    }
    {
        uint32_t nt = e->t1 - e->t0;
        Tag *to = &c->types.tags[c->types.ntag];

        if (e->nheap) {
            x.heap_b = static_cast<char *>(heap_allocate(c, e->nheap + 16));
            x.heap_b += -heap_offset_value(x.heap_b) & 15;
            memcpy(x.heap_b, e->heap, e->nheap);
            rel_apply(&x, x.heap_b, RaHeap);
            for (uint32_t i = 0; i < e->nfpc; i += 2) {
                auto *ff = heap_object<Field>(x.heap_b + e->fpc[i]);

                for (uint32_t k = 0; k + 1 < e->fpc[i + 1]; k++)
                    REL_LOC(ff[k].loc, lb);
            }
        }
        memcpy(to, e->tags, nt * sizeof(Tag));
        rel_apply(&x, to, RaTag);
        for (uint32_t i = 0; i < nt; i++) {
            REL_LOC(to[i].loc, lb);
            if (to[i].f)
                to[i].f = heap_object<Field>(x.heap_b +
                                             (heap_offset_value(to[i].f) - 1));
        }
    }
    {
        uint32_t nn = e->n1 - e->n0;
        Node *to = &c->nodes[c->nnode];
        diag::Span *sp = &c->span[c->nnode];

        memcpy(to, e->nodes, nn * sizeof(Node));
        memcpy(sp, e->spans, nn * sizeof(diag::Span));
        memcpy(&c->paren[c->nnode], e->parens, nn * sizeof(*c->paren));
        rel_apply(&x, to, RaNode);
        for (uint32_t i = 0; i < nn; i++) {
            REL_LOC(to[i].loc, lb);
            REL_LOC(sp[i].b, lb);
            REL_LOC(sp[i].e, lb);
        }
    }
    {
        uint32_t nl = e->l1 - e->l0, *to = &c->lists[c->nlist];

        memcpy(to, e->lists, nl * sizeof(uint32_t));
        rel_apply(&x, to, RaList);
    }
    memcpy(&c->ipool[c->nipool], e->ip, (e->i1 - e->i0) * sizeof(I128));
    memcpy(&c->fpool[c->nfpool], e->fp, (e->f1 - e->f0) * sizeof(double));
    {
        uint32_t nr = e->r1 - e->r0;
        Cstr *to = &c->strs[c->nstr];

        memcpy(to, e->strs, nr * sizeof(Cstr));
        for (auto &entry : common::vspan(to, nr))
            if (entry.s)
                entry.s = x.heap_b + (heap_offset_value(entry.s) - 1);
    }
    {
        uint32_t na = e->a1 - e->a0;
        Attrs *to = &c->attr[c->nattr];

        memcpy(to, e->attr, na * sizeof(Attrs));
        rel_apply(&x, to, RaAttr);
    }
    /* 3. the final content of the region's records and enums (and its other cc_type_new types) */
    for (uint32_t i = 0; i < e->nops; i++)
        if (e->ops[i].op == OpNew) {
            uint32_t b = r->tymap[e->ops[i].a - e->y0];
            Ctype t = e->fin[i];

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
        Sym *b = &c->syms[r->slot[WSym][w->w] - 1];

        n = sym_fd(&w->u.s, f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.s, f[k])));
    }
    for (const auto &entry : common::vspan(e->xt, e->nxt)) {
        const Xrec *w = &entry;
        Tag *b = &c->types.tags[r->slot[WTag][w->w] - 1];

        tk_set(r, r->slot[WTag][w->w] - 1, nullptr);
        n = tag_fd(&w->u.t, f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.t, f[k])));
        if (w->mask & XF_F) {
            if (w->u.t.f) {
                b->f = heap_object<Field>(x.heap_b +
                                          (heap_offset_value(w->u.t.f) - 1));
            } else {
                b->f = nullptr;
            }
        }
    }
    for (const auto &entry : common::vspan(e->xy, e->nxy)) {
        const Xrec *w = &entry;
        Ctype *b = &c->types.ty[r->slot[WTy][w->w] - 1];

        n = ty_fd(&w->u.y, f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.y, f[k])));
    }
    for (const auto &entry : common::vspan(e->xa, e->nxa)) {
        const Xrec *w = &entry;
        Attrs *b = &c->attr[r->slot[WAttr][w->w] - 1];

        n = attr_fd(f);
        for (int k = 0; k < n; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.r, f[k])));
    }
    /* 5. file-scope bindings, toplevel, the last token */
    for (auto entry : common::vspan(e->bind, e->nbind))
        symbol_bind(c, static_cast<uint32_t>(entry + x.ds));
    for (auto entry : common::vspan(e->tl, e->ntl))
        c->toplevel[c->ntoplevel++] =
            static_cast<uint32_t>(tr(&x, KSym, entry));
    for (const auto &function : common::vspan(e->lz, e->nlz))
        c->lzf[c->nlzf++] = lz_tr(e, &function, x.ds, x.dl, lb, c->nlzt);
    if (e->nlz)
        lazy_body_replayed(common::vspan(e->lz, e->nlz));
    c->previous.loc = static_cast<uint32_t>(tr(&x, KLoc, e->prevloc));
    c->previous.flags = e->prevflags;
}

/* ---------------- VCC_DRCHECK: replay against parse ---------------- */

static std::atomic<uint64_t> st_chk, st_chkbad;

static void chk_report(Context *c, const char *what, uint32_t i, int field,
                       uint64_t want, uint64_t got)
{
    const char *nm = "?";
    uint32_t nl = 1, line = 0, col = 0;

    if (std::atomic_fetch_add(&st_chkbad, 1) > 100000)
        return;
    pp::location_describe(c->p, c->previous.loc, &nm, &nl, &line, &col);
    fprintf(stderr,
            "drcheck: %.*s:%u: %s %u field %d: replay %#llx, parse %#llx\n",
            static_cast<int>(nl), nm, line, what, i, field,
            static_cast<unsigned long long>(want),
            static_cast<unsigned long long>(got));
}

static bool chk_rec(Context *c, Trx *x, const char *what, uint32_t i,
                    const void *a, const void *b, const Fd *f, int n,
                    uint32_t self)
{
    for (int k = 0; k < n; k++) {
        uint64_t want = 0, got = 0;

        if (f[k].kind == KShadow)
            continue;
        if (f[k].kind == KSelf) {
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

static void drcheck(Context *c)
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
    CNT("ops", e->nops, r->ops.size());
    CNT("toplevel", e->ntl, c->ntoplevel - r->tl0);
    CNT("lazy bodies", e->nlz, c->nlzf - r->lzf0);
#undef CNT
    ensure(&r->tymap, e->y1 - e->y0 + 1, false);
    for (uint32_t i = 0; i < e->nops; i++) {
        const Drop *o = &e->ops[i];
        uint32_t b = r->ops[i].a;

        if (o->op != r->ops[i].op) {
            chk_report(c, "op kind", i, 0, o->op, r->ops[i].op);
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
            int64_t p = wfind(e, WTy, o->a);
            uint32_t *sl = &r->slot[WTy][p];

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
        const Tag *a = &e->tags[i], *b = &c->types.tags[r->t0 + i];

        n = tag_fd(a, f);
        ok = chk_rec(c, &x, "tag", r->t0 + i, a, b, f, n, 0);
        if (ok && !a->f != !b->f) {
            chk_report(c, "tag f", r->t0 + i, 0, !!a->f, !!b->f);
            ok = false;
        }
        if (ok && a->f) {
            const auto *af =
                heap_object<Field>(e->heap + (heap_offset_value(a->f) - 1));

            n = field_fd(f);
            for (uint32_t k = 0; ok && k < a->nfield; k++)
                ok = chk_rec(c, &x, "field", k, &af[k], &b->f[k], f, n, 0);
        }
    }
    for (uint32_t i = 0; ok && i < e->n1 - e->n0; i++) {
        diag::Span sp = e->spans[i];

        n = node_fd(&e->nodes[i], f);
        ok = chk_rec(c, &x, "node", r->n0 + i, &e->nodes[i],
                     &c->nodes[r->n0 + i], f, n, 0);
        if (ok && x.bad) {
            chk_report(c, "unmapped node", i, 0, 0, 0);
            ok = false;
        }
        if (ok && (static_cast<uint32_t>(tr(&x, KLoc, sp.b)) !=
                       c->span[r->n0 + i].b ||
                   static_cast<uint32_t>(tr(&x, KLoc, sp.e)) !=
                       c->span[r->n0 + i].e)) {
            chk_report(c, "span", r->n0 + i, 0, 0, 0);
            ok = false;
        }
    }
    for (uint32_t i = 0; ok && i < e->l1 - e->l0; i++) {
        uint32_t want = 0;
        if (e->lk[i] == KImm || e->lk[i] == LK_DEAD) {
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
            memcmp(e->heap + (heap_offset_value(a->s) - 1), b->s,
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
        if (e->ops[i].op == OpNew) {
            uint32_t b = r->tymap[e->ops[i].a - e->y0];

            n = ty_fd(&e->fin[i], f);
            ok =
                chk_rec(c, &x, "type", b, &e->fin[i], &c->types.ty[b], f, n, b);
        }
    for (uint32_t i = 0; ok && i < e->nlz; i++) {
        LazyFunction want =
            lz_tr(e, &e->lz[i], x.ds, x.dl, r->chk_base - e->base, r->lzt0);

        if (!lz_eq(&want, &c->lzf[r->lzf0 + i])) {
            chk_report(c, "lazy body", r->lzf0 + i, 0, want.sym,
                       c->lzf[r->lzf0 + i].sym);
            ok = false;
        }
    }
    for (uint32_t i = 0; ok && i < e->ntl; i++)
        if (static_cast<uint32_t>(tr(&x, KSym, e->tl[i])) !=
            c->toplevel[r->tl0 + i]) {
            chk_report(c, "toplevel", i, 0, tr(&x, KSym, e->tl[i]),
                       c->toplevel[r->tl0 + i]);
            ok = false;
        }
    for (uint32_t i = 0; ok && i < e->nxs; i++) {
        const Xrec *w = &e->xs[i];
        const Sym *b = &c->syms[r->slot[WSym][w->w] - 1];

        n = sym_fd(&w->u.s, f);
        for (int k = 0; ok && k < n; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.s, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "sym write", r->slot[WSym][w->w] - 1, k, want,
                               rd(b, f[k]));
                    ok = false;
                }
            }
    }
    for (uint32_t i = 0; ok && i < e->nxt; i++) {
        const Xrec *w = &e->xt[i];
        const Tag *b = &c->types.tags[r->slot[WTag][w->w] - 1];

        n = tag_fd(&w->u.t, f);
        for (int k = 0; ok && k < n; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.t, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "tag write", r->slot[WTag][w->w] - 1, k, want,
                               rd(b, f[k]));
                    ok = false;
                }
            }
    }
    for (uint32_t i = 0; ok && i < e->nxy; i++) {
        const Xrec *w = &e->xy[i];
        const Ctype *b = &c->types.ty[r->slot[WTy][w->w] - 1];

        n = ty_fd(&w->u.y, f);
        for (int k = 0; ok && k < n; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.y, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "type write", r->slot[WTy][w->w] - 1, k, want,
                               rd(b, f[k]));
                    ok = false;
                }
            }
    }
    if (ok && x.bad)
        chk_report(c, "unmapped", 0, 0, 0, 0);
}

/* ---------------- boundaries ---------------- */

/* at a file-scope declaration boundary, before the declaration cache: a recording whose region ends here */
void replay_region_close(Context *c)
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
        count(SAbandon, 0);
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
                count(SAbandon, h[i].e - r->b);
            }
            return;
        }
    if (pp::hit_open_get(c->p, &b, &he, nullptr, nullptr, nullptr) && b == r->b)
        return; /* still in it */
    rec_stop(c);
    count(SAbandon, 0);
}

/* after the declaration cache: replay a region starting at tk[0], or record it; true if replayed */
bool replay_boundary(Context *c)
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

        std::array<Drent *, DR_VARIANTS> vs{};
        std::array<uint32_t, DR_VARIANTS> vh{};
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
            count(STry, 0);
            {
                uint64_t t0 = ticks();
                bool ok = validate(c, e);

                ADD(tk_val, ticks() - t0);
                if (!ok)
                    continue;
            }
            if (dr_mode == 1 && !rel_ready(e)) [[unlikely]]
                continue;
            count(SHit, e->ntok);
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
            token_fetch_out_of_line(c, &c->tk[0]);
            return true;
        }
        int selected = 0;
        if (any) {
            selected = SMiss;
        } else {
            selected = SNoent;
        }
        count(selected, 0);
    } else {
        count(
            SNoskip,
            0); /* (and not recorded: an enclosing header being recorded changes the parse,
					   e.g. no lazy bodies from the header cache) */
        return false;
    }
    if (nvar >= DR_VARIANTS) {
        count(SNever, 0);
        return false;
    }
    if (std::atomic_load_explicit(&dr_mem, std::memory_order_relaxed) >=
        std::atomic_load_explicit(&dr_max, std::memory_order_relaxed)) {
        count(
            SFull,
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
    Sym s = {.name = 0};
    Tag t = {.nenum = 1};
    Ctype y = {.kind = 0};
    Node x = {.op = 0};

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
            s.kind = CcSymbolNamespaceTag;
        } else {
            s.kind = AstSymbolVariable;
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
            if (f[static_cast<size_t>(i)].kind == KImm)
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

void replay_region_begin(Context *c)
{
    static port::Once once = PORT_ONCE_INIT;

    port::once(&once, dr_env);
    c->dr = nullptr;
    c->dr_on = 0;
    if (!dr_mode || c->o->dump_layouts)
        return;
    c->dr = static_cast<Drrec *>(
        common::HeapAllocator::allocate_zeroed(sizeof(Drrec)));
    c->dr->nsym_bi = c->nsym, c->dr->nty_bi = c->types.nty,
    c->dr->ntag_bi = c->types.ntag;
}

void replay_region_end(Context *c)
{
    Drrec *r = c->dr;

    if (!r)
        return;
    if (r->open) {
        rec_stop(c);
        count(SAbandon, 0);
    }
    r->names.release(), r->world.release(), r->types.release(),
        r->function_types.release();
    r->rds.release();
    r->ws.release(), r->wt.release(), r->wy.release(), r->wa.release(),
        r->wst.release(), r->wl.release();
    r->wf.release(), r->wp.release(), r->wb.release(), r->wv.release(),
        r->work.release();
    r->ops.release(), r->opar.release();
    r->ssym.release(), r->stag.release(), r->sty.release(), r->sattr.release();
    for (auto &entry : r->slot)
        entry.release();
    for (auto &entry : r->stamp)
        entry.release();
    r->tymap.release(), r->uw.release(), r->tpar.release();
    r->tk.release(), r->tdone.release();
    common::HeapAllocator::release(r);
    c->dr = nullptr;
    c->dr_on = 0;
}

/* a declaration-cache restore replaced the state: a recording in progress is void */
void replay_restored(Context *c)
{
    if (c->dr) /* (the tags are the snapshot's) */
        c->dr->tk.assign(c->dr->tk.size(), nullptr);
    if (c->dr && c->dr->open) {
        c->dr->open = false; /* (the snapshot's tables are in place) */
        c->dr->chk = nullptr;
        c->ptr_lo = 1;
        c->dr_on = 0;
        count(SAbandon, 0);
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
        K(st_n[SOpen]), K(st_n[SPub]), M(st_tok[SPub]), K(st_n[SNopub]),
        M(st_tok[SNopub]), K(st_n[SAbandon]), K(st_ents),
        static_cast<double>(K(st_bytes)) / (1 << 20), K(st_n[SNoent]),
        K(st_n[STry]), dr_mode == 1 ? "replayed" : "valid", K(st_n[SHit]),
        M(st_tok[SHit]), K(st_n[SMiss]), K(st_n[SNoskip]), K(st_n[SNever]),
        K(st_n[SFirst]), K(st_n[SFull]));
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
    for (int i = 0; i < FnCount && k > 0 && static_cast<size_t>(k) + 48 < n;
         i++)
        if (K(st_fail[i]))
            k += snprintf(buf + k, n - static_cast<size_t>(k),
                          " %s %llu (%.1f M)", fname[static_cast<size_t>(i)],
                          K(st_fail[i]), M(st_failtok[i]));
}

} // namespace cc

} // extern "C++"
