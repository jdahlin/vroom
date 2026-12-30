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
 * Replaying it in TU B unifies W with B's state from the same names
 * (structurally, building the A -> B maps), replays the type log through B's
 * interning, appends the own records translated into B's index space and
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
#include "common/indexed-table.h"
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
enum class FieldKind : uint8_t {
    Imm, /* a value */
    Loc, /* a location (ext records: not compared) */
    Shadow, /* sym.shadow (not compared; unmappable: 0, rebound by cc_symbol_bind) */
    Sym,
    Tag,
    Type,  /* qty */
    Tidx,  /* type index */
    Self,  /* ctype.canon of a type that is not an aligned variant: itself */
    Node,  /* (ext records: compared as zero / non-zero) */
    List,  /* list index */
    List1, /* list index + 1, 0: none */
    Listo, /* a list index if the region's, else kept */
    Ipool,
    Fpool,
    Str,  /* string index */
    Str1, /* string index + 1, 0: none */
    Attr,
    Params, /* function type's aux (by cc_type_function) */
    Bad,    /* not supported */
    /* (list element marks) */
    Dead, /* in a list nothing in the state refers to (declarator scratch): copied as is */
    Marked /* a value, explicitly */
};

struct Fd {
    uint16_t off, size;
    FieldKind kind;
};

/* a record's fields, in order */
struct Schema {
    std::array<Fd, 24> fields{};
    uint32_t count = 0;

    void add(Fd field)
    {
        fields[count++] = field;
    }
    const Fd &operator[](uint32_t i) const
    {
        return fields[i];
    }
    common::VspanRange<const Fd> range() const
    {
        return common::vspan(fields.data(), count);
    }
};

/* the fields first to last of a record, taken as one (kind: what they hold) */
template <typename Record, typename First, typename Last>
static Fd fields_of(First Record::*first, Last Record::*last, FieldKind kind)
{
    static const Record record{};
    const auto *start =
        static_cast<const char *>(static_cast<const void *>(&record));
    const auto *from =
        static_cast<const char *>(static_cast<const void *>(&(record.*first)));
    const auto *to =
        static_cast<const char *>(static_cast<const void *>(&(record.*last)));
    return {.off = static_cast<uint16_t>(from - start),
            .size = static_cast<uint16_t>(to - from +
                                          static_cast<ptrdiff_t>(sizeof(Last))),
            .kind = kind};
}
template <typename Record, typename Field>
static Fd field_of(Field Record::*field, FieldKind kind)
{
    return fields_of(field, field, kind);
}

static Schema sym_schema(const Sym *y)
{
    Schema s;

    s.add(field_of(&Sym::name, FieldKind::Imm));
    s.add(field_of(&Sym::loc, FieldKind::Loc));
    s.add(fields_of(&Sym::kind, &Sym::sc, FieldKind::Imm));
    s.add(field_of(&Sym::flags, FieldKind::Imm));
    s.add(field_of(&Sym::ty, FieldKind::Type));
    s.add(field_of(&Sym::align, FieldKind::Imm));
    s.add(field_of(&Sym::val, y->kind == AstSymbolKind::NamespaceTag
                                  ? FieldKind::Tag
                                  : FieldKind::Imm));
    s.add(field_of(&Sym::body, FieldKind::Node));
    s.add(field_of(&Sym::asmname, FieldKind::Imm));
    s.add(field_of(&Sym::attrs, FieldKind::Attr));
    s.add(field_of(&Sym::shadow, FieldKind::Shadow));
    s.add(field_of(&Sym::depth, FieldKind::Imm));
    s.add(field_of(&Sym::next, FieldKind::Sym));
    s.add(field_of(&Sym::ovl, FieldKind::Sym));
    s.add(field_of(&Sym::plb, FieldKind::Loc));
    s.add(field_of(&Sym::ple, FieldKind::Loc));
    s.add(field_of(&Sym::psyms, FieldKind::List1));
    return s;
}

/* (f: separately) */
static Schema tag_schema(const Tag *t)
{
    Schema s;

    s.add(field_of(&Tag::name, FieldKind::Imm));
    s.add(field_of(&Tag::loc, FieldKind::Loc));
    s.add(field_of(&Tag::ty, FieldKind::Tidx));
    s.add(fields_of(&Tag::flags, &Tag::nfield, FieldKind::Imm));
    s.add(field_of(&Tag::size, FieldKind::Imm));
    s.add(fields_of(&Tag::align, &Tag::maxalign, FieldKind::Imm));
    s.add(field_of(&Tag::typedef_name, FieldKind::Imm));
    s.add(field_of(&Tag::enums, t->nenum ? FieldKind::List : FieldKind::Imm));
    s.add(field_of(&Tag::nenum, FieldKind::Imm));
    return s;
}

static Schema field_schema()
{
    Schema s;

    s.add(field_of(&Field::name, FieldKind::Imm));
    s.add(field_of(&Field::ty, FieldKind::Type));
    s.add(field_of(&Field::off, FieldKind::Imm));
    s.add(fields_of(&Field::width, &Field::bitfield, FieldKind::Imm));
    s.add(field_of(&Field::loc, FieldKind::Loc));
    s.add(field_of(&Field::counted_by, FieldKind::Imm));
    return s;
}

/*
 * Value masks: the bytes of a record's values, per schema variant, so
 * a record's values are compared (validation) or keyed (tag contents) at
 * once and only its references one by one (both set by vm_init from the schemas).
 */
template <typename Record>
using ValueMask = std::array<uint64_t, (sizeof(Record) + 7) / 8>;
static constexpr size_t TyVariants = 32;
/* [1]: a tag's name */
static std::array<ValueMask<Sym>, 2> vm_sym;
static ValueMask<Field> vm_field;
static std::array<ValueMask<Ctype>, TyVariants> vm_ty;
static std::array<Schema, 2> sym_refs;
static std::array<Schema, TyVariants> ty_refs;

static bool is_tagkind(AstTypeKind k)
{
    return k == AstTypeKind::Struct || k == AstTypeKind::Union ||
           k == AstTypeKind::Enum;
}

static Schema ty_schema(const Ctype *t)
{
    Schema s;

    s.add(fields_of(&Ctype::kind, &Ctype::flags, FieldKind::Imm));
    s.add(field_of(&Ctype::align, FieldKind::Imm));
    s.add(field_of(&Ctype::size, FieldKind::Imm));
    s.add(field_of(&Ctype::base, FieldKind::Type));
    s.add(field_of(&Ctype::n, t->flags & AstTypeFlagVla      ? FieldKind::Node
                              : t->flags & AstTypeFlagAtomic ? FieldKind::Tidx
                                                             : FieldKind::Imm));
    s.add(field_of(&Ctype::aux, is_tagkind(t->kind) ? FieldKind::Tag
                                : t->kind == AstTypeKind::Function
                                    ? FieldKind::Params
                                    : FieldKind::Imm));
    s.add(field_of(&Ctype::canon, t->flags & AstTypeFlagAligned
                                      ? FieldKind::Tidx
                                      : FieldKind::Self));
    return s;
}

static Schema attr_schema()
{
    Schema s;

    s.add(field_of(&Attrs::aligned, FieldKind::Imm));
    s.add(field_of(&Attrs::section, FieldKind::Str1));
    s.add(field_of(&Attrs::alias, FieldKind::Str1));
    s.add(field_of(&Attrs::asmname, FieldKind::Str1));
    s.add(field_of(&Attrs::cleanup, FieldKind::Sym));
    s.add(fields_of(&Attrs::mode, &Attrs::vecsize, FieldKind::Imm));
    s.add(field_of(&Attrs::counted_by, FieldKind::Imm));
    s.add(field_of(&Attrs::visibility, FieldKind::Str1));
    s.add(field_of(&Attrs::flags, FieldKind::Imm));
    s.add(fields_of(&Attrs::packed, &Attrs::destructor, FieldKind::Imm));
    s.add(fields_of(&Attrs::nonstring, &Attrs::error_fn, FieldKind::Imm));
    s.add(fields_of(&Attrs::overloadable, &Attrs::noinstr, FieldKind::Imm));
    s.add(field_of(&Attrs::enable_if, FieldKind::Imm));
    return s;
}

/* a node's operands */
static std::array<FieldKind, 3> node_kinds(const Node *x)
{
    std::array<FieldKind, 3> k = {FieldKind::Imm, FieldKind::Imm,
                                  FieldKind::Imm};
    switch (x->op) {
    case AstNodeKind::None:
    case AstNodeKind::Zero:
    case AstNodeKind::Break:
    case AstNodeKind::Continue:
        break;
    case AstNodeKind::Number:
        k[0] = FieldKind::Ipool;
        break;
    case AstNodeKind::BitintNumber:
        k[0] = FieldKind::List;
        break;
    case AstNodeKind::FloatNumber:
        k[0] = FieldKind::Fpool;
        break;
    case AstNodeKind::String:
        k[0] = FieldKind::Str;
        break;
    case AstNodeKind::Variable:
        k[0] = FieldKind::Sym;
        break;
    case AstNodeKind::Member:
        k[0] = FieldKind::Node, k[1] = FieldKind::Tag;
        break;
    case AstNodeKind::Index:
    case AstNodeKind::Binary:
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr:
    case AstNodeKind::Assign:
    case AstNodeKind::Comma:
    case AstNodeKind::Complex:
    case AstNodeKind::While:
    case AstNodeKind::Do:
    case AstNodeKind::Switch:
        k[0] = k[1] = FieldKind::Node;
        break;
    case AstNodeKind::Conditional:
    case AstNodeKind::If:
        k[0] = k[1] = k[2] = FieldKind::Node;
        break;
    case AstNodeKind::Call:
        k[0] = FieldKind::Node, k[1] = FieldKind::List;
        break;
    case AstNodeKind::Builtin:
    case AstNodeKind::Initializer:
        k[1] = FieldKind::List;
        break;
    case AstNodeKind::Cast:
        k[0] = k[2] = FieldKind::Node;
        break;
    case AstNodeKind::Unary:
    case AstNodeKind::Address:
    case AstNodeKind::Dereference:
    case AstNodeKind::PreIncrement:
    case AstNodeKind::PreDecrement:
    case AstNodeKind::PostIncrement:
    case AstNodeKind::PostDecrement:
    case AstNodeKind::StatementExpression:
    case AstNodeKind::VaArg:
    case AstNodeKind::Expression:
    case AstNodeKind::GotoIndirect:
    case AstNodeKind::Return:
        k[0] = FieldKind::Node;
        break;
    case AstNodeKind::SizeofVla:
        k[0] = FieldKind::Node, k[1] = FieldKind::Type;
        break;
    case AstNodeKind::CompoundLiteral:
        k[0] = FieldKind::Node, k[1] = FieldKind::Sym;
        break;
    case AstNodeKind::Block:
        k[0] = x->aux ? FieldKind::List : FieldKind::Listo,
        k[1] = FieldKind::List;
        break;
    case AstNodeKind::Declaration:
        k[0] = FieldKind::Sym, k[1] = FieldKind::Node;
        break;
    case AstNodeKind::For:
        k[0] = k[1] = FieldKind::Node, k[2] = FieldKind::List;
        break;
    case AstNodeKind::Case:
        k[0] = k[1] = FieldKind::Ipool, k[2] = FieldKind::Node;
        break;
    case AstNodeKind::Default:
        k[2] = FieldKind::Node;
        break;
    default:
        k[0] = FieldKind::Bad;
        break; /* labels, asm, designators */
    }
    return k;
}

static Schema node_schema(const Node *x)
{
    const std::array<FieldKind, 3> k = node_kinds(x);
    Schema s;

    s.add(fields_of(&Node::op, &Node::aux, FieldKind::Imm));
    s.add(field_of(&Node::ty, FieldKind::Type));
    s.add(field_of(&Node::loc, FieldKind::Loc));
    s.add(field_of(&Node::a, k[0]));
    s.add(field_of(&Node::b, k[1]));
    s.add(field_of(&Node::c, k[2]));
    return s;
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

enum class WorldKind : uint8_t { Sym, Tag, Ty, Attr, Str, List };
static constexpr uint32_t WnCount = static_cast<uint32_t>(WorldKind::List) + 1;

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

enum class LogOp : uint8_t { Intern, New, Func };
struct Drop {
    LogOp op;
    uint32_t a, po;
    Ctype t;
}; /* FUNC: params at opar[po], t.n of them */
struct Drread {
    uint32_t id, s, flags;
    uint8_t ns;
    AstSymbolKind kind;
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
enum class OwnArray : uint8_t { Sym, Tag, Node, Span, List, Attr, Heap };
static constexpr uint32_t RaN = static_cast<uint32_t>(OwnArray::Heap) + 1;
enum class RelocationOp : uint8_t {
    Ds,
    Dt,
    Dn,
    Dl,
    Di,
    Df,
    Dr,
    Da, /* own: + (B start - A start) */
    Zero,
    W,
    W1,
    Tyown,
    Tyw,
    Tiown,
    Tiw
};
/* the ops that add the distance between the arrays, one list per op */
static constexpr uint32_t OwnDeltas =
    static_cast<uint32_t>(RelocationOp::Da) + 1;
struct Drrel {
    uint32_t off;
    RelocationOp op;
    uint8_t size;
    WorldKind wk;
    uint8_t _pad;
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
    common::IndexedTable<common::unordered_map<uint32_t, uint32_t>, WnCount>
        positions;
    common::IndexedTable<uint32_t, WnCount> nw;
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
    FieldKind *lk; /* per list element */
    I128 *ip;
    double *fp;
    Cstr *strs;
    Attrs *attr;
    char *heap;
    size_t nheap;
    uint32_t *fpc, nfpc; /* field pieces in heap: (offset, count) */
    common::IndexedTable<Drrel *, RaN>
        rel; /* the own records' references, per array (rel_build) */
    common::IndexedTable<uint32_t, RaN> nrel;
    common::IndexedTable<uint32_t *, RaN>
        dof; /* 4-byte own deltas, per array: offsets by op, op RO_DS + k at [dn[k], dn[k + 1]) */
    common::IndexedTable<std::array<uint32_t, OwnDeltas + 1>, RaN> dn;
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
enum class ReplayEvent : uint8_t {
    Open,
    Pub,
    Nopub,
    Abandon,
    Try,
    Hit,
    Miss,
    Noent,
    Noskip,
    Never,
    First,
    Full
};
static constexpr uint32_t SnCount =
    static_cast<uint32_t>(ReplayEvent::Full) + 1;
static constexpr uint32_t NEVER_BITS = 16;
static constexpr auto NEVER_AFTER = 2;
static constexpr auto DR_SEEN = 2;
struct Never {
    uint64_t key;
    std::atomic<uint32_t> n, seen;
};
static std::array<std::atomic<Never *>, size_t{1} << NEVER_BITS> never_tab;

static Never *never_slot(uint64_t k)
{
    Never *mine = {};
    Never *found = common::atomic_table_get(
        never_tab.data(), NEVER_BITS, k, 16,
        [&](const Never *entry) { return entry->key == k; },
        [&] {
            mine = static_cast<Never *>(
                common::HeapAllocator::allocate_zeroed(sizeof(Never)));
            mine->key = k;
            return mine;
        });

    if (mine && mine != found)
        common::HeapAllocator::release(mine);
    return found;
}

static void never_note(const void *he, unsigned ctr, uint32_t pack,
                       uint64_t sig, uint32_t n)
{
    Never *v = never_slot(region_hash(he, ctr, pack, sig));

    if (v)
        std::atomic_fetch_add_explicit(&v->n, n, std::memory_order_relaxed);
}

/* S_OPEN: record; S_NEVER: failed too often; S_FIRST: not seen often enough yet (this sight counted) */
static ReplayEvent never_record(const void *he, unsigned ctr, uint32_t pack,
                                uint64_t sig)
{
    Never *v = never_slot(region_hash(he, ctr, pack, sig));

    if (!v)
        return ReplayEvent::Open; /* (table full here: record) */
    if (std::atomic_load_explicit(&v->n, std::memory_order_relaxed) >=
        NEVER_AFTER)
        return ReplayEvent::Never;
    return std::atomic_fetch_add_explicit(&v->seen, 1,
                                          std::memory_order_relaxed) +
                       1 <
                   DR_SEEN
               ? ReplayEvent::First
               : ReplayEvent::Open;
}

/* ---------------- per-TU state ---------------- */

enum class ReplayFailure : uint8_t {
    Diag,
    Pragma,
    Lazy,
    Label,
    Asm,
    Cplx,
    Weak,
    Body,
    Tywrite,
    Listwrite,
    Unhooked,
    Extbind,
    Unmapped,
    Tymut,
    Ops,
    Heap,
    Budget,
    Variants,
    Gain
};
static constexpr uint32_t FnCount =
    static_cast<uint32_t>(ReplayFailure::Gain) + 1;
static constexpr uint32_t fail_bit(ReplayFailure failure)
{
    return 1u << static_cast<uint32_t>(failure);
}
/* failures from the region's own tokens: the key is not recorded again */
static constexpr uint32_t F_OWN =
    fail_bit(ReplayFailure::Pragma) | fail_bit(ReplayFailure::Weak) |
    fail_bit(ReplayFailure::Lazy) | fail_bit(ReplayFailure::Label) |
    fail_bit(ReplayFailure::Asm) | fail_bit(ReplayFailure::Cplx);
static constexpr std::array<const char *, FnCount> fname = {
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
    std::array<uint32_t, AstTypeKindCount> cplx0{};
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
    common::IndexedTable<common::vector<uint32_t>, WnCount> slot;
    common::IndexedTable<common::vector<uint32_t>, 3> stamp; /* W_SYM to W_TY */
    uint32_t gen{};
    common::vector<uint32_t> tymap;
    common::vector<uint64_t> uw;
    common::vector<AstQualifiedType> tpar;
    /* per tag: the interned values (wtag.k) a successful validation compared it with, NULL: none or written
	   since (tag_memo) */
    common::vector<const void *> tk;
    common::vector<uint64_t>
        tdone; /* this try's fully compared tags: (W position << 32 | B index) */
    /* VCC_DR + VCC_DRCHECK: the region is parsed and compared with what this entry's replay would do */
    const struct Drent *chk{};
    uint32_t chk_base{};
};

/* stats */
static common::IndexedTable<std::atomic<uint64_t>, SnCount> st_n, st_tok;
static std::array<std::atomic<uint64_t>, FnCount> st_fail, st_failtok;
static std::atomic<uint64_t> st_bytes, st_ents;

static void stat_add(std::atomic<uint64_t> &x, uint64_t v)
{
    std::atomic_fetch_add_explicit(&x, v, std::memory_order_relaxed);
}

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

static void count(ReplayEvent k, uint64_t tok)
{
    stat_add(st_n[k], 1);
    stat_add(st_tok[k], tok);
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
    Tcont *x = {};

    uint32_t j = static_cast<uint32_t>(h >> 40) & (TC_NB - 1);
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
        stat_add(tc_bytes, sizeof(*x) + n);
        stat_add(tc_n, 1);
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

static uint64_t world_key(WorldKind kind, uint32_t a)
{
    return static_cast<uint64_t>(kind) << 32 | a;
}

/* the position of the record of the kind's entry a, UINT32_MAX without one */
static uint32_t world_position(const Drrec *r, WorldKind kind, uint32_t a)
{
    auto at = r->world.find(world_key(kind, a));
    if (at == r->world.end())
        return UINT32_MAX;
    return at->second;
}

/* ---------------- recording: the world W ---------------- */

static void w_ty(Context *c, uint32_t i, bool intern);

static void w_push(Drrec *r, WorldKind kind, uint32_t pos)
{
    r->work.push_back(static_cast<uint64_t>(kind) << 32 | pos);
}

static void w_sym(Context *c, uint32_t s)
{
    Drrec *r = c->dr;

    if (!s || s >= r->s0 ||
        !r->world.try_emplace(world_key(WorldKind::Sym, s), r->ws.size())
             .second)
        return;
    r->ws.push_back(VCC_LITERAL(Wsym, s, c->syms[s]));
    w_push(r, WorldKind::Sym, r->ws.size() - 1);
}

static void w_tag(Context *c, uint32_t t)
{
    Drrec *r = c->dr;
    const Tag *g = &c->types.tags[t];
    Wtag w{};

    if (!t || t >= r->t0 ||
        !r->world.try_emplace(world_key(WorldKind::Tag, t), r->wt.size())
             .second)
        return;
    w.a = t, w.t = *g, w.fo = r->wf.size();
    w.k = {};
    if (g->f && g->nfield) {
        memcpy(r->wf.extend(g->nfield), g->f, g->nfield * sizeof(Field));
    }
    r->wt.push_back(w);
    w_push(r, WorldKind::Tag, r->wt.size() - 1);
}

static void w_attr(Context *c, uint32_t a)
{
    Drrec *r = c->dr;

    if (!a || a >= r->a0 ||
        !r->world.try_emplace(world_key(WorldKind::Attr, a), r->wa.size())
             .second)
        return;
    r->wa.push_back(VCC_LITERAL(Wattr, a, c->attr[a]));
    w_push(r, WorldKind::Attr, r->wa.size() - 1);
}

static void w_str(Context *c, uint32_t s)
{
    Drrec *r = c->dr;
    const Cstr *x = &c->strs[s];
    size_t n = static_cast<size_t>(x->n) * x->esz;

    if (!s || s >= r->st0 ||
        !r->world.try_emplace(world_key(WorldKind::Str, s), r->wst.size())
             .second)
        return;
    r->wst.push_back(VCC_LITERAL(Wstr, s, r->wb.size(), *x));
    if (n)
        memcpy(r->wb.extend(n), x->s, n);
}

static void w_list(Context *c, uint32_t l, uint32_t n)
{
    Drrec *r = c->dr;

    if (l >= r->l0 ||
        !r->world.try_emplace(world_key(WorldKind::List, l), r->wl.size())
             .second)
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
        case FieldKind::Sym:
            w_sym(c, static_cast<uint32_t>(v));
            break;
        case FieldKind::Tag:
            w_tag(c, static_cast<uint32_t>(v));
            break;
        case FieldKind::Type:
            w_ty(c, ast_type_index(static_cast<uint32_t>(v)), false);
            break;
        case FieldKind::Tidx:
            w_ty(c, static_cast<uint32_t>(v), false);
            break;
        case FieldKind::Attr:
            w_attr(c, static_cast<uint32_t>(v));
            break;
        case FieldKind::Str:
            w_str(c, static_cast<uint32_t>(v));
            break;
        case FieldKind::Str1:
            if (v)
                w_str(c, static_cast<uint32_t>(v) - 1);
            break;
        case FieldKind::Bad:
            c->dr->fail |= fail_bit(ReplayFailure::Unmapped);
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
            r->world.try_emplace(world_key(WorldKind::Ty, i), r->wy.size());
        !added) {
        uint32_t p = at->second;
        if (!intern && r->wy[p].intern) {
            r->wy[p].intern = 0; /* reached from a read after all: compared */
            w_push(r, WorldKind::Ty, p);
        }
        return;
    }
    w.a = i, w.t = *t, w.intern = intern, w.po = r->wp.size();
    if (t->kind == AstTypeKind::Function && t->n)
        memcpy(r->wp.extend(t->n), &c->types.params[t->aux],
               t->n * sizeof(AstQualifiedType));
    r->wy.push_back(w);
    if (!intern)
        w_push(r, WorldKind::Ty, r->wy.size() - 1);
}

static void w_drain(Context *c)
{
    Drrec *r = c->dr;
    Schema f;

    while (!r->work.empty()) {
        uint64_t x = r->work.back();
        r->work.pop_back();
        auto p = static_cast<uint32_t>(x);

        switch (static_cast<WorldKind>(x >> 32)) {
        case WorldKind::Sym: {
            Sym s = r->ws[p].s;

            f = sym_schema(&s);
            w_refs(c, &s, f.range());
            if (s.body && s.kind == AstSymbolKind::Variable)
                r->fail |= fail_bit(ReplayFailure::Body);
            if (s.psyms) {
                const Ctype *t = &c->types.ty[ast_type_index(s.ty)];

                if (t->kind != AstTypeKind::Function)
                    r->fail |= fail_bit(ReplayFailure::Unmapped);
                else
                    w_list(c, s.psyms - 1, t->n);
            }
            break;
        }
        case WorldKind::Tag: {
            Wtag w = r->wt[p];

            f = tag_schema(&w.t);
            w_refs(c, &w.t, f.range());
            if (w.t.nenum)
                w_list(c, w.t.enums, w.t.nenum);
            f = field_schema();
            for (uint32_t i = 0; i < w.t.nfield && w.t.f; i++) {
                Field q = r->wf[w.fo + i];

                w_refs(c, &q, f.range());
            }
            break;
        }
        case WorldKind::Ty: {
            Wty w = r->wy[p];

            f = ty_schema(&w.t);
            w_refs(c, &w.t, f.range());
            if (w.t.flags & AstTypeFlagVla)
                r->fail |= fail_bit(ReplayFailure::Unmapped);
            if (w.t.kind == AstTypeKind::Function)
                for (uint32_t i = 0; i < w.t.n; i++)
                    w_ty(c, ast_type_index(r->wp[w.po + i]), false);
            break;
        }
        case WorldKind::Attr: {
            Attrs a = r->wa[p].r;

            f = attr_schema();
            w_refs(c, &a, f.range());
            break;
        }
        case WorldKind::Str:
        case WorldKind::List:
            break;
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
    r->rds.push_back(
        VCC_LITERAL(Drread, id, s, s ? c->syms[s].flags : 0, (uint8_t)ns,
                    s ? c->syms[s].kind : AstSymbolKind::Variable));
    if (s) {
        uint64_t t0 = ticks();

        w_sym(c, s);
        w_drain(c);
        stat_add(tk_w, ticks() - t0);
        if (!r->chk && !dr_pays(r->ntot, 0, w_count(r), 0)) {
            rec_doomed(
                c,
                fail_bit(
                    ReplayFailure::
                        Gain)); /* (W alone outweighs all of the region's tokens) */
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
    r->ops.push_back(VCC_LITERAL(Drop, LogOp::Intern, i, 0, *t));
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
    Drop o = {.op = LogOp::Func, .a = 0, .po = r->opar.size(), .t = {}};

    if (known != common::no_index)
        return ast_qualified_type(known, 0);
    c->dr_on = 0;
    AstQualifiedType q = type_function(c, ret, par, n, flags);
    c->dr_on = 1;
    r->function_types.insert(hash, ast_type_index(q));
    o.a = ast_type_index(q);
    o.t.kind = AstTypeKind::Function, o.t.flags = static_cast<uint8_t>(flags),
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
    c->dr->ops.push_back(
        VCC_LITERAL(Drop, LogOp::New, idx, 0, c->types.ty[idx]));
}

VNOINLINE void replay_pragma_log(Context *c, int kind)
{
    Drrec *r = c->dr;

    if (!r->open)
        return;
    r->fail |=
        fail_bit(kind == 1 ? ReplayFailure::Weak : ReplayFailure::Pragma);
}

/* CC_REPLAY_TAG_WRITE_LOG: tag ti is written by the code being parsed */
VNOINLINE void replay_tag_write_log(Context *c, uint32_t ti)
{
    Drrec *r = c->dr;

    tk_set(r, ti, {});
    if (r->open && ti < r->t0 && ti >= r->ntag_bi &&
        !r->world.contains(world_key(WorldKind::Tag, ti)))
        r->fail |= fail_bit(
            ReplayFailure::
                Unhooked); /* (an older tag the reads did not reach: the entry would miss the write) */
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
    r->chk = {};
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
    r->cplx0 = c->cplx.items;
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
    count(ReplayEvent::Open, 0);
}

/* ---------------- translation (A's indices to B's) ---------------- */

struct Trx {
    Context *c; /* B (check: A) */
    const Drent *e;
    Drrec *r;
    bool check, bad;
    int64_t ds, dt, dn, dl, di, df, dr, da; /* own records: B start - A start */
    uint32_t base_b;
    char *heap_b;
};

static int64_t wfind(const Drent *e, WorldKind k, uint32_t a)
{
    const auto &positions = e->positions[k];
    auto at = positions.find(a);

    if (at == positions.end())
        return -1;
    return at->second;
}

/* a W member's B index (check: present) */
static uint32_t tr_w(Trx *x, WorldKind k, uint32_t a, bool *ok)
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

    if (a < e->nty_bi)
        return a;
    if (a >= e->y0 && a < e->y1) {
        if (x->check) {
            return a;
        }
        return x->r->tymap[a - e->y0];
    }
    uint32_t b = tr_w(x, WorldKind::Ty, a, &ok);
    if (!ok)
        x->bad = true;
    return b;
}

static uint64_t tr(Trx *x, FieldKind k, uint64_t v64)
{
    const Drent *e = x->e;
    uint32_t v = static_cast<uint32_t>(v64), b = 0;
    bool ok = false;

    switch (k) {
    case FieldKind::Imm:
    case FieldKind::Params:
    case FieldKind::Self:
        return v64;
    case FieldKind::Loc:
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
    case FieldKind::Shadow:
    case FieldKind::Sym:
        if (!v)
            return 0;
        if (v >= e->s0 && v < e->s1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->ds);
        }
        b = tr_w(x, WorldKind::Sym, v, &ok);
        if (ok)
            return b;
        if (v < e->nsym_bi)
            return v;
        if (k == FieldKind::Sym)
            x->bad = true;
        return 0;
    case FieldKind::Tag:
        if (!v)
            return 0;
        if (v >= e->t0 && v < e->t1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dt);
        }
        b = tr_w(x, WorldKind::Tag, v, &ok);
        if (ok)
            return b;
        if (v < e->ntag_bi)
            return v;
        x->bad = true;
        return 0;
    case FieldKind::Type:
        return ast_qualified_type(tr_ty(x, ast_type_index(v)),
                                  ast_type_qualifiers(v));
    case FieldKind::Tidx:
        return tr_ty(x, v);
    case FieldKind::Node:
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
    case FieldKind::List:
        if (v >= e->l0 && v <= e->l1) /* (as rel_one) */
        {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dl);
        }
        if (!v)
            return 0;
        b = tr_w(x, WorldKind::List, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    case FieldKind::List1: {
        if (v) {
            return tr(x, FieldKind::List, v - 1) + 1;
        }
        return 0;
    }
    case FieldKind::Listo: {
        if (v >= e->l0 && v <= e->l1 && !x->check) {
            return static_cast<uint32_t>(v + x->dl);
        }
        return v;
    }
    case FieldKind::Ipool:
        if (v >= e->i0 && v < e->i1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->di);
        }
        x->bad = true;
        return 0;
    case FieldKind::Fpool:
        if (v >= e->f0 && v < e->f1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->df);
        }
        x->bad = true;
        return 0;
    case FieldKind::Str:
        if (!v)
            return 0;
        if (v >= e->r0 && v < e->r1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->dr);
        }
        b = tr_w(x, WorldKind::Str, v, &ok);
        if (!ok)
            x->bad = true;
        return b;
    case FieldKind::Str1: {
        if (v) {
            return tr(x, FieldKind::Str, v - 1) + 1;
        }
        return 0;
    }
    case FieldKind::Attr:
        if (!v)
            return 0;
        if (v >= e->a0 && v < e->a1) {
            if (x->check) {
                return v;
            }
            return static_cast<uint32_t>(v + x->da);
        }
        b = tr_w(x, WorldKind::Attr, v, &ok);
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
        if (entry.kind == FieldKind::Imm)
            continue;
        if (entry.kind == FieldKind::Self) {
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
    for (uint32_t i = 0; i < FnCount; i++)
        if (fail & (1u << i)) {
            stat_add(st_fail[i], 1);
            stat_add(st_failtok[i], tok);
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

    if (!p)
        return 0;
    if (static_cast<const char *>(p) < c->heap + heap0 ||
        static_cast<const char *>(p) + n > c->hp) {
        *bad = true;
        return 0;
    }
    uint32_t at = (h->size() + 15) & ~15u;
    h->resize(at);
    if (n)
        memcpy(h->extend(n), p, n);
    return at + 1;
}

struct Relset {
    common::vector<Drrel> g;
    std::array<common::vector<uint32_t>, OwnDeltas> d;
};

/* the relocation of field f (value v64) of an own record at byte offset off; false: unmapped */
static inline VALWAYS_INLINE bool rel_one(const Drent *e, Relset *rl,
                                          uint32_t off, Fd f, uint64_t v64)
{
    uint32_t v = static_cast<uint32_t>(v64), ix = 0;
    int64_t p = 0;
    Drrel x = {.off = off + f.off,
               .op = RelocationOp::Ds,
               .size = static_cast<uint8_t>(f.size),
               .wk = WorldKind::Sym,
               ._pad = 0,
               .arg = 0};
    const FieldKind k = f.kind;

    switch (k) {
    case FieldKind::Imm:
    case FieldKind::Params:
        return true;
    case FieldKind::Loc: /* (rel_locs: every one in the region) */
        return !v || v - e->base < e->span;
    case FieldKind::Shadow:
    case FieldKind::Sym:
        if (!v)
            return true;
        if (v >= e->s0 && v < e->s1) {
            x.op = RelocationOp::Ds;
            break;
        }
        if ((p = wfind(e, WorldKind::Sym, v)) >= 0) {
            x.op = RelocationOp::W, x.wk = WorldKind::Sym,
            x.arg = static_cast<uint32_t>(p);
            break;
        }
        if (v < e->nsym_bi)
            return true;
        if (k == FieldKind::Sym)
            return false;
        x.op = RelocationOp::Zero;
        break;
    case FieldKind::Tag:
        if (!v)
            return true;
        if (v >= e->t0 && v < e->t1) {
            x.op = RelocationOp::Dt;
            break;
        }
        if ((p = wfind(e, WorldKind::Tag, v)) >= 0) {
            x.op = RelocationOp::W, x.wk = WorldKind::Tag,
            x.arg = static_cast<uint32_t>(p);
            break;
        }
        return v < e->ntag_bi;
    case FieldKind::Type:
    case FieldKind::Tidx: {
        if (k == FieldKind::Type) {
            ix = ast_type_index(v);
        } else {
            ix = v;
        }
    }
        if (ix < e->nty_bi)
            return true;
        if (ix >= e->y0 && ix < e->y1) {
            x.op = k == FieldKind::Type ? RelocationOp::Tyown
                                        : RelocationOp::Tiown,
            x.arg = ix - e->y0;
            break;
        }
        if ((p = wfind(e, WorldKind::Ty, ix)) < 0)
            return false;
        x.op = k == FieldKind::Type ? RelocationOp::Tyw : RelocationOp::Tiw,
        x.arg = static_cast<uint32_t>(p);
        break;
    case FieldKind::Node:
        if (!v)
            return true;
        if (v < e->n0 || v >= e->n1)
            return false;
        x.op = RelocationOp::Dn;
        break;
    case FieldKind::List:
    case FieldKind::List1:
    case FieldKind::Listo:
        if (k == FieldKind::List1) {
            if (!v)
                return true;
            v--;
        }
        if (v >= e->l0 &&
            v <=
                e->l1) { /* (l1: an empty list at the end, e.g. f(void)'s parameters) */
            x.op = RelocationOp::Dl;
            break;
        }
        if (!v || k == FieldKind::Listo)
            return true;
        if ((p = wfind(e, WorldKind::List, v)) < 0)
            return false;
        x.op = k == FieldKind::List1 ? RelocationOp::W1 : RelocationOp::W,
        x.wk = WorldKind::List, x.arg = static_cast<uint32_t>(p);
        break;
    case FieldKind::Ipool:
    case FieldKind::Fpool:
        if (k == FieldKind::Ipool ? v < e->i0 || v >= e->i1
                                  : v < e->f0 || v >= e->f1)
            return false;
        if (k == FieldKind::Ipool) {
            x.op = RelocationOp::Di;
        } else {
            x.op = RelocationOp::Df;
        }
        break;
    case FieldKind::Str:
    case FieldKind::Str1:
        if (!v)
            return true;
        if (k == FieldKind::Str1 && !--v)
            return true;
        if (v >= e->r0 && v < e->r1) {
            x.op = RelocationOp::Dr;
            break;
        }
        if ((p = wfind(e, WorldKind::Str, v)) < 0)
            return false;
        x.op = k == FieldKind::Str1 ? RelocationOp::W1 : RelocationOp::W,
        x.wk = WorldKind::Str, x.arg = static_cast<uint32_t>(p);
        break;
    case FieldKind::Attr:
        if (!v)
            return true;
        if (v >= e->a0 && v < e->a1) {
            x.op = RelocationOp::Da;
            break;
        }
        if ((p = wfind(e, WorldKind::Attr, v)) < 0)
            return false;
        x.op = RelocationOp::W, x.wk = WorldKind::Attr,
        x.arg = static_cast<uint32_t>(p);
        break;
    default:
        return false;
    }
    if (x.op <= RelocationOp::Da && x.size == 4)
        rl->d[static_cast<size_t>(x.op)].push_back(x.off);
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
    common::IndexedTable<Relset, RaN> rl;
    const std::array<Fd, 2> sf = {field_of(&diag::Span::b, FieldKind::Loc),
                                  field_of(&diag::Span::e, FieldKind::Loc)};
    bool ok = true;

    for (uint32_t i = 0; i < e->s1 - e->s0; i++)
        ok &= rel_rec(e, &rl[OwnArray::Sym],
                      i * static_cast<uint32_t>(sizeof(Sym)), &e->syms[i],
                      sym_schema(&e->syms[i]).range());
    for (uint32_t i = 0; i < e->t1 - e->t0; i++)
        ok &= rel_rec(e, &rl[OwnArray::Tag],
                      i * static_cast<uint32_t>(sizeof(Tag)), &e->tags[i],
                      tag_schema(&e->tags[i]).range());
    for (uint32_t i = 0; i < e->n1 - e->n0; i++) {
        ok &= rel_rec(e, &rl[OwnArray::Node],
                      i * static_cast<uint32_t>(sizeof(Node)), &e->nodes[i],
                      node_schema(&e->nodes[i]).range());
        ok &= rel_rec(e, &rl[OwnArray::Span],
                      i * static_cast<uint32_t>(sizeof(diag::Span)),
                      &e->spans[i], sf);
    }
    for (uint32_t i = 0; i < e->l1 - e->l0; i++)
        if (e->lk[i] != FieldKind::Imm && e->lk[i] != FieldKind::Dead)
            ok &= rel_one(e, &rl[OwnArray::List], i * 4,
                          {.off = 0, .size = 4, .kind = e->lk[i]}, e->lists[i]);
    const Schema attributes = attr_schema(), fields = field_schema();
    for (uint32_t i = 0; i < e->a1 - e->a0; i++)
        ok &= rel_rec(e, &rl[OwnArray::Attr],
                      i * static_cast<uint32_t>(sizeof(Attrs)), &e->attr[i],
                      attributes.range());
    for (uint32_t i = 0; i < e->nfpc; i += 2)
        for (uint32_t k = 0; k + 1 < e->fpc[i + 1]; k++) {
            uint32_t off = e->fpc[i] + k * static_cast<uint32_t>(sizeof(Field));
            ok &= rel_rec(e, &rl[OwnArray::Heap], off, h + off, fields.range());
        }
    for (uint32_t a = 0; a < RaN; a++) {
        Relset &set = rl[a];
        uint32_t total = 0;

        e->rel[a] = set.g.data(), e->nrel[a] = set.g.size();
        for (uint32_t k = 0; k < OwnDeltas; k++)
            e->dn[a][k] = total, total += set.d[k].size();
        e->dn[a][OwnDeltas] = total;
        e->dof[a] = static_cast<uint32_t *>(
            common::HeapAllocator::allocate((total + 1) * sizeof(uint32_t)));
        for (uint32_t k = 0; k < OwnDeltas; k++) {
            if (!set.d[k].empty())
                memcpy(e->dof[a] + e->dn[a][k], set.d[k].data(),
                       set.d[k].size() * sizeof(uint32_t));
            set.d[k].release();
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

        for (uint32_t k = 0; k < RaN; k++)
            b += e->nrel[k] * sizeof(Drrel) + e->dn[k][OwnDeltas] * 4;
        stat_add(dr_mem, b);
        stat_add(st_bytes, b);
        if (!ok)
            stat_add(st_fail[static_cast<size_t>(ReplayFailure::Unmapped)], 1);
        stat_add(tk_close, ticks() - t0);
        uint8_t state = 3;
        if (ok)
            state = 2;
        e->rst.store(state, std::memory_order_release);
        return ok;
    }
    return false;
}

/* apply the relocations of array a to its copy at base */
static void rel_apply(const Trx *x, void *records, OwnArray a)
{
    char *base = static_cast<char *>(records);
    const struct Drrec *r = x->r;
    std::array<const int64_t, 8> d = {x->ds, x->dt, x->dn, x->dl,
                                      x->di, x->df, x->dr, x->da};
    const Drrel *rl = x->e->rel[a];
    uint32_t n = x->e->nrel[a];
    const uint32_t *dof = x->e->dof[a];
    const auto &dn = x->e->dn[a];

    for (uint32_t k = 0; k < OwnDeltas; k++) {
        auto dk = static_cast<uint32_t>(d[k]);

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
        case RelocationOp::Zero:
            v = 0;
            break;
        case RelocationOp::W:
            v = r->slot[q->wk][q->arg] - 1;
            break;
        case RelocationOp::W1:
            v = r->slot[q->wk][q->arg];
            break;
        case RelocationOp::Tyown:
            v = ast_qualified_type(
                r->tymap[q->arg],
                ast_type_qualifiers(static_cast<uint32_t>(v)));
            break;
        case RelocationOp::Tyw:
            v = ast_qualified_type(
                r->slot[WorldKind::Ty][q->arg] - 1,
                ast_type_qualifiers(static_cast<uint32_t>(v)));
            break;
        case RelocationOp::Tiown:
            v = r->tymap[q->arg];
            break;
        case RelocationOp::Tiw:
            v = r->slot[WorldKind::Ty][q->arg] - 1;
            break;
        default:
            v = static_cast<uint32_t>(
                v + static_cast<uint64_t>(d[static_cast<size_t>(q->op)]));
            break;
        }
        wrz(p, q->size, v);
    }
}

/* the locations of copied own records: + (B base - A base), 0 stays */
static void loc_move(uint32_t *loc, uint32_t by)
{
    if (*loc)
        *loc += by;
}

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
 * A lazy body the region kept, in B: its tokens are in the header cache entry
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
    loc_move(&b.loc, lb);
    loc_move(&b.plb, lb);
    loc_move(&b.ple, lb);
    loc_move(&b.z.base, lb);
    loc_move(&b.z.rloc, lb);
    return b;
}

/* a location of the region, or none */
static bool loc_is_own(const Drent *e, uint32_t loc)
{
    return !loc || loc - e->base <= e->span;
}

/* a lazy body's indices and locations map (lz_tr) */
static bool lz_ok(const Drent *e, const LazyFunction *a)
{
    return a->hc && !a->done && !a->ntk && a->sym >= e->s0 && a->sym < e->s1 &&
           a->wm >= e->s0 && a->wm <= e->s1 &&
           (!a->npsyms ||
            (a->psyms >= e->l0 && a->psyms + a->npsyms <= e->l1)) &&
           loc_is_own(e, a->loc) && loc_is_own(e, a->plb) &&
           loc_is_own(e, a->ple) && loc_is_own(e, a->z.base) &&
           loc_is_own(e, a->z.rloc);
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
        fail |= fail_bit(ReplayFailure::Diag);
    if (c->npack != r->npack0)
        fail |= fail_bit(ReplayFailure::Pragma);
    if (c->nlzt != r->lzt0 || c->nlzs != r->lzs0)
        fail |= fail_bit(
            ReplayFailure::
                Lazy); /* (a body kept as tokens of its own: not replayed) */
    for (uint32_t i = all ? r->lzf0 : r->lzseen; i < c->nlzf;
         i++) /* (early: only the new ones) */
        if (!c->lzf[i].hc || c->lzf[i].done)
            fail |= fail_bit(ReplayFailure::Lazy);
    r->lzseen = c->nlzf;
    if (c->nlabel != r->lb0)
        fail |= fail_bit(ReplayFailure::Label);
    if (c->nasm != r->as0 || c->ntlasm != r->tla0)
        fail |= fail_bit(ReplayFailure::Asm);
    if (all && r->cplx0 != c->cplx.items)
        fail |= fail_bit(ReplayFailure::Cplx);
    if (c->pweak.size() != r->pw0)
        fail |= fail_bit(ReplayFailure::Weak);
    if (c->may_alias_count != r->ma0)
        fail |= fail_bit(
            ReplayFailure::Pragma); /* (may_alias: codegen reads the count) */
    return fail;
}

/* a recording that cannot publish any more (see own_fail): stopped at once, not at the region's end */
static void rec_doomed(Context *c, uint32_t fail)
{
    Drrec *r = c->dr;
    uint64_t tok = pp::token_count(c->p) - 1 - r->b;

    rec_stop(c);
    count(ReplayEvent::Nopub, tok);
    fail_count(fail, tok);
    never_note(r->he, r->ctr, r->pack, opt_sig(c->o),
               fail & (F_OWN | fail_bit(ReplayFailure::Gain)) ? NEVER_AFTER
                                                              : 1);
}

/* where each of a kind's W records is, by A index */
template <typename Record>
static void positions_fill(Drent *e, WorldKind kind,
                           const common::vector<Record> &records)
{
    auto &positions = e->positions[kind];

    e->nw[kind] = records.size();
    positions.reserve(records.size());
    for (uint32_t i = 0; i < records.size(); i++)
        positions.try_emplace(records[i].a, i);
}

/* the values of a record, 0 elsewhere, into a tag's content */
template <typename Record>
static void content_values_add(common::vector<char> *content,
                               const Record *record,
                               const ValueMask<Record> &mask)
{
    ValueMask<Record> values = {};

    memcpy(values.data(), record, sizeof(Record));
    for (size_t i = 0; i < mask.size(); i++)
        values[i] &= mask[i];
    memcpy(content->extend(sizeof(values)), values.data(), sizeof(values));
}

/* a record's fields into a tag's content: values, and of a reference whether there is one
   (a builtin type: which); locations are left out */
static void content_add(common::vector<char> *content, const Drrec *r,
                        const void *record, common::VspanRange<const Fd> fields)
{
    for (const auto &field : fields) {
        uint64_t v = rd(record, field);
        const auto narrow = static_cast<uint32_t>(v);

        switch (field.kind) {
        case FieldKind::Loc:
        case FieldKind::Shadow:
            continue;
        case FieldKind::Imm:
            break;
        case FieldKind::Type:
            if (ast_type_index(narrow) >= r->nty_bi)
                v = static_cast<uint64_t>(ast_type_qualifiers(narrow)) |
                    1ull << 40;
            break;
        case FieldKind::Tidx:
            if (narrow >= r->nty_bi)
                v = 1ull << 40;
            break;
        default:
            v = v ? 1ull << 41 : 0;
            break;
        }
        memcpy(content->extend(8), &v, 8);
    }
}

/* n list elements from l on hold `kind` (ext_ok: the list may be from before the region) */
static void list_mark(const Drent *e, bool *bad, uint32_t l, uint32_t n,
                      FieldKind kind, bool ext_ok)
{
    if (l < e->l0 || l + n > e->l1) {
        *bad |= n && l < e->l0 && !ext_ok;
        return;
    }
    for (auto &mark : common::vspan(e->lk + (l - e->l0), n)) {
        *bad |= mark != FieldKind::Imm && mark != kind;
        mark = kind;
    }
}

/* what stops an entry (0: the region is published) */
static uint32_t rec_publish(Context *c, uint64_t tok)
{
    Drrec *r = c->dr;
    uint32_t fail = 0;
    Trx x{};
    Schema f;
    common::vector<char> hp;
    size_t heap0 = r->heap0;
    common::vector<uint32_t> fpc;
    common::vector<Xrec> xs, xt, xa, xy;
    uint32_t ownty = 0;

    /* writes to W (and, with VCC_DRCHECK, to anything else older) */
    for (uint32_t i = 0; i < r->ws.size(); i++) {
        const Sym *a = &r->ws[i].s, *b = &c->syms[r->ws[i].a];
        Xrec w = {.w = i, .mask = 0, .u = {.s = *b}};

        if (!memcmp(a, b, sizeof(Sym)))
            continue;
        f = sym_schema(a);
        for (uint32_t k = 0; k < f.count; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (w.mask)
            xs.push_back(w);
    }
    for (uint32_t i = 0; i < r->wt.size(); i++) {
        const Wtag *a = &r->wt[i];
        const Tag *b = &c->types.tags[a->a];
        Xrec w = {.w = i, .mask = 0, .u = {.t = *b}};

        f = tag_schema(&a->t);
        for (uint32_t k = 0; k < f.count; k++)
            if (rd(&a->t, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (a->t.f != b->f)
            w.mask |= XF_F;
        else if (b->f && a->t.nfield &&
                 memcmp(r->wf.data() + a->fo, b->f,
                        a->t.nfield * sizeof(Field)))
            fail |= fail_bit(ReplayFailure::Tywrite);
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
            fail |= fail_bit(
                ReplayFailure::
                    Tywrite); /* (an interned type: its hash would change) */
            continue;
        }
        f = ty_schema(a);
        for (uint32_t k = 0; k < f.count; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        xy.push_back(w);
    }
    for (uint32_t i = 0; i < r->wa.size(); i++) {
        const Attrs *a = &r->wa[i].r, *b = &c->attr[r->wa[i].a];
        Xrec w = {.w = i, .mask = 0, .u = {.r = *b}};

        f = attr_schema();
        for (uint32_t k = 0; k < f.count; k++)
            if (rd(a, f[k]) != rd(b, f[k]))
                w.mask |= 1u << k;
        if (w.mask)
            xa.push_back(w);
    }
    for (const auto &item : r->wl)
        if (memcmp(r->wv.data() + item.vo, &c->lists[item.a],
                   item.n * sizeof(uint32_t)))
            fail |= fail_bit(ReplayFailure::Listwrite);
    if (dr_check) {
        for (uint32_t i = 1; i < r->s0; i++)
            if (memcmp(&r->ssym[i], &c->syms[i], sizeof(Sym)) &&
                !r->world.contains(world_key(WorldKind::Sym, i)))
                fail |= fail_bit(ReplayFailure::Unhooked);
        for (uint32_t i = 1; i < r->t0; i++)
            if (memcmp(&r->stag[i], &c->types.tags[i], sizeof(Tag)) &&
                !r->world.contains(world_key(WorldKind::Tag, i)))
                fail |= fail_bit(ReplayFailure::Unhooked);
        for (uint32_t i = 0; i < r->y0; i++)
            if (memcmp(&r->sty[i], &c->types.ty[i], sizeof(Ctype)) &&
                !r->world.contains(world_key(WorldKind::Ty, i)))
                fail |= fail_bit(ReplayFailure::Unhooked);
        for (uint32_t i = 1; i < r->a0; i++)
            if (memcmp(&r->sattr[i], &c->attr[i], sizeof(Attrs)) &&
                !r->world.contains(world_key(WorldKind::Attr, i)))
                fail |= fail_bit(ReplayFailure::Unhooked);
    }
    for (uint32_t i = r->tl0; i < c->ntoplevel; i++)
        if (c->toplevel[i] < r->s0)
            fail |= fail_bit(ReplayFailure::Extbind);
    if (fail) {
        xs.release(), xt.release(), xa.release(), xy.release();
        return fail;
    }

    /* the entry */
    auto *e = static_cast<Drent *>(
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
    positions_fill(e, WorldKind::Sym, r->ws);
    positions_fill(e, WorldKind::Tag, r->wt);
    positions_fill(e, WorldKind::Ty, r->wy);
    positions_fill(e, WorldKind::Attr, r->wa);
    positions_fill(e, WorldKind::Str, r->wst);
    positions_fill(e, WorldKind::List, r->wl);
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
            content_add(&cb, r, &w->t, tag_schema(&w->t).range());
            for (uint32_t j = 0; j < w->t.nfield && w->t.f; j++) {
                const Field *y = &r->wf[w->fo + j];

                content_values_add(&cb, y, vm_field);
                const std::array<Fd, 1> type = {
                    field_of(&Field::ty, FieldKind::Type)};
                content_add(&cb, r, y, type);
            }
            if (w->t.nenum) {
                uint32_t lp = world_position(r, WorldKind::List, w->t.enums);

                if (lp == UINT32_MAX)
                    ok = false;
                for (uint32_t j = 0; ok && j < r->wl[lp].n; j++) {
                    uint32_t sp = world_position(r, WorldKind::Sym,
                                                 r->wv[r->wl[lp].vo + j]);

                    if (sp == UINT32_MAX) {
                        ok = false;
                        break;
                    }
                    {
                        const Sym *y = &r->ws[sp].s;

                        if (y->kind != AstSymbolKind::Enumerator || y->attrs ||
                            y->body || y->next || y->ovl || y->psyms) {
                            ok =
                                false; /* (tag_known pairs only an enumerator's type) */
                            break;
                        }
                        content_values_add(&cb, y, vm_sym[0]);
                        content_add(&cb, r, y, sym_refs[0].range());
                    }
                }
            }
            if (ok) {
                w->k = tc_intern(cb.data(), cb.size());
            } else {
                w->k = {};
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
        e->wvp[i] =
            r->wv[i] ? world_position(r, WorldKind::Sym, r->wv[i]) : UINT32_MAX;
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
        if (o->op == LogOp::New) {
            if (o->a < e->y0 || now->kind == AstTypeKind::Function)
                fail |= fail_bit(ReplayFailure::Ops);
            f = ty_schema(now);
            tr_rec(&x, &e->fin[i], f.range(), o->a);
        } else if (o->op == LogOp::Func) {
            tr(&x, FieldKind::Type, o->t.base);
            for (uint32_t k = 0; k < o->t.n; k++)
                tr(&x, FieldKind::Type, e->opar[o->po + k]);
            if (o->a >= e->y0 &&
                (now->kind != AstTypeKind::Function ||
                 now->flags != o->t.flags || now->base != o->t.base ||
                 now->n != o->t.n || now->size != 1 || now->align != 4))
                fail |= fail_bit(ReplayFailure::Tymut);
        } else {
            Ctype t = o->t;

            if (t.kind == AstTypeKind::Function)
                fail |= fail_bit(ReplayFailure::Ops);
            f = ty_schema(&t);
            tr_rec(&x, &t, f.range(), o->a);
            if (o->a >= e->y0) {
                Ctype a = o->t, b = *now;

                if (!(a.flags & AstTypeFlagAligned))
                    a.canon = b.canon = 0;
                if (memcmp(&a, &b, sizeof(Ctype)))
                    fail |= fail_bit(ReplayFailure::Tymut);
            }
        }
    }
    if (ownty != e->y1 - e->y0)
        fail |= fail_bit(ReplayFailure::Ops);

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
    e->lk = static_cast<FieldKind *>(
        common::HeapAllocator::allocate_zeroed(e->l1 - e->l0 + 1));
    for (uint32_t i = 0; i < e->n1 - e->n0; i++) {
        Node *d = &e->nodes[i];

        switch (d->op) {
        case AstNodeKind::Call:
        case AstNodeKind::Builtin:
            list_mark(e, &x.bad, d->b, d->c, FieldKind::Node, false);
            break;
        case AstNodeKind::Block:
            list_mark(e, &x.bad, d->b, d->c, FieldKind::Node, false);
            if (d->aux)
                list_mark(e, &x.bad, d->a, d->aux, FieldKind::Sym, false);
            break;
        case AstNodeKind::BitintNumber:
            list_mark(e, &x.bad, d->a, d->b, FieldKind::Marked, false);
            break;
        case AstNodeKind::Initializer:
            if (d->aux == 1)
                for (uint32_t j = 0; j < d->c; j++) {
                    list_mark(e, &x.bad, d->b + j * 3, 2, FieldKind::Marked,
                              false);
                    list_mark(e, &x.bad, d->b + j * 3 + 2, 1, FieldKind::Node,
                              false);
                }
            else
                list_mark(e, &x.bad, d->b, d->c, FieldKind::Node, false);
            break;
        case AstNodeKind::For:
            list_mark(e, &x.bad, d->c, 2, FieldKind::Node, false);
            break;
        default:
            break;
        }
    }
    for (uint32_t i = 0; i < e->s1 - e->s0; i++) {
        const Sym *s = &c->syms[e->s0 + i];

        if (s->psyms) {
            const Ctype *t = &c->types.ty[ast_type_index(s->ty)];

            if (t->kind != AstTypeKind::Function)
                x.bad = true;
            else
                list_mark(e, &x.bad, s->psyms - 1, t->n, FieldKind::Sym, true);
        }
    }
    for (uint32_t i = 0; i < e->t1 - e->t0; i++) {
        const Tag *t = &c->types.tags[e->t0 + i];

        if (t->nenum)
            list_mark(e, &x.bad, t->enums, t->nenum, FieldKind::Sym, true);
    }
    for (uint32_t i = r->lzf0; i < c->nlzf;
         i++) /* (the lazy bodies' parameters) */
        if (c->lzf[i].npsyms)
            list_mark(e, &x.bad, c->lzf[i].psyms, c->lzf[i].npsyms,
                      FieldKind::Sym, false);
    for (auto &i : r->wt) /* (written ext tags: their new enum lists) */
        if (c->types.tags[i.a].nenum)
            list_mark(e, &x.bad, c->types.tags[i.a].enums,
                      c->types.tags[i.a].nenum, FieldKind::Sym, true);
    for (const auto &item : r->ws) {
        const Sym *s = &c->syms[item.a];

        if (s->psyms && s->psyms - 1 >= e->l0) {
            const Ctype *t = &c->types.ty[ast_type_index(s->ty)];

            if (t->kind != AstTypeKind::Function)
                x.bad = true;
            else
                list_mark(e, &x.bad, s->psyms - 1, t->n, FieldKind::Sym, true);
        }
    }
    for (uint32_t i = 0; i < e->l1 - e->l0; i++) {
        if (e->lk[i] == FieldKind::Marked)
            e->lk[i] = FieldKind::Imm;
        else if (e->lk[i] == FieldKind::Imm)
            e->lk[i] = FieldKind::Dead;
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
        f = sym_schema(&item.u.s);
        for (uint32_t k = 0; k < f.count; k++)
            if (item.mask & (1u << k))
                tr(&x,
                   f[k].kind == FieldKind::Shadow ? FieldKind::Bad : f[k].kind,
                   rd(&item.u.s, f[k]));
    }
    for (auto &item : xt) {
        Tag *t = &item.u.t;

        f = tag_schema(t);
        for (uint32_t k = 0; k < f.count; k++)
            if (item.mask & (1u << k))
                tr(&x, f[k].kind, rd(t, f[k]));
        if (item.mask & XF_F) {
            const Schema g = field_schema();
            uint32_t at = heap_piece(&hp, c, heap0, t->f,
                                     (t->nfield + 1) * sizeof(Field), &x.bad);

            for (uint32_t k = 0; k < t->nfield && t->f; k++) {
                Field q = t->f[k];

                tr_rec(&x, &q, g.range(), 0);
            }
            if (at) {
                fpc.push_back(at - 1);
                fpc.push_back(t->nfield + 1);
            }
            t->f = heap_offset_pointer<Field>(at);
        }
    }
    for (auto &item : xy) {
        f = ty_schema(&item.u.y);
        for (uint32_t k = 0; k < f.count; k++)
            if (item.mask & (1u << k))
                tr(&x,
                   f[k].kind == FieldKind::Self ? FieldKind::Bad : f[k].kind,
                   rd(&item.u.y, f[k]));
    }
    for (auto &item : xa) {
        f = attr_schema();
        for (uint32_t k = 0; k < f.count; k++)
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
    tr(&x, FieldKind::Loc, e->prevloc);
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
        fail |= fail_bit(ReplayFailure::Unmapped);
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
    for (uint32_t k = 0; k < RaN; k++)
        e->bytes += e->nrel[k] * sizeof(Drrel) + e->dn[k][OwnDeltas] * 4;
    for (const auto &positions : e->positions)
        e->bytes += positions.bucket_count() * positions.slot_size();
    if (!fail) {
        uint64_t m = std::atomic_fetch_add_explicit(&dr_mem, e->bytes,
                                                    std::memory_order_relaxed);

        if (m + e->bytes >
            std::atomic_load_explicit(&dr_max, std::memory_order_relaxed))
            fail |= fail_bit(ReplayFailure::Budget);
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
            fail |= fail_bit(ReplayFailure::Variants);
        else {
            std::atomic_store_explicit(&e->next, head,
                                       std::memory_order_relaxed);
            while (!std::atomic_compare_exchange_weak_explicit(
                &dr_tab[h], &head, e, std::memory_order_release,
                std::memory_order_acquire))
                std::atomic_store_explicit(&e->next, head,
                                           std::memory_order_relaxed);
            count(ReplayEvent::Pub, tok);
            stat_add(st_bytes, e->bytes);
            stat_add(st_ents, 1);
            return 0;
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
    for (uint32_t k = 0; k < RaN; k++)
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
    return fail;
}

/* the region's tokens save more than an entry costs (asked before one is built) */
static bool rec_pays(const Context *c, const Drrec *r, uint64_t tok)
{
    uint64_t lzt = 0;

    for (uint32_t i = r->lzf0; i < c->nlzf; i++)
        lzt += c->lzf[i].z.close - c->lzf[i].z.open + 1;
    return dr_pays(tok, lzt, w_count(r),
                   (c->nsym - r->s0) + (c->types.ntag - r->t0) +
                       (c->nnode - r->n0) + r->ops.size());
}

static void rec_close(Context *c, uint64_t endpos)
{
    Drrec *r = c->dr;
    const uint64_t tok = endpos - r->b;
    const Drent *chk = r->chk;

    rec_stop(c);
    if (chk) {
        r->chk = chk;
        drcheck(c);
        r->chk = {};
        return;
    }
    uint32_t fail = r->fail | own_fail(c, r, true);
    if (!fail && !dr_check && !rec_pays(c, r, tok))
        fail = fail_bit(ReplayFailure::Gain);
    if (!fail)
        fail = rec_publish(c, tok);
    if (!fail)
        return;
    count(ReplayEvent::Nopub, tok);
    fail_count(fail, tok);
    /* (what the region's own tokens do stops it every time: no second recording) */
    if (!(fail & (fail_bit(ReplayFailure::Budget) |
                  fail_bit(ReplayFailure::Variants))))
        never_note(r->he, r->ctr, r->pack, opt_sig(c->o),
                   fail & (F_OWN | fail_bit(ReplayFailure::Gain)) ? NEVER_AFTER
                                                                  : 1);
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

/* map W member a (kind k) to B's b; false on a conflict */
static bool pair_wp(Un *u, WorldKind k, uint32_t a, uint32_t b, bool *found,
                    bool push);

static bool pair_w(Un *u, WorldKind k, uint32_t a, uint32_t b, bool *found)
{
    return pair_wp(u, k, a, b, found, true);
}

static bool pair_wp(Un *u, WorldKind k, uint32_t a, uint32_t b, bool *found,
                    bool push)
{
    int64_t p = wfind(u->e, k, a);

    *found = p >= 0;
    if (p < 0)
        return true;
    uint32_t *s = &u->r->slot[k][p];
    if (*s)
        return *s - 1 == b;
    *s = b + 1;
    if (k <= WorldKind::Ty) {
        uint32_t lim = k == WorldKind::Sym   ? u->c->nsym
                       : k == WorldKind::Tag ? u->c->types.ntag
                                             : u->c->types.nty;
        uint32_t *st = u->r->stamp[k].data(); /* (validate: sized) */

        if (b >= lim)
            return false;
        if (st[b] == u->r->gen)
            return false; /* (two A records for one of B's) */
        st[b] = u->r->gen;
    }
    if (push && (k != WorldKind::Ty || !u->e->wy[p].intern))
        u->r->uw.push_back(static_cast<uint64_t>(k) << 32 |
                           static_cast<uint32_t>(p));
    return true;
}

static std::atomic<uint64_t> st_known;
static bool pair(Un *u, FieldKind k, uint64_t a64, uint64_t b64);

/* pair a record's references that tc_intern did not take as values (types not builtin, refs not 0) */
static bool refs_rest(Un *u, const void *a, const void *b,
                      common::VspanRange<const Fd> f)
{
    for (const auto &entry : f) {
        const FieldKind k = entry.kind;
        uint64_t v = 0;

        if (k == FieldKind::Imm || k == FieldKind::Loc ||
            k == FieldKind::Shadow)
            continue;
        v = rd(a, entry);
        if (k == FieldKind::Type
                ? ast_type_index(static_cast<uint32_t>(v)) < u->e->nty_bi
            : k == FieldKind::Tidx ? v < u->e->nty_bi
                                   : !v)
            continue;
        if (!pair(u, k, v, rd(b, entry)))
            return false;
    }
    return true;
}

/* map W member p (kind k) to B's b without comparing it (pair_wp with the position known) */
static bool slot_set(Un *u, WorldKind k, uint32_t p, uint32_t b)
{
    uint32_t *s = &u->r->slot[k][p], lim = 0, *st = {};

    if (*s)
        return *s - 1 == b;
    *s = b + 1;
    if (k == WorldKind::Sym) {
        lim = u->c->nsym;
    } else if (k == WorldKind::Tag) {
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

/* a W tag that B's tag b was already found equal to (tk): pair the references of it, its fields and enumerators */
static bool tag_known(Un *u, const Wtag *w, uint32_t b, bool *ok)
{
    Drrec *r = u->r;
    const Tag *bt = &u->c->types.tags[b];
    const Drent *e = u->e;
    Schema f;
    bool found = false;

    if (!w->k || b >= r->tk.size() || r->tk[b] != w->k)
        return false;
    stat_add(st_known, 1);
    *ok = false;
    if (bt->nfield != w->t.nfield || !bt->f != !w->t.f ||
        bt->nenum != w->t.nenum)
        return true; /* (cannot be: the same values) */
    f = tag_schema(&w->t);
    if (!refs_rest(u, &w->t, bt, f.range()))
        return true;
    for (uint32_t i = 0; i < w->t.nfield && w->t.f; i++) {
        AstQualifiedType a = e->wf[w->fo + i].ty;

        if (ast_type_index(a) >= e->nty_bi &&
            !pair(u, FieldKind::Type, a, bt->f[i].ty))
            return true;
    }
    if (w->t.nenum) {
        int64_t q = wfind(e, WorldKind::List, w->t.enums);
        const uint32_t *bl = &u->c->lists[bt->enums];

        if (q < 0 || bt->enums + bt->nenum > u->c->nlist ||
            !pair_wp(u, WorldKind::List, w->t.enums, bt->enums, &found, false))
            return true;
        const Wlist *l = &e->wl[q];
        for (uint32_t i = 0; i < l->n; i++) {
            uint32_t sp = e->wvp[l->vo + i];

            if (sp == UINT32_MAX || !slot_set(u, WorldKind::Sym, sp, bl[i]))
                return true;
            AstQualifiedType a =
                e->ws[sp].s.ty; /* (the rest of an enumerator: values, or 0) */
            if (ast_type_index(a) >= e->nty_bi &&
                !pair(u, FieldKind::Type, a, u->c->syms[bl[i]].ty))
                return true;
        }
    }
    *ok = true;
    return true;
}

static bool pair(Un *u, FieldKind k, uint64_t a64, uint64_t b64)
{
    const Drent *e = u->e;
    auto a = static_cast<uint32_t>(a64), b = static_cast<uint32_t>(b64);
    bool found = false;

    switch (k) {
    case FieldKind::Imm:
        return a64 == b64;
    case FieldKind::Loc:
    case FieldKind::Shadow:
    case FieldKind::Params:
    case FieldKind::Self:
        return true;
    case FieldKind::Node:
        return !a == !b;
    case FieldKind::Sym:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, WorldKind::Sym, a, b, &found))
            return false;
        return found || (a < e->nsym_bi && a == b);
    case FieldKind::Tag:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, WorldKind::Tag, a, b, &found))
            return false;
        return found || (a < e->ntag_bi && a == b);
    case FieldKind::Type:
        if (ast_type_qualifiers(a) != ast_type_qualifiers(b))
            return false;
        a = ast_type_index(a), b = ast_type_index(b);
        [[fallthrough]];
    case FieldKind::Tidx:
        if (a < e->nty_bi || b < e->nty_bi)
            return a == b;
        if (!pair_w(u, WorldKind::Ty, a, b, &found))
            return false;
        return found;
    case FieldKind::Attr:
        if (!a || !b)
            return a == b;
        return pair_w(u, WorldKind::Attr, a, b, &found) && found;
    case FieldKind::Str1:
        if (!a || !b)
            return a == b;
        a--, b--;
        [[fallthrough]];
    case FieldKind::Str:
        if (!a || !b)
            return a == b;
        if (!pair_w(u, WorldKind::Str, a, b, &found) || !found)
            return false;
        {
            const Wstr *w = &e->wst[wfind(e, WorldKind::Str, a)];
            const Cstr *s = &u->c->strs[b];

            return w->s.n == s->n && w->s.esz == s->esz &&
                   w->s.kind == s->kind &&
                   !memcmp(e->wb + w->bo, s->s,
                           static_cast<size_t>(s->n) * s->esz);
        }
    case FieldKind::List1:
        if (!a || !b)
            return a == b;
        a--, b--;
        [[fallthrough]];
    case FieldKind::List:
        return pair_w(u, WorldKind::List, a, b, &found) && found;
    default:
        return false;
    }
}

static uint32_t ty_vx(const Ctype *t)
{
    return (t->flags & AstTypeFlagVla ? 1 : 0) |
           (t->flags & AstTypeFlagAtomic ? 2 : 0) |
           (is_tagkind(t->kind) ? 4 : 0) |
           (t->kind == AstTypeKind::Function ? 8 : 0) |
           (t->flags & AstTypeFlagAligned ? 16 : 0);
}

/* the mask of a schema's values, and its fields that a comparison follows */
template <typename Record>
static void vm_build(const Schema &schema, ValueMask<Record> *mask,
                     Schema *refs)
{
    for (const auto &field : schema.range()) {
        if (field.kind == FieldKind::Imm)
            memset(static_cast<char *>(static_cast<void *>(mask->data())) +
                       field.off,
                   0xff, field.size);
        else if (field.kind != FieldKind::Loc &&
                 field.kind != FieldKind::Shadow &&
                 field.kind != FieldKind::Params &&
                 field.kind != FieldKind::Self)
            refs->add(field);
    }
}

static void vm_init()
{
    Sym s = {.name = 0};
    Schema field_refs; /* (un_field: the type) */

    vm_build<Sym>(sym_schema(&s), &vm_sym[0], &sym_refs[0]);
    s.kind = AstSymbolKind::NamespaceTag;
    vm_build<Sym>(sym_schema(&s), &vm_sym[1], &sym_refs[1]);
    vm_build<Field>(field_schema(), &vm_field, &field_refs);
    for (uint32_t v = 0; v < TyVariants; v++) {
        Ctype y{};

        if ((v & 4) && (v & 8))
            continue;
        if (v & 4) {
            y.kind = AstTypeKind::Struct;
        } else if (v & 8) {
            y.kind = AstTypeKind::Function;
        } else {
            y.kind = AstTypeKind::Array;
        }
        y.flags = (v & 1 ? AstTypeFlagVla : 0) |
                  (v & 2 ? AstTypeFlagAtomic : 0) |
                  (v & 16 ? AstTypeFlagAligned : 0);
        vm_build<Ctype>(ty_schema(&y), &vm_ty[v], &ty_refs[v]);
    }
}

/* a and b have the same values */
template <typename Record>
static bool vm_eq(const Record *a, const Record *b,
                  const ValueMask<Record> &mask)
{
    ValueMask<Record> x = {}, y = {};
    uint64_t d = 0;

    memcpy(x.data(), a, sizeof(Record));
    memcpy(y.data(), b, sizeof(Record));
    for (size_t i = 0; i < mask.size(); i++)
        d |= (x[i] ^ y[i]) & mask[i];
    return !d;
}

/* a's references pair with b's */
static bool un_refs(Un *u, const void *a, const void *b, const Schema &refs)
{
    for (const auto &field : refs.range()) {
        const uint64_t av = rd(a, field), bv = rd(b, field);

        /* (0, 0: equal for every kind here) */
        if ((av | bv) && !pair(u, field.kind, av, bv))
            return false;
    }
    return true;
}

static bool un_sym(Un *u, const Sym *a, const Sym *b)
{
    const size_t variant = a->kind == AstSymbolKind::NamespaceTag;

    return vm_eq(a, b, vm_sym[variant]) && un_refs(u, a, b, sym_refs[variant]);
}

static bool un_field(Un *u, const Field *a, const Field *b)
{
    return vm_eq(a, b, vm_field) && pair(u, FieldKind::Type, a->ty, b->ty);
}

static bool un_ty(Un *u, const Ctype *a, const Ctype *b)
{
    const uint32_t variant = ty_vx(a);

    return vm_eq(a, b, vm_ty[variant]) && un_refs(u, a, b, ty_refs[variant]);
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

static bool unify_one(Un *u, WorldKind k, uint32_t p)
{
    const Drent *e = u->e;
    Context *c = u->c;
    uint32_t b = u->r->slot[k][p] - 1;
    Schema f;

    switch (k) {
    case WorldKind::Sym: {
        return un_sym(u, &e->ws[p].s, &c->syms[b]);
    }
    case WorldKind::Tag: {
        const Wtag *w = &e->wt[p];
        const Tag *bt = &c->types.tags[b];
        bool ok = false;

        if (tag_known(u, w, b, &ok))
            return ok;
        if (w->k)
            u->r->tdone.push_back(
                static_cast<uint64_t>(p) << 32 |
                b); /* (compared in full: remembered if the try succeeds) */

        f = tag_schema(&w->t);
        if (!un_rec(u, &w->t, bt, f.range()))
            return false;
        if (!w->t.f != !bt->f)
            return false;
        for (uint32_t i = 0; i < w->t.nfield && w->t.f; i++)
            if (!un_field(u, &e->wf[w->fo + i], &bt->f[i]))
                return false;
        return true;
    }
    case WorldKind::Ty: {
        const Wty *w = &e->wy[p];
        const Ctype *bt = &c->types.ty[b];

        if (!un_ty(u, &w->t, bt))
            return false;
        if (!(w->t.flags & AstTypeFlagAligned) &&
            (w->t.canon != w->a || bt->canon != b))
            return false;
        if (w->t.kind == AstTypeKind::Function)
            for (uint32_t i = 0; i < w->t.n; i++)
                if (!pair(u, FieldKind::Type, e->wp[w->po + i],
                          c->types.params[bt->aux + i]))
                    return false;
        return true;
    }
    case WorldKind::Attr:
        f = attr_schema();
        return un_rec(u, &e->wa[p].r, &c->attr[b], f.range());
    case WorldKind::List: {
        const Wlist *w = &e->wl[p];

        if (b + w->n > c->nlist)
            return false;
        for (uint32_t i = 0; i < w->n; i++)
            if (!pair(u, FieldKind::Sym, e->wv[w->vo + i], c->lists[b + i]))
                return false;
        return true;
    }
    case WorldKind::Str: /* (compared where it is paired) */
        break;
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
    for (uint32_t k = 0; k < WnCount; k++)
        ensure(&r->slot[k], e->nw[k] + 1, true);
    ensure(&r->stamp[WorldKind::Sym], c->nsym + 1, false);
    ensure(&r->stamp[WorldKind::Tag], c->types.ntag + 1, false);
    ensure(&r->stamp[WorldKind::Ty], c->types.nty + 1, false);
    r->uw.clear();
    r->tdone.clear();
    /* first the bindings themselves (bound or not, kind, flags): most variants that fail, fail here */
    for (const auto &entry : common::vspan(e->rd, e->nrd)) {
        const Drread *d = &entry;
        uint32_t b = scope_get(d->ns ? c->tdir.data() : c->odir.data(), d->id);

        if (!d->s != !b ||
            (b && (c->syms[b].kind != d->kind || c->syms[b].flags != d->flags)))
            return false;
    }
    for (const auto &entry : common::vspan(e->rd, e->nrd)) {
        const Drread *d = &entry;
        uint32_t b = scope_get(d->ns ? c->tdir.data() : c->odir.data(), d->id);

        if (!pair(&u, FieldKind::Sym, d->s, b))
            return false;
        while (!r->uw.empty()) {
            uint64_t x = r->uw.back();
            r->uw.pop_back();

            if (!unify_one(&u, static_cast<WorldKind>(x >> 32),
                           static_cast<uint32_t>(x)))
                return false;
        }
    }
    /* every member of W reached (types from interning: set by the log) */
    for (uint32_t k = 0; k < WnCount; k++)
        for (uint32_t i = 0; i < e->nw[k]; i++)
            if (!r->slot[k][i] &&
                !(k == static_cast<uint32_t>(WorldKind::Ty) && e->wy[i].intern))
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
             .heap_b = {}};
    uint32_t ty0 = c->types.nty, lb = base_b - e->base;
    Schema f;

    ensure(&r->tymap, e->y1 - e->y0 + 1, false);
    /* 1. the type log */
    for (const auto &entry : common::vspan(e->ops, e->nops)) {
        const Drop *o = &entry;
        uint32_t b = 0;

        if (o->op == LogOp::New) {
            b = type_new(c, o->t.kind);
        } else if (o->op == LogOp::Func) {
            r->tpar.resize_for_overwrite(o->t.n);
            for (uint32_t k = 0; k < o->t.n; k++)
                r->tpar[k] = static_cast<AstQualifiedType>(
                    tr(&x, FieldKind::Type, e->opar[o->po + k]));
            b = ast_type_index(type_function(
                c,
                static_cast<AstQualifiedType>(
                    tr(&x, FieldKind::Type, o->t.base)),
                r->tpar.data(), o->t.n, o->t.flags | o->t.ext << 8));
        } else {
            Ctype t = o->t;

            f = ty_schema(&t);
            tr_rec(&x, &t, f.range(), 0);
            b = type_intern(c, &t);
        }
        if (o->a >= e->y0) {
            r->tymap[o->a - e->y0] = b;
        } else if (o->a < e->nty_bi) {
            if (b != o->a) {
                VBUG("vcc: VCC_DR: type log gives another builtin type (bug)");
            }
        } else {
            int64_t p = wfind(e, WorldKind::Ty, o->a);
            uint32_t *s = &r->slot[WorldKind::Ty][p];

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
        rel_apply(&x, to, OwnArray::Sym);
        for (uint32_t i = 0; i < ns; i++) {
            loc_move(&to[i].loc, lb);
            loc_move(&to[i].plb, lb);
            loc_move(&to[i].ple, lb);
        }
    }
    {
        uint32_t nt = e->t1 - e->t0;
        Tag *to = &c->types.tags[c->types.ntag];

        if (e->nheap) {
            x.heap_b = static_cast<char *>(heap_allocate(c, e->nheap + 16));
            x.heap_b += -heap_offset_value(x.heap_b) & 15;
            memcpy(x.heap_b, e->heap, e->nheap);
            rel_apply(&x, x.heap_b, OwnArray::Heap);
            for (uint32_t i = 0; i < e->nfpc; i += 2) {
                auto *ff = heap_object<Field>(x.heap_b + e->fpc[i]);

                for (uint32_t k = 0; k + 1 < e->fpc[i + 1]; k++)
                    loc_move(&ff[k].loc, lb);
            }
        }
        memcpy(to, e->tags, nt * sizeof(Tag));
        rel_apply(&x, to, OwnArray::Tag);
        for (uint32_t i = 0; i < nt; i++) {
            loc_move(&to[i].loc, lb);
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
        rel_apply(&x, to, OwnArray::Node);
        for (uint32_t i = 0; i < nn; i++) {
            loc_move(&to[i].loc, lb);
            loc_move(&sp[i].b, lb);
            loc_move(&sp[i].e, lb);
        }
    }
    {
        uint32_t nl = e->l1 - e->l0, *to = &c->lists[c->nlist];

        memcpy(to, e->lists, nl * sizeof(uint32_t));
        rel_apply(&x, to, OwnArray::List);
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
        rel_apply(&x, to, OwnArray::Attr);
    }
    /* 3. the final content of the region's records and enums (and its other cc_type_new types) */
    for (uint32_t i = 0; i < e->nops; i++)
        if (e->ops[i].op == LogOp::New) {
            uint32_t b = r->tymap[e->ops[i].a - e->y0];
            Ctype t = e->fin[i];

            f = ty_schema(&t);
            tr_rec(&x, &t, f.range(), b);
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
        Sym *b = &c->syms[r->slot[WorldKind::Sym][w->w] - 1];

        f = sym_schema(&w->u.s);
        for (uint32_t k = 0; k < f.count; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.s, f[k])));
    }
    for (const auto &entry : common::vspan(e->xt, e->nxt)) {
        const Xrec *w = &entry;
        Tag *b = &c->types.tags[r->slot[WorldKind::Tag][w->w] - 1];

        tk_set(r, r->slot[WorldKind::Tag][w->w] - 1, {});
        f = tag_schema(&w->u.t);
        for (uint32_t k = 0; k < f.count; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.t, f[k])));
        if (w->mask & XF_F) {
            if (w->u.t.f) {
                b->f = heap_object<Field>(x.heap_b +
                                          (heap_offset_value(w->u.t.f) - 1));
            } else {
                b->f = {};
            }
        }
    }
    for (const auto &entry : common::vspan(e->xy, e->nxy)) {
        const Xrec *w = &entry;
        Ctype *b = &c->types.ty[r->slot[WorldKind::Ty][w->w] - 1];

        f = ty_schema(&w->u.y);
        for (uint32_t k = 0; k < f.count; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.y, f[k])));
    }
    for (const auto &entry : common::vspan(e->xa, e->nxa)) {
        const Xrec *w = &entry;
        Attrs *b = &c->attr[r->slot[WorldKind::Attr][w->w] - 1];

        f = attr_schema();
        for (uint32_t k = 0; k < f.count; k++)
            if (w->mask & (1u << k))
                wr(b, f[k], tr(&x, f[k].kind, rd(&w->u.r, f[k])));
    }
    /* 5. file-scope bindings, toplevel, the last token */
    for (auto entry : common::vspan(e->bind, e->nbind))
        symbol_bind(c, static_cast<uint32_t>(entry + x.ds));
    for (auto entry : common::vspan(e->tl, e->ntl))
        c->toplevel[c->ntoplevel++] =
            static_cast<uint32_t>(tr(&x, FieldKind::Sym, entry));
    for (const auto &function : common::vspan(e->lz, e->nlz))
        c->lzf[c->nlzf++] = lz_tr(e, &function, x.ds, x.dl, lb, c->nlzt);
    if (e->nlz)
        lazy_body_replayed(common::vspan(e->lz, e->nlz));
    c->previous.loc = static_cast<uint32_t>(tr(&x, FieldKind::Loc, e->prevloc));
    c->previous.flags = e->prevflags;
}

/* ---------------- VCC_DRCHECK: replay against parse ---------------- */

static std::atomic<uint64_t> st_chk, st_chkbad;

static void chk_report(Context *c, const char *what, uint32_t i, uint32_t field,
                       uint64_t want, uint64_t got)
{
    const char *nm = "?";
    uint32_t nl = 1, line = 0, col = 0;

    if (std::atomic_fetch_add(&st_chkbad, 1) > 100000)
        return;
    pp::location_describe(c->p, c->previous.loc, &nm, &nl, &line, &col);
    fprintf(stderr,
            "drcheck: %.*s:%u: %s %u field %u: replay %#llx, parse %#llx\n",
            static_cast<int>(nl), nm, line, what, i, field,
            static_cast<unsigned long long>(want),
            static_cast<unsigned long long>(got));
}

static bool chk_count(Context *c, const char *what, uint64_t replay,
                      uint64_t parse)
{
    if (replay != parse)
        chk_report(c, what, 0, 0, replay, parse);
    return replay == parse;
}

static bool chk_rec(Context *c, Trx *x, const char *what, uint32_t i,
                    const void *a, const void *b, const Schema &f,
                    uint32_t self)
{
    for (uint32_t k = 0; k < f.count; k++) {
        uint64_t want = 0, got = 0;

        if (f[k].kind == FieldKind::Shadow)
            continue;
        if (f[k].kind == FieldKind::Self) {
            want = self;
        } else {
            want = tr(x, f[k].kind, rd(a, f[k]));
        }
        got = rd(b, f[k]);
        if (x->bad) {
            std::array<char, 64> w;

            snprintf(w.data(), w.size(), "unmapped %s.%u(kind %d)", what, k,
                     static_cast<int>(f[k].kind));
            chk_report(c, w.data(), i, 0, rd(a, f[k]), got);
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
             .heap_b = {}};
    Schema f;
    bool ok = true;

    stat_add(st_chk, 1);
    if (!chk_count(c, "count syms", e->s1 - e->s0, c->nsym - r->s0) ||
        !chk_count(c, "count tags", e->t1 - e->t0, c->types.ntag - r->t0) ||
        !chk_count(c, "count nodes", e->n1 - e->n0, c->nnode - r->n0) ||
        !chk_count(c, "count lists", e->l1 - e->l0, c->nlist - r->l0) ||
        !chk_count(c, "count ipool", e->i1 - e->i0, c->nipool - r->i0) ||
        !chk_count(c, "count fpool", e->f1 - e->f0, c->nfpool - r->f0) ||
        !chk_count(c, "count strs", e->r1 - e->r0, c->nstr - r->st0) ||
        !chk_count(c, "count attrs", e->a1 - e->a0, c->nattr - r->a0) ||
        !chk_count(c, "count ops", e->nops, r->ops.size()) ||
        !chk_count(c, "count toplevel", e->ntl, c->ntoplevel - r->tl0) ||
        !chk_count(c, "count lazy bodies", e->nlz, c->nlzf - r->lzf0))
        return;
    ensure(&r->tymap, e->y1 - e->y0 + 1, false);
    for (uint32_t i = 0; i < e->nops; i++) {
        const Drop *o = &e->ops[i];
        uint32_t b = r->ops[i].a;

        if (o->op != r->ops[i].op) {
            chk_report(c, "op kind", i, 0, static_cast<uint64_t>(o->op),
                       static_cast<uint64_t>(r->ops[i].op));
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
            int64_t p = wfind(e, WorldKind::Ty, o->a);
            uint32_t *sl = &r->slot[WorldKind::Ty][p];

            if (*sl && *sl - 1 != b) {
                chk_report(c, "op ext type", i, 0, *sl - 1, b);
                return;
            }
            *sl = b + 1;
        }
    }
    for (uint32_t i = 0; ok && i < e->s1 - e->s0; i++) {
        f = sym_schema(&e->syms[i]);
        ok = chk_rec(c, &x, "sym", r->s0 + i, &e->syms[i], &c->syms[r->s0 + i],
                     f, 0);
    }
    for (uint32_t i = 0; ok && i < e->t1 - e->t0; i++) {
        const Tag *a = &e->tags[i], *b = &c->types.tags[r->t0 + i];

        f = tag_schema(a);
        ok = chk_rec(c, &x, "tag", r->t0 + i, a, b, f, 0);
        if (ok && !a->f != !b->f) {
            chk_report(c, "tag f", r->t0 + i, 0, !!a->f, !!b->f);
            ok = false;
        }
        if (ok && a->f) {
            const auto *af =
                heap_object<Field>(e->heap + (heap_offset_value(a->f) - 1));

            f = field_schema();
            for (uint32_t k = 0; ok && k < a->nfield; k++)
                ok = chk_rec(c, &x, "field", k, &af[k], &b->f[k], f, 0);
        }
    }
    for (uint32_t i = 0; ok && i < e->n1 - e->n0; i++) {
        diag::Span sp = e->spans[i];

        f = node_schema(&e->nodes[i]);
        ok = chk_rec(c, &x, "node", r->n0 + i, &e->nodes[i],
                     &c->nodes[r->n0 + i], f, 0);
        if (ok && x.bad) {
            chk_report(c, "unmapped node", i, 0, 0, 0);
            ok = false;
        }
        if (ok && (static_cast<uint32_t>(tr(&x, FieldKind::Loc, sp.b)) !=
                       c->span[r->n0 + i].b ||
                   static_cast<uint32_t>(tr(&x, FieldKind::Loc, sp.e)) !=
                       c->span[r->n0 + i].e)) {
            chk_report(c, "span", r->n0 + i, 0, 0, 0);
            ok = false;
        }
    }
    for (uint32_t i = 0; ok && i < e->l1 - e->l0; i++) {
        uint32_t want =
            e->lk[i] == FieldKind::Imm || e->lk[i] == FieldKind::Dead
                ? e->lists[i]
                : static_cast<uint32_t>(tr(&x, e->lk[i], e->lists[i]));

        if (x.bad) {
            chk_report(c, "unmapped list elem", i,
                       static_cast<uint32_t>(e->lk[i]), e->lists[i],
                       c->lists[r->l0 + i]);
            ok = false;
            break;
        }
        if (e->lk[i] != FieldKind::Dead && want != c->lists[r->l0 + i]) {
            chk_report(c, "list", r->l0 + i, static_cast<uint32_t>(e->lk[i]),
                       want, c->lists[r->l0 + i]);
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
    f = attr_schema();
    for (uint32_t i = 0; ok && i < e->a1 - e->a0; i++)
        ok = chk_rec(c, &x, "attr", r->a0 + i, &e->attr[i], &c->attr[r->a0 + i],
                     f, 0);
    for (uint32_t i = 0; ok && i < e->nops; i++)
        if (e->ops[i].op == LogOp::New) {
            uint32_t b = r->tymap[e->ops[i].a - e->y0];

            f = ty_schema(&e->fin[i]);
            ok = chk_rec(c, &x, "type", b, &e->fin[i], &c->types.ty[b], f, b);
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
        if (static_cast<uint32_t>(tr(&x, FieldKind::Sym, e->tl[i])) !=
            c->toplevel[r->tl0 + i]) {
            chk_report(c, "toplevel", i, 0, tr(&x, FieldKind::Sym, e->tl[i]),
                       c->toplevel[r->tl0 + i]);
            ok = false;
        }
    for (uint32_t i = 0; ok && i < e->nxs; i++) {
        const Xrec *w = &e->xs[i];
        const Sym *b = &c->syms[r->slot[WorldKind::Sym][w->w] - 1];

        f = sym_schema(&w->u.s);
        for (uint32_t k = 0; ok && k < f.count; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.s, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "sym write",
                               r->slot[WorldKind::Sym][w->w] - 1, k, want,
                               rd(b, f[k]));
                    ok = false;
                }
            }
    }
    for (uint32_t i = 0; ok && i < e->nxt; i++) {
        const Xrec *w = &e->xt[i];
        const Tag *b = &c->types.tags[r->slot[WorldKind::Tag][w->w] - 1];

        f = tag_schema(&w->u.t);
        for (uint32_t k = 0; ok && k < f.count; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.t, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "tag write",
                               r->slot[WorldKind::Tag][w->w] - 1, k, want,
                               rd(b, f[k]));
                    ok = false;
                }
            }
    }
    for (uint32_t i = 0; ok && i < e->nxy; i++) {
        const Xrec *w = &e->xy[i];
        const Ctype *b = &c->types.ty[r->slot[WorldKind::Ty][w->w] - 1];

        f = ty_schema(&w->u.y);
        for (uint32_t k = 0; ok && k < f.count; k++)
            if (w->mask & (1u << k)) {
                uint64_t want = tr(&x, f[k].kind, rd(&w->u.y, f[k]));

                if (want != rd(b, f[k])) {
                    chk_report(c, "type write",
                               r->slot[WorldKind::Ty][w->w] - 1, k, want,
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
    const void *he = {};

    if (!r->open)
        return;
    if (c->ntk != 1) {
        rec_stop(c);
        count(ReplayEvent::Abandon, 0);
        return;
    }
    pos = pp::token_count(c->p) - 1;
    const pp::Hitreg *h = pp::hit_regions(c->p, &n);
    for (uint32_t i = n; i-- > 0 && h[i].b >= r->b;)
        if (h[i].b == r->b) {
            if (h[i].e == pos) {
                uint64_t t0 = ticks();

                rec_close(c, pos);
                stat_add(tk_close, ticks() - t0);
            } else {
                if (!r->chk)
                    never_note(r->he, r->ctr, r->pack, opt_sig(c->o), 1);
                rec_stop(c);
                count(ReplayEvent::Abandon, h[i].e - r->b);
            }
            return;
        }
    if (pp::hit_open_get(c->p, &b, &he, {}, {}, {}) && b == r->b)
        return; /* still in it */
    rec_stop(c);
    count(ReplayEvent::Abandon, 0);
}

/* after the declaration cache: replay a region starting at tk[0], or record it; true if replayed */
bool replay_boundary(Context *c)
{
    Drrec *r = c->dr;
    uint64_t pos = 0, b = 0;
    const void *he = {};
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
            count(ReplayEvent::Try, 0);
            {
                uint64_t t0 = ticks();
                bool ok = validate(c, e);

                stat_add(tk_val, ticks() - t0);
                if (!ok)
                    continue;
            }
            if (dr_mode == 1 && !rel_ready(e)) [[unlikely]]
                continue;
            count(ReplayEvent::Hit, e->ntok);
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
                stat_add(tk_apply, ticks() - t0);
            }
            pp::hit_skip(c->p, 0);
            token_fetch_out_of_line(c, &c->tk[0]);
            return true;
        }
        count(any ? ReplayEvent::Miss : ReplayEvent::Noent, 0);
    } else {
        count(
            ReplayEvent::Noskip,
            0); /* (and not recorded: an enclosing header being recorded changes the parse,
					   e.g. no lazy bodies from the header cache) */
        return false;
    }
    if (nvar >= DR_VARIANTS) {
        count(ReplayEvent::Never, 0);
        return false;
    }
    if (std::atomic_load_explicit(&dr_mem, std::memory_order_relaxed) >=
        std::atomic_load_explicit(&dr_max, std::memory_order_relaxed)) {
        count(
            ReplayEvent::Full,
            0); /* (the entries' budget is spent: a recording could not publish) */
        return false;
    }
    {
        const ReplayEvent why = never_record(he, ctr, pack, opt_sig(c->o));

        if (why != ReplayEvent::Open) {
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
    const Sym s = {.name = 0};
    const Tag t = {.nenum = 1};
    const Ctype y{};
    const Node x{};
    const std::array<Schema, 6> schemas = {sym_schema(&s), tag_schema(&t),
                                           field_schema(), ty_schema(&y),
                                           attr_schema(),  node_schema(&x)};

    for (const Schema &schema : schemas)
        for (const auto &field : schema.range())
            if (field.size > 8 || !field.size)
                VBUG("vcc: VCC_DR: a schema field is wider than 8 bytes (bug)");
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
    dr_check = !!getenv("VCC_DRCHECK");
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
    c->dr = {};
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
        count(ReplayEvent::Abandon, 0);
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
    c->dr = {};
    c->dr_on = 0;
}

/* a declaration-cache restore replaced the state: a recording in progress is void */
void replay_restored(Context *c)
{
    if (c->dr) /* (the tags are the snapshot's) */
        c->dr->tk.assign(c->dr->tk.size(), {});
    if (c->dr && c->dr->open) {
        c->dr->open = false; /* (the snapshot's tables are in place) */
        c->dr->chk = {};
        c->ptr_lo = 1;
        c->dr_on = 0;
        count(ReplayEvent::Abandon, 0);
    }
}

static unsigned long long stat_get(const std::atomic<uint64_t> &x)
{
    return x.load();
}
static double stat_millions(const std::atomic<uint64_t> &x)
{
    return static_cast<double>(x.load()) / 1e6;
}

void replay_statistics(char *buf, size_t n)
{

    if (dr_mode <= 0) {
        *buf = 0;
        return;
    }
    int k = snprintf(
        buf, n,
        "%s: recorded %llu: published %llu (%.1f M tok), not %llu (%.1f M), "
        "abandoned %llu; %llu entries, %.1f MB\n"
        "  at hits: no entry %llu, tried %llu variants, %s %llu (%.1f M tok), "
        "no valid variant %llu, no skip %llu,"
        " not recorded again %llu, first sight %llu, budget spent %llu",
        dr_mode == 1 ? "decl replay" : "decl replay (record only)",
        stat_get(st_n[ReplayEvent::Open]), stat_get(st_n[ReplayEvent::Pub]),
        stat_millions(st_tok[ReplayEvent::Pub]),
        stat_get(st_n[ReplayEvent::Nopub]),
        stat_millions(st_tok[ReplayEvent::Nopub]),
        stat_get(st_n[ReplayEvent::Abandon]), stat_get(st_ents),
        static_cast<double>(stat_get(st_bytes)) / (1 << 20),
        stat_get(st_n[ReplayEvent::Noent]), stat_get(st_n[ReplayEvent::Try]),
        dr_mode == 1 ? "replayed" : "valid", stat_get(st_n[ReplayEvent::Hit]),
        stat_millions(st_tok[ReplayEvent::Hit]),
        stat_get(st_n[ReplayEvent::Miss]), stat_get(st_n[ReplayEvent::Noskip]),
        stat_get(st_n[ReplayEvent::Never]), stat_get(st_n[ReplayEvent::First]),
        stat_get(st_n[ReplayEvent::Full]));
    if (k > 0 && static_cast<size_t>(k) + 96 < n)
        k += snprintf(buf + k, n - static_cast<size_t>(k),
                      "\n  tags known equal %llu; %llu tag contents, %.1f MB",
                      stat_get(st_known), stat_get(tc_n),
                      static_cast<double>(stat_get(tc_bytes)) / (1 << 20));
    if (k > 0 && static_cast<size_t>(k) + 96 < n)
        k += snprintf(buf + k, n - static_cast<size_t>(k),
                      "\n  ms (24 MHz ticks, all threads): validate %.0f, "
                      "apply %.0f, publish %.0f, W %.0f",
                      stat_get(tk_val) / 24e3, stat_get(tk_apply) / 24e3,
                      stat_get(tk_close) / 24e3, stat_get(tk_w) / 24e3);
    if (dr_check && dr_mode == 1 && k > 0 && static_cast<size_t>(k) + 64 < n)
        k += snprintf(buf + k, n - static_cast<size_t>(k),
                      "\n  drcheck: %llu regions compared, %llu mismatches",
                      stat_get(st_chk), stat_get(st_chkbad));
    if (k > 0 && static_cast<size_t>(k) + 32 < n)
        k +=
            snprintf(buf + k, n - static_cast<size_t>(k), "\n  not published:");
    for (uint32_t i = 0;
         i < FnCount && k > 0 && static_cast<size_t>(k) + 48 < n; i++)
        if (stat_get(st_fail[i]))
            k += snprintf(buf + k, n - static_cast<size_t>(k),
                          " %s %llu (%.1f M)", fname[i], stat_get(st_fail[i]),
                          stat_millions(st_failtok[i]));
}

} // namespace cc

} // extern "C++"
