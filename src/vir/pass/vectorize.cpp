/*
 * vectorize (doc/PLAN-vir-passes.md P6, the port of codegen/vir/vectorize.cpp, byte-reduction.cpp
 * and loop-constants.cpp): the loop vectorizer (RESEARCH-vectors.md 6; SPEC-vir.md 7.5), the
 * packed byte OR, and the loop constants made once in front of a loop.
 *
 * A loop it takes: innermost; the header H has two predecessors (P outside, the latch) and ends
 * in `brif icmp(u, n)` with u linear in the iteration and n invariant; the body is a chain of
 * blocks with one way in and one way out.  Every parameter of H is an induction (p + K each
 * iteration), a sum, a shifted value or an ordered reduction.  The instructions are pure, loads
 * or stores; a load or store of 4 or 8 bytes has a constant element-aligned stride.  Indexed reads
 * require proven separation from every written object; invariant reads must be unreachable by
 * the loop's stores.
 *
 * What it builds, in front of the loop, which stays as it is and runs what is left:
 *
 *   P:    ...  br VPRE
 *   VPRE: d = the iterations' span (n - u at entry), in 64 bits
 *         brif d >= 4*|step|, VPH, J
 *   VPH:  nv = trip count & ~3; the invariants' splats
 *   VB(cnt, the inductions, the sums' lanes):
 *         the body on four lanes; cnt -= 4; brif cnt != 0, VB, VX
 *   VX:   the sums folded;  br J
 *   J(the values of H's parameters after 0 or nv iterations):  br H
 *
 * The targets of a `brif` take no parameters on VIR (C4), so an edge of a `brif` into VB or J
 * goes through a block of its own that passes the arguments; the pre-IR's `split` made the same
 * blocks after it.  For the same reason a latch that ends in `brif` reaches H through such a
 * block: the loop's shape is read through it (vectorize_back), so that the loops taken are the
 * pre-IR's.
 *
 * The vector body executes the loads and stores of whole iterations of the scalar loop, in the
 * scalar loop's order within an iteration, so it reads and writes nothing the program would not
 * (4.1, 4.2).  Two accesses of one symbol at a distance of 1-3 iterations are allowed only when
 * the earlier iteration's one is not a store read back, and comes first in the body (6.3).
 * Nothing is reassociated: float reductions consume extracted lanes in scalar order (4.5).
 *
 * A value of the loop is one of: invariant (INV), linear in the iteration (LIN: an induction and
 * what add, sub, mul by a constant and ext make of it), different in each lane (VEC), a
 * comparison (MASK), a sum's parameter (RED) or its update (REDUPD).  `exact` says the linear
 * form holds as integers (an i32 operation without nsw may wrap): addresses and the trip count
 * need it, lanes do not.
 *
 * How it edits: every loop of the function is looked at in the function as canon left it; what a
 * loop adds is staged at the end of the instruction array, outside every block, with its block in
 * f->scratch (the new blocks get the next block ids, in order).  At the end the editing layer
 * (vir/edit.h) gives the new blocks their staged instructions, parameters first, and rebuilds
 * each predecessor P that gained instructions or a new terminator; the loops' own instructions
 * are edited in place (loop constants' operands, a splat made in front).
 */
#include <bit>
#include <algorithm>
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include <array>
#include <utility>

namespace vir
{

namespace
{

enum class Kind : uint8_t {
    None,
    Inv,
    Lin,
    Vec,
    Mask,
    Red,
    Redupd,
    Bad,
    W32, /* an i64 that is an i32 lane widened (ext, or a select of such): only its trunc is a lane */
    Scalar,
    Carry,
    Fold
};
enum class Object : uint8_t { None, Sym, Ptr };
enum class Mode { Entry, Body, T0 };

struct Info {
    Kind kind;
    uint8_t is_exact;
    Object has_object;
    uint8_t
        is_unsigned; /* an i32 whose form is its unsigned value (zero-extends; a signed operation on it is not exact) */
    uint16_t use_count; /* uses by the loop's instructions and terminators */
    int64_t step;       /* what one iteration adds */
    uint32_t object_value,
        term_value; /* the object addressed (a symbol ref, a pointer value); an invariant term */
    int64_t term_factor, constant; /* ... its factor; the constant term */
    uint32_t entry_value, body_value, first_lane_value,
        lanes; /* its value at entry (in VPRE), in the vector body or VPH, at t = 0 (in VPH), its lanes */
};

struct Access {
    uint32_t insn, position;
    bool store;
};
struct Reduction {
    uint32_t parameter, update, operand, accumulator, accumulator_next;
};
/* a parameter of a new block: its operand per predecessor (VB: VPH, VB; J: VPRE, VX, VPH) */
struct NewParameter {
    uint32_t value, block;
    std::array<uint32_t, 3> operands;
};
/* a new block's terminator before its edges are made: br x, or brif x, y, z */
struct NewTerminator {
    vir::Op op;
    uint32_t x, y, z;
};

constexpr uint32_t MAX_NEW_PARAMETERS = 160;
constexpr uint32_t MAX_REPLACEMENTS = 1024;

/* the pass's arrays, kept from one function to the next on the thread (a pass does not allocate) */
struct Arrays {
    Info *infos;          /* per value; zero but for the values touched */
    uint32_t *touched;    /* the values whose record is set */
    uint8_t *in_loop;     /* per block */
    uint32_t *candidates; /* per block: the headers to look at */
    uint32_t *order;      /* per staged value: the staged values by block */
    uint32_t *
        replacement; /* pairs: a value of the loop, the splat in front that replaces it */
    uint32_t *block_order; /* per block: the blocks in their new order */
    vir::Block
        *blocks; /* per block: the blocks while they are put in that order */
    uint32_t *variables; /* -g: the variables a vectorized loop assigns */
};
thread_local Arrays vectorize_arrays;

void vectorize_arrays_init()
{
    Arrays *a = &vectorize_arrays;

    if (a->blocks) /* (the last reservation: a failed one is tried again) */
        return;
    a->infos = static_cast<Info *>(port::vreserve(
        static_cast<size_t>(VIR_MAX_INS) * sizeof(Info), "vir: vectorize"));
    a->touched = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(VIR_MAX_INS) * 4, "vir: vectorize"));
    a->in_loop = static_cast<uint8_t *>(
        port::vreserve(static_cast<size_t>(VIR_MAX_BLK), "vir: vectorize"));
    a->candidates = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(VIR_MAX_BLK) * 4, "vir: vectorize"));
    a->order = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(VIR_MAX_INS) * 4, "vir: vectorize"));
    a->replacement = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(MAX_REPLACEMENTS) * 8, "vir: vectorize"));
    a->block_order = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(VIR_MAX_BLK) * 4, "vir: vectorize"));
    a->variables = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(VIR_MAX_DEBUG_VALUE) * 4, "vir: vectorize"));
    a->blocks = static_cast<vir::Block *>(
        port::vreserve(static_cast<size_t>(VIR_MAX_BLK) * sizeof(vir::Block),
                       "vir: vectorize"));
}

/* an instruction's operands a, b, c and their records */
using OperandValues = std::array<uint32_t, 3>;
using Operands = std::array<Info *, 3>;

struct State {
    vir::Function *f;
    vir::PassContext *ctx;
    Info *infos;
    uint32_t
        value_count; /* the function's values before the pass: the records' range */
    uint32_t *
        block_of; /* per value (f->scratch): its block; VIR_BLOCK_NONE a constant */
    uint32_t *touched;
    uint32_t touched_count;
    bool out_of_memory;
    uint8_t *in_loop;                     /* per block: in the loop */
    std::array<uint32_t, 64> loop_blocks; /* the loop's blocks, H first */
    uint32_t loop_block_count;
    uint32_t header, predecessor, latch, exit, predecessor_index,
        latch_index; /* header, entry predecessor, latch, exit; their slots in H's predecessors */
    uint32_t test_block; /* ends in the exit test: the header, or the latch */
    bool bottom_tested; /* ... the latch: the body runs before the first test */
    bool x64;           /* the target is x86-64 */
    uint32_t preheader_block, vector_header_block, vector_body_block,
        vector_exit_block, join_block;
    std::array<Access, 64> accesses;
    uint32_t access_count;
    std::array<uint32_t, 64> gathers;
    uint32_t gather_count;
    std::array<uint32_t, 64> invariant_loads; /* loads taken as invariant */
    uint32_t invariant_load_count;
    std::array<Reduction, 8> reductions;
    uint32_t reduction_count;
    struct Fold {
        uint32_t p, next, acc, last, cur;
    };
    std::array<Fold, 8> fold;
    uint32_t nfold;
    struct Carry {
        uint32_t p, next, par, last;
        bool busy;
    };
    std::array<Carry, 8> carry;
    uint32_t ncarry;
    std::array<uint32_t, 32> ind, indb,
        indn; /* H's inductions; VB's parameter and its next value */
    std::array<bool, 32> ind_read; /* the vector body reads VB's parameter */
    uint32_t nind;
    std::array<int64_t, 32> indk; /* ... what an iteration adds */
    std::array<uint32_t, 8>
        one; /* steps that are values: the vector loop runs when each is 1 */
    uint32_t none;
    std::array<uint32_t, 4> stepv;
    std::array<int64_t, 4> stepc;
    uint32_t nstep; /* lanes 0, c, 2c, 3c (in VPH) */
    struct Check {
        uint32_t a, b;
    };
    std::array<Check, 8> chk;
    uint32_t
        nchk; /* pairs whose ranges must not meet (run time): an access's index, or 64 + an invariant load's */
    struct Wrap {
        uint32_t value;
        int64_t step;
    };
    std::array<Wrap, 8> wrap;
    uint32_t
        nwrap; /* u32 indexes taken as linear: the vector loop runs when none wraps in it */
    struct Pin {
        uint32_t a, par;
        bool rev;
        bool
            offset; /* par is the start plus the offset parameter, not a parameter */
    };
    std::array<Pin, 32> pin;
    uint32_t npin; /* per address: VB's pointer to its four elements */
    uint32_t
        offset_par; /* VB's byte offset of the vector iterations (0: no address uses it) */
    uint32_t nv_count; /* the elements the vector iterations cover */
    uint32_t
        unroll; /* vector iterations a trip of the vector loop may hold: 1 or 2 */
    uint32_t
        chunk; /* the count of elements is a multiple of this: vf * unroll */
    uint32_t trip;         /* the elements one trip of the vector loop covers */
    uint32_t first_staged; /* the first instruction this loop's rewrite made */
    bool unrolled;         /* the body is there twice */
    uint32_t vf, esz, lg;  /* lanes; a lane's bytes, their log2 */
    vir::Type ity, fty;    /* ... its integer and float types */
    uint32_t pos;
    const char *why; /* why not (NULL: so far, yes) */

    /* staging */
    uint32_t
        old_block_count; /* blocks before the pass; new ones count up from here */
    uint32_t next_block;
    std::array<NewParameter, MAX_NEW_PARAMETERS> parameters;
    uint32_t parameter_count;
    uint32_t *replacement;
    uint32_t replacement_count;
    uint32_t *
        terminator_override; /* per old block (context bs): a staged terminator, 0 none */
    uint32_t *loop_first,
        *loop_end; /* per old block (context bs): a vectorized loop's header:
                                        its new blocks [first, end), VIR_BLOCK_NONE none */
    uint32_t *
        edge_source; /* per new block (context bs): an edge's block: the block it leaves */

    auto loop_blocks_range() const
    {
        return common::vspan(loop_blocks.data(), loop_block_count);
    }
    auto fold_range()
    {
        return common::vspan(fold.data(), nfold);
    }
    const vir::Insn &insn(uint32_t v) const
    {
        return f->insns[v];
    }
};

bool vectorize_reject(State *S, const char *why)
{
    if (!S->why)
        S->why = why;
    return false;
}

uint32_t vectorize_reject_value(State *S, const char *why)
{
    vectorize_reject(S, why);
    return 0;
}

bool integer_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *in = &f->insns[v];

    if (in->op != vir::Op::Iconst)
        return false;
    if (in->type == vir::Type::I32) {
        *k = static_cast<int64_t>(static_cast<int32_t>(in->b));
    } else {
        *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                                  static_cast<uint64_t>(in->c) << 32);
    }
    return true;
}

/* the source location of value v (the run that holds it), as the editing layer finds it */
uint32_t location_of(const vir::Function *f, uint32_t v)
{
    uint32_t lo = 0, hi = f->location_count;

    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;

        if (f->locations[m].first <= v) {
            lo = m + 1;
        } else {
            hi = m;
        }
    }
    if (!lo)
        return 0;
    return f->locations[lo - 1].SourceLocation;
}

/* the predecessors of b (vir::cfg_build) */
uint32_t predecessor(const vir::Function *f, uint32_t b, uint32_t i)
{
    return f->extra[f->blocks[b].predecessor_first + i];
}

/* the value parameter p of block h gets from its predecessor q (whose br passes it) */
uint32_t incoming(const State *S, uint32_t p, uint32_t q)
{
    const vir::Function *f = S->f;
    uint32_t h = S->block_of[p], t = vir::block_terminator(f, q);

    return f->extra[f->insns[t].c + (p - f->blocks[h].first)];
}

/* b is an edge's own block: no parameters, a br alone, one predecessor; its target, or
   VIR_BLOCK_NONE */
uint32_t edge_block_target(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];

    if (k->parameter_count || k->insn_count != 1 || k->predecessor_count != 1)
        return VIR_BLOCK_NONE;
    const vir::Insn *t = &f->insns[k->first];
    if (t->op != vir::Op::Br)
        return VIR_BLOCK_NONE;
    return t->a;
}

/* a branch to b goes back to h: b is h, or an edge's block in front of it */
bool vectorize_back(const vir::Function *f, uint32_t b, uint32_t h)
{
    return b == h || edge_block_target(f, b) == h;
}

/* ---- the records ---- */

Info *info_touch(State *S, uint32_t v)
{
    S->touched[S->touched_count++] = v;
    return &S->infos[v];
}

/* v's record; a value from outside the loop gets one on first sight */
Info *info_get(State *S, uint32_t v)
{
    static thread_local Info bad;
    const vir::Function *f = S->f;
    Info *x = nullptr;

    if (v >= S->value_count) {
        bad = Info{.kind = Kind::Bad};
        return &bad;
    }
    x = &S->infos[v];
    if (x->kind != Kind::None)
        return x;
    uint32_t b = S->block_of[v];
    const vir::Insn *q = &f->insns[v];
    if (b != VIR_BLOCK_NONE &&
        S->in_loop
            [b]) { /* (used before it was classified: not in the chain's order) */
        bad = Info{.kind = Kind::Bad};
        return &bad;
    }
    info_touch(S, v);
    *x = Info{.kind = Kind::Inv, .is_exact = 1};
    if (b == VIR_BLOCK_NONE && q->op == vir::Op::Iconst) {
        if (q->type == vir::Type::I32) {
            x->constant = static_cast<int64_t>(static_cast<int32_t>(q->b));
        } else {
            x->constant =
                static_cast<int64_t>(static_cast<uint64_t>(q->b) |
                                     static_cast<uint64_t>(q->c) << 32);
        }
    } else if (b == VIR_BLOCK_NONE && q->op == vir::Op::Symaddr) {
        x->has_object = Object::Sym, x->object_value = q->a;
        x->constant = static_cast<int64_t>(static_cast<uint64_t>(q->b) |
                                           static_cast<uint64_t>(q->c) << 32);
    } else if (q->type == vir::Type::Ptr) {
        x->has_object = Object::Ptr, x->object_value = v;
    } else {
        x->term_value = v, x->term_factor = 1;
    }
    return x;
}

/* a constant */
bool info_is_constant(const Info *x)
{
    return x->kind == Kind::Inv && x->is_exact && !x->term_value &&
           x->has_object == Object::None;
}
bool info_is_linear(const Info *x)
{
    return x->kind == Kind::Inv || x->kind == Kind::Lin;
}
bool info_is_lane(const Info *x)
{
    return x->kind == Kind::Inv || x->kind == Kind::Lin ||
           x->kind == Kind::Vec || x->kind == Kind::Carry;
}

/* r = a + s*b as linear forms; false when it has no such form (two objects, two invariant terms) */
bool info_combine(Info *r, const Info *a, const Info *b, int s)
{
    r->step = static_cast<int64_t>(static_cast<uint64_t>(a->step) +
                                   static_cast<uint64_t>(s) *
                                       static_cast<uint64_t>(b->step));
    r->constant = static_cast<int64_t>(static_cast<uint64_t>(a->constant) +
                                       static_cast<uint64_t>(s) *
                                           static_cast<uint64_t>(b->constant));
    if (b->has_object != Object::None &&
        (a->has_object != Object::None || s < 0))
        return false;
    if (a->has_object != Object::None) {
        r->has_object = a->has_object, r->object_value = a->object_value;
    } else {
        r->has_object = b->has_object, r->object_value = b->object_value;
    }
    if (!a->term_value) {
        r->term_value = b->term_value, r->term_factor = s * b->term_factor;
    } else if (!b->term_value) {
        r->term_value = a->term_value, r->term_factor = a->term_factor;
    } else if (a->term_value == b->term_value) {
        r->term_value = a->term_value,
        r->term_factor = a->term_factor + s * b->term_factor;
        if (!r->term_factor)
            r->term_value = 0;
    } else {
        return false;
    }
    return true;
}

/* q is an invariant with no form of its own: itself as the term (a pointer keeps its object) */
void info_opaque_set(const State *S, uint32_t q, Info *r)
{
    Object ok = r->has_object;
    uint32_t ov = r->object_value;

    *r = Info{.kind = Kind::Inv,
              .is_exact = 1,
              .use_count = r->use_count,
              .term_value = q,
              .term_factor = 1};
    if (S->insn(q).type == vir::Type::Ptr) {
        if (ok != Object::None) {
            r->has_object = ok, r->object_value = ov;
        } else {
            r->has_object = Object::Ptr, r->object_value = q;
            r->term_value = 0, r->term_factor = 0;
        }
    }
}

/* whether ty is the type of a scalar that the loop's integer lanes hold */
bool is_integer_lane(const State *S, vir::Type ty)
{
    if (S->lg == 1) /* (16-bit lanes: the low half of either width) */
        return ty == vir::Type::I32 || ty == vir::Type::I64;
    return ty == S->ity;
}

/*
 * q is `m < w ? 0 : m - w` or `m >= w ? m - w : 0` with m a zero-extended 16-bit load and w
 * invariant (zlib's slide_hash): in 16-bit lanes a saturating subtraction.  Gives m and w.
 */
bool clamped_sub_match(State *S, uint32_t q, uint32_t *m, uint32_t *w)
{
    const vir::Function *f = S->f;
    vir::Insn in = f->insns[q];
    int64_t zero = 0;

    if (S->lg != 1 || in.op != vir::Op::Select)
        return false;
    vir::Insn test = f->insns[in.a];

    if (test.op != vir::Op::Icmp)
        return false;
    /* ult: the zero is the true arm; uge: the false one */
    uint32_t zero_arm = in.b, difference_arm = in.c;

    if ((test.flags & 15) == 9 /* uge */)
        std::swap(zero_arm, difference_arm);
    else if ((test.flags & 15) != 6 /* ult */)
        return false;
    if (!integer_constant(f, zero_arm, &zero) || zero)
        return false;
    vir::Insn difference = f->insns[difference_arm];
    /* an extension from 8 bits narrows the 16-bit lane: not this shape */
    if ((difference.op == vir::Op::Ext &&
         VIR_INSN_FLAG_WIDTH_LOG2(difference.flags) >= 1) ||
        difference.op == vir::Op::Trunc)
        difference = f->insns[difference.a];
    if (difference.op != vir::Op::Sub)
        return false;
    *m = test.a;
    *w = test.b;
    vir::Insn load = f->insns[*m];
    return difference.a == *m && difference.b == *w &&
           load.op == vir::Op::Load && load.type == vir::Type::I32 &&
           VIR_INSN_FLAG_WIDTH_LOG2(load.flags) == 1 &&
           !(load.flags & vir::VirInsnFlagMs) &&
           f->insns[*w].type == vir::Type::I32 &&
           info_get(S, *w)->kind == Kind::Inv;
}

/* the kind of an add, sub or ptradd */
void classify_additive(State *S, const vir::Insn &in, uint32_t q, Operands &o,
                       bool allinv, Info *r)
{
    if (info_is_linear(o[0]) && info_is_linear(o[1])) {
        int s = 1;
        if (in.op == vir::Op::Sub)
            s = -1;
        bool rep = info_combine(r, o[0], o[1], s);
        bool ex = rep && o[0]->is_exact && o[1]->is_exact &&
                  (in.type != vir::Type::I32 ||
                   ((in.flags & vir::VirInsnFlagNsw) && !o[0]->is_unsigned &&
                    !o[1]->is_unsigned));

        if (allinv) {
            r->kind = Kind::Inv;
        } else {
            r->kind = Kind::Lin;
        }
        r->is_exact = ex;
        if (allinv && !ex)
            info_opaque_set(S, q, r);
        else if (!ex && in.type != vir::Type::I32)
            r->kind = Kind::Bad;
    } else if (is_integer_lane(S, in.type) && info_is_lane(o[0]) &&
               info_is_lane(o[1])) {
        r->kind = Kind::Vec;
    } else {
        r->kind = Kind::Bad;
    }
}

/* the kind of a mul or shl */
void classify_multiplicative(State *S, const vir::Insn &in, uint32_t q,
                             Operands &o, bool allinv, Info *r)
{
    int kc = -1;
    if (info_is_constant(o[1])) {
        kc = 1;
    } else if (in.op == vir::Op::Mul && info_is_constant(o[0])) {
        kc = 0;
    }
    int64_t shift_limit =
        31; /* (an i32 shift has no nsw: linear lanes, no exact form) */
    if (in.type == vir::Type::I64)
        shift_limit = 63;

    if (kc >= 0 && info_is_linear(o[static_cast<size_t>(1 - kc)]) &&
        o[static_cast<size_t>(1 - kc)]->has_object == Object::None &&
        (in.op == vir::Op::Mul ||
         (o[1]->constant >= 0 && o[1]->constant < shift_limit))) {
        const Info *x = o[static_cast<size_t>(1 - kc)];
        uint64_t K = 0;
        if (in.op == vir::Op::Mul) {
            K = static_cast<uint64_t>(o[static_cast<size_t>(kc)]->constant);
        } else {
            K = 1ull << o[1]->constant;
        }
        Kind kind = Kind::Lin;
        if (allinv)
            kind = Kind::Inv;
        *r = Info{
            .kind = kind,
            .step = static_cast<int64_t>(static_cast<uint64_t>(x->step) * K),
            .term_value = x->term_value,
            .term_factor =
                static_cast<int64_t>(static_cast<uint64_t>(x->term_factor) * K),
            .constant =
                static_cast<int64_t>(static_cast<uint64_t>(x->constant) * K)};
        r->is_exact = x->is_exact &&
                      (in.type != vir::Type::I32 ||
                       ((in.flags & vir::VirInsnFlagNsw) && !x->is_unsigned));
        if (!r->term_factor)
            r->term_value = 0;
        if (allinv && !r->is_exact)
            info_opaque_set(S, q, r);
        else if (!r->is_exact && in.type != vir::Type::I32)
            r->kind = Kind::Bad;
    } else if (allinv) {
        info_opaque_set(S, q, r);
    } else if (in.op == vir::Op::Mul && in.type == vir::Type::I32 &&
               S->ity == vir::Type::I32 && info_is_lane(o[0]) &&
               info_is_lane(o[1])) {
        r->kind = Kind::Vec;
    } else {
        r->kind = Kind::Bad; /* (no multiply on 64-bit lanes) */
    }
}

/* the kind of an ext */
void classify_extension(State *S, const vir::Insn &in, uint32_t q,
                        const OperandValues &w, Operands &o, bool allinv,
                        Info *r)
{
    const vir::Function *f = S->f;
    bool from_i32 = VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 2 &&
                    in.type == vir::Type::I64 &&
                    f->insns[w[0]].type == vir::Type::I32;
    bool keeps_form = false; /* (the extension that keeps its form's value) */
    if (in.flags & vir::VirInsnFlagMs) {
        keeps_form = !o[0]->is_unsigned;
    } else {
        keeps_form = o[0]->is_unsigned;
    }

    if (from_i32 && info_is_linear(o[0]) && o[0]->is_exact && keeps_form) {
        *r = *o[0];
        r->use_count = 0,
        r->entry_value = r->body_value = r->first_lane_value = r->lanes = 0,
        r->is_unsigned = 0;
    } else if (allinv) {
        info_opaque_set(S, q, r);
    } else if (from_i32 && !(in.flags & vir::VirInsnFlagMs) &&
               o[0]->kind == Kind::Lin && o[0]->step > 0 &&
               o[0]->step <= (1 << 20) && S->nwrap < 8) {
        /* p[off + i] with unsigned off or i: linear while off + i stays below 2^32, which
           is tested before the vector loop.  Its term is itself, so that no other access
           is taken to be at a known distance */
        S->wrap[S->nwrap].value = w[0];
        S->wrap[S->nwrap++].step = o[0]->step;
        *r = Info{.kind = Kind::Lin,
                  .is_exact = 1,
                  .step = o[0]->step,
                  .term_value = q,
                  .term_factor = 1};
    } else if (S->lg == 1 && VIR_INSN_FLAG_WIDTH_LOG2(in.flags) >= 1 &&
               info_is_lane(o[0])) {
        r->kind = Kind::Vec; /* (the low half is kept) */
    } else if (from_i32 && S->ity == vir::Type::I32 && info_is_lane(o[0])) {
        r->kind = Kind::
            W32; /* (the walker selects int values as i64 and truncates) */
    } else {
        r->kind = Kind::Bad;
    }
}

/* the kind of a load; false: the loop is not vectorized */
bool classify_load(State *S, const vir::Insn &in, uint32_t q, Operands &o,
                   Info *r)
{
    if (vir::type_is_vector(in.type))
        return vectorize_reject(S, "a vector load");
    if (in.flags & vir::VirInsnFlagVol)
        return vectorize_reject(S, "a volatile load");
    if (!info_is_linear(o[0]) || !o[0]->is_exact ||
        o[0]->has_object == Object::None) {
        r->kind = Kind::Bad;
    } else if (o[0]->kind == Kind::Inv) {
        if (S->invariant_load_count == 64)
            return vectorize_reject(S, "too many invariant loads");
        S->invariant_loads[S->invariant_load_count++] = q;
        info_opaque_set(S, q, r);
    } else if (S->lg == 2 && VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 2 &&
               in.type == vir::Type::I64 &&
               (o[0]->step == 4 || o[0]->step == -4)) {
        if (S->access_count == 64)
            return vectorize_reject(S, "too many accesses");
        S->accesses[S->access_count++] =
            Access{.insn = q, .position = S->pos, .store = false};
        r->kind = Kind::W32;
    } else if (VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == S->lg &&
               (in.type == S->fty || is_integer_lane(S, in.type)) &&
               (o[0]->step && o[0]->step % S->esz == 0 &&
                o[0]->step >= -(1 << 20) && o[0]->step <= (1 << 20))) {
        if (S->access_count == 64)
            return vectorize_reject(S, "too many accesses");
        S->accesses[S->access_count++] =
            Access{.insn = q, .position = S->pos, .store = false};
        r->kind = Kind::Vec;
    } else {
        r->kind = Kind::Bad;
    }
    return true;
}

/* the kind of a store (it has no value); false: the loop is not vectorized */
bool classify_store(State *S, const vir::Insn &in, uint32_t q,
                    const OperandValues &w, Operands &o, Info *r)
{
    vir::Type vt = S->insn(w[1]).type;

    if (vir::type_is_vector(vt))
        return vectorize_reject(S, "a vector store");
    if (in.flags & vir::VirInsnFlagVol)
        return vectorize_reject(S, "a volatile store");
    if (!info_is_linear(o[0]) || !o[0]->is_exact ||
        o[0]->has_object == Object::None)
        return vectorize_reject(S,
                                "a store whose address is not base + linear");
    if (!o[0]->step || o[0]->step % S->esz || o[0]->step < -(1 << 20) ||
        o[0]->step > (1 << 20)) {
        if (o[0]->step)
            return vectorize_reject(
                S, "a store with a stride other than its size");
        return vectorize_reject(S, "a store to one address");
    }
    if (VIR_INSN_FLAG_WIDTH_LOG2(in.flags) != S->lg ||
        (vt != S->fty && !is_integer_lane(S, vt)))
        return vectorize_reject(
            S, "a store of another width than the loop's lanes");
    if (!info_is_lane(o[1]))
        return vectorize_reject(S, "a stored value that cannot be vectorized");
    if (S->access_count == 64)
        return vectorize_reject(S, "too many accesses");
    S->accesses[S->access_count++] =
        Access{.insn = q, .position = S->pos, .store = true};
    r->kind = Kind::Bad; /* (no value) */
    return true;
}

/* a lane kind for an operation that is all-invariant or else a lane when the test holds */
/* whether floating-point operations may go to lanes: not in a function that reads or sets the
   floating-point environment, where their order is part of the result (SPEC-vir 7.3) */
bool fp_lanes_allowed(const State *S)
{
    return !(S->f->flags & vir::VirFunctionFlagFenv);
}

void classify_lanewise(const State *S, uint32_t q, bool allinv, bool lane,
                       Info *r)
{
    if (allinv) {
        info_opaque_set(S, q, r);
    } else if (lane) {
        r->kind = Kind::Vec;
    } else {
        r->kind = Kind::Bad;
    }
}

/* instruction q of the loop: its kind.  false: the loop is not vectorized */
bool insn_classify(State *S, uint32_t q)
{
    const vir::Function *f = S->f;
    vir::Insn in = f->insns[q];
    const vir::OpcodeInfo *oi = &vir::opcode_info(in.op);
    OperandValues w = {in.a, in.b, in.c};
    Operands o = {nullptr, nullptr, nullptr};
    Info r = {.kind = Kind::None};
    bool allinv = true;
    uint32_t no = 0;

    for (size_t k = 0; k < 3; k++)
        if (vir::operand_kind_is_value(oi->operand_kinds[k])) {
            o[k] = info_get(S, w[k]);
            if (w[k] < S->value_count && o[k]->use_count < 0xffff)
                o[k]->use_count++;
            allinv = allinv && o[k]->kind == Kind::Inv;
            no++;
        }
    bool done = false;
    for (auto *entry : common::vspan(o.data(), no))
        if (entry->kind == Kind::Fold) {
            if (!(oi->effects & vir::VirEffectP))
                return vectorize_reject(
                    S, "an ordered reduction used by an effect");
            r.kind = Kind::Fold;
            done = true;
            break;
        }
    for (uint32_t i = 0; i < S->reduction_count && !done; i++)
        if (S->reductions[i].update == q) {
            if (!info_is_lane(info_get(S, S->reductions[i].operand)))
                return vectorize_reject(S, "a sum of what is not a lane");
            r.kind = Kind::Redupd;
            done = true;
        }
    if (!done) {
        switch (in.op) {
        case vir::Op::Add:
        case vir::Op::Sub:
        case vir::Op::Ptradd:
            classify_additive(S, in, q, o, allinv, &r);
            break;
        case vir::Op::Mul:
        case vir::Op::Shl:
            classify_multiplicative(S, in, q, o, allinv, &r);
            break;
        case vir::Op::And:
        case vir::Op::Or:
        case vir::Op::Xor:
        case vir::Op::Neg:
        case vir::Op::Not:
            classify_lanewise(S, q, allinv,
                              is_integer_lane(S, in.type) &&
                                  info_is_lane(o[0]) &&
                                  (no < 2 || info_is_lane(o[1])),
                              &r);
            break;
        case vir::Op::Ext:
            classify_extension(S, in, q, w, o, allinv, &r);
            break;
        case vir::Op::
            I2p: /* an address computed as an integer: its invariant term is the object */
            if (info_is_linear(o[0]) && o[0]->is_exact &&
                (o[0]->has_object != Object::None ||
                 (o[0]->term_value && o[0]->term_factor == 1))) {
                r = *o[0];
                r.use_count = 0,
                r.entry_value = r.body_value = r.first_lane_value = r.lanes = 0;
                if (r.has_object == Object::None)
                    r.has_object = Object::Ptr, r.object_value = r.term_value,
                    r.term_value = 0, r.term_factor = 0;
            } else if (allinv) {
                info_opaque_set(S, q, &r);
            } else {
                r.kind = Kind::Bad;
            }
            break;
        case vir::Op::Trunc:
            if (allinv)
                info_opaque_set(S, q, &r);
            else if (S->lg == 1 && o[0]->kind == Kind::Vec)
                r.kind = Kind::Vec;
            else if (o[0]->kind == Kind::Lin)
                r = Info{.kind = Kind::Lin,
                         .step = static_cast<int32_t>(o[0]->step)};
            else if (o[0]->kind == Kind::W32)
                r.kind = Kind::Vec;
            else
                r.kind = Kind::Bad;
            break;
        case vir::Op::Icmp: {
            /* (x86-64's lowering compares 4-byte lanes only: SSE2 has no pcmpeqq or pcmpgtq) */
            bool x64_wide_lanes = S->x64 && S->ity == vir::Type::I64;

            if (allinv)
                info_opaque_set(S, q, &r);
            else if (f->insns[w[0]].type == S->ity && !x64_wide_lanes &&
                     info_is_lane(o[0]) && info_is_lane(o[1]))
                r.kind = Kind::Mask;
            else
                r.kind = Kind::Bad;
            break;
        }
        case vir::Op::Fcmp:
            if (allinv)
                info_opaque_set(S, q, &r);
            else if (f->insns[w[0]].type == S->fty && info_is_lane(o[0]) &&
                     info_is_lane(o[1]))
                r.kind = Kind::Mask;
            else
                r.kind = Kind::Bad;
            break;
        case vir::Op::Select: {
            uint32_t m = 0, bound = 0;

            if (allinv)
                info_opaque_set(S, q, &r);
            else if (clamped_sub_match(S, q, &m, &bound))
                r.kind = Kind::Vec;
            else if (o[0]->kind == Kind::Mask &&
                     (in.type == S->ity || in.type == S->fty) &&
                     info_is_lane(o[1]) && info_is_lane(o[2]))
                r.kind = Kind::Vec;
            else if (o[0]->kind == Kind::Mask && in.type == vir::Type::I64 &&
                     S->ity == vir::Type::I32 &&
                     (o[1]->kind == Kind::W32 || info_is_constant(o[1])) &&
                     (o[2]->kind == Kind::W32 || info_is_constant(o[2])))
                r.kind = Kind::W32;
            else
                r.kind = Kind::Bad;
            break;
        }
        case vir::Op::Fadd:
        case vir::Op::Fsub:
        case vir::Op::Fmul:
        case vir::Op::Fdiv:
        case vir::Op::Fneg:
        case vir::Op::Fabs:
        case vir::Op::Fsqrt:
            classify_lanewise(S, q, allinv,
                              fp_lanes_allowed(S) && in.type == S->fty &&
                                  info_is_lane(o[0]) &&
                                  (no < 2 || info_is_lane(o[1])),
                              &r);
            break;
        case vir::Op::Fma:
            classify_lanewise(S, q, allinv,
                              fp_lanes_allowed(S) && in.type == S->fty &&
                                  info_is_lane(o[0]) && info_is_lane(o[1]) &&
                                  info_is_lane(o[2]),
                              &r);
            break;
        case vir::Op::S2f:
            classify_lanewise(
                S, q, allinv,
                fp_lanes_allowed(S) &&
                    ((in.type == S->fty && f->insns[w[0]].type == S->ity &&
                      info_is_lane(o[0])) ||
                     (in.type == vir::Type::F64 && S->fty == vir::Type::F64 &&
                      f->insns[w[0]].type == vir::Type::I32 &&
                      o[0]->kind == Kind::Lin && o[0]->is_exact &&
                      !o[0]->is_unsigned)),
                &r);
            break;
        case vir::Op::Sdiv:
        case vir::Op::Udiv:
        case vir::Op::Srem:
        case vir::Op::Urem:
        case vir::Op::Lshr:
        case vir::Op::Ashr:
        case vir::Op::Umulhi:
        case vir::Op::Smulhi:
        case vir::Op::Clz:
        case vir::Op::Ctz:
        case vir::Op::Popcnt:
        case vir::Op::Bswap:
        case vir::Op::U2f:
        case vir::Op::F2s:
        case vir::Op::F2u:
        case vir::Op::Fext:
        case vir::Op::Ftrunc:
        case vir::Op::Bitcast:
        case vir::Op::Psub:
        case vir::Op::P2i:
            classify_lanewise(S, q, allinv, false, &r);
            break;
        case vir::Op::Load:
            if (!classify_load(S, in, q, o, &r))
                return false;
            break;
        case vir::Op::Store:
            if (!classify_store(S, in, q, w, o, &r))
                return false;
            break;
        default:
            return vectorize_reject(
                S, "an instruction with effects (a call, a block copy, an "
                   "atomic)");
        }
        /* Expand pure address arithmetic lane by lane when it has no packed form. */
        if (r.kind == Kind::Bad &&
            (in.op == vir::Op::Add || in.op == vir::Op::Sub ||
             in.op == vir::Op::Mul || in.op == vir::Op::Shl ||
             in.op == vir::Op::Lshr || in.op == vir::Op::Ashr ||
             in.op == vir::Op::Ext || in.op == vir::Op::Trunc ||
             in.op == vir::Op::I2p || in.op == vir::Op::P2i ||
             in.op == vir::Op::Ptradd || in.op == vir::Op::And ||
             in.op == vir::Op::Or || in.op == vir::Op::Xor)) {
            bool ok = true;
            for (auto *entry : common::vspan(o.data(), no))
                ok = ok && (info_is_lane(entry) || entry->kind == Kind::W32 ||
                            entry->kind == Kind::Scalar);
            if (ok) {
                r.kind = Kind::Scalar;
                if (in.op == vir::Op::Add || in.op == vir::Op::Ptradd ||
                    in.op == vir::Op::Sub) {
                    if (o[0]->has_object != Object::None &&
                        o[1]->has_object == Object::None)
                        r.has_object = o[0]->has_object,
                        r.object_value = o[0]->object_value;
                    else if (in.op != vir::Op::Sub &&
                             o[1]->has_object != Object::None &&
                             o[0]->has_object == Object::None)
                        r.has_object = o[1]->has_object,
                        r.object_value = o[1]->object_value;
                } else if (in.op == vir::Op::I2p || in.op == vir::Op::P2i)
                    r.has_object = o[0]->has_object,
                    r.object_value = o[0]->object_value;
            }
        }
        if (in.op == vir::Op::Load && r.kind == Kind::Bad &&
            o[0]->kind == Kind::Scalar && o[0]->has_object != Object::None &&
            VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == S->lg &&
            (in.type == S->fty || in.type == S->ity)) {
            if (S->gather_count == 64)
                return vectorize_reject(S, "too many indexed reads");
            S->gathers[S->gather_count++] = q;
            r.kind = Kind::Vec;
        }
    }
    Info *x = info_touch(S, q);
    uint16_t nu = x->use_count;

    *x = r;
    x->use_count = nu;
    S->pos++;
    return true;
}

/* the ranges of x and y must be checked apart when the loop is entered (at most 8 pairs, as LLVM) */
bool range_pair_add(State *S, uint32_t x, uint32_t y)
{
    for (const auto &entry : common::vspan(S->chk.data(), S->nchk))
        if (entry.a == x && entry.b == y)
            return true;
    if (S->nchk == 8)
        return vectorize_reject(
            S, "more than 8 pairs of accesses to tell apart at run time");
    S->chk[S->nchk].a = x, S->chk[S->nchk++].b = y;
    return true;
}

/* the symbol (emitter ref) under address v when it is a symaddr plus offsets, else UINT32_MAX */
uint32_t address_symbol(const State *S, uint32_t v)
{
    const vir::Function *f = S->f;

    for (uint32_t budget = 16; budget; budget--) {
        const vir::Insn &in = f->insns[v];
        if (in.op == vir::Op::Symaddr)
            return in.a;
        if (in.op != vir::Op::Ptradd)
            return UINT32_MAX;
        v = in.a;
    }
    return UINT32_MAX;
}

/* whether symbols a and b (emitter refs, UINT32_MAX none) are different storage: two
   different symbols that each own their bytes (an alias or a weak symbol may not) */
bool symbols_distinct(const State *S, uint32_t a, uint32_t b)
{
    const vir::PassContext *ctx = S->ctx;

    return a != UINT32_MAX && b != UINT32_MAX && a != b &&
           ctx->symbol_owns_storage &&
           ctx->symbol_owns_storage(ctx->symbol_data, a) &&
           ctx->symbol_owns_storage(ctx->symbol_data, b);
}

/* the symbol of access insn q's address, UINT32_MAX none */
uint32_t access_symbol(const State *S, uint32_t q)
{
    return address_symbol(S, S->f->insns[q].a);
}

/* whether value v's computation in the loop reads memory (a load, at most budget values
   looked at; out of budget counts as yes) */
bool reads_memory(const State *S, uint32_t v, uint32_t *budget)
{
    vir::Function *f = S->f;
    vir::Insn *in = &f->insns[v];

    if (!(*budget)--)
        return true;
    if (in->op == vir::Op::Load || in->op == vir::Op::Call)
        return true;
    if (vir::opcode_is_constant(in->op) || in->op == vir::Op::Param)
        return false;
    vir::OperandIterator it;
    vir::operand_iterator_init(&it, f, in, false);
    for (uint32_t *w = nullptr; (w = vir::operand_iterator_next(&it));)
        if (reads_memory(S, *w, budget))
            return true;
    return false;
}

/* 6.3: every store against every other access.  One object (a symbol, or one pointer value) is
 * decided here by the distance; anything else by a range check when the loop is entered: two
 * different symbols too, since an alias or a weak symbol can name the same storage (SPEC-vir O2) */
bool dependences_check(State *S)
{
    const vir::Function *f = S->f;

    /* An indexed read has no range to check: the loop must store nothing */
    for (uint32_t i = 0; i < S->gather_count; i++)
        for (uint32_t j = 0; j < S->access_count; j++)
            if (S->accesses[j].store &&
                !symbols_distinct(S, access_symbol(S, S->gathers[i]),
                                  access_symbol(S, S->accesses[j].insn)))
                return vectorize_reject(
                    S, "an indexed read that may alias a store");
    for (uint32_t i = 0; i < S->invariant_load_count; i++) {
        /* An invariant load runs in the vector preheader, before the range check: an address
           read from memory a store may change can be one the scalar loop never loads */
        uint32_t budget = 64;
        bool address_read =
            reads_memory(S, f->insns[S->invariant_loads[i]].a, &budget);
        for (uint32_t j = 0; j < S->access_count; j++) {
            if (S->accesses[j].store && address_read)
                return vectorize_reject(
                    S,
                    "an invariant load whose address may change with a store");
            if (!S->accesses[j].store ||
                symbols_distinct(S, access_symbol(S, S->invariant_loads[i]),
                                 access_symbol(S, S->accesses[j].insn)))
                continue;
            if (!range_pair_add(S, j, 64 + i))
                return false;
        }
    }
    for (uint32_t i = 0; i < S->access_count; i++) {
        const Info *s = info_get(S, f->insns[S->accesses[i].insn].a);

        if (!S->accesses[i].store)
            continue;
        for (uint32_t j = 0; j < S->access_count; j++) {
            const Info *a = info_get(S, f->insns[S->accesses[j].insn].a);

            if (j == i || (S->accesses[j].store && j < i))
                continue;
            if (symbols_distinct(S, access_symbol(S, S->accesses[i].insn),
                                 access_symbol(S, S->accesses[j].insn)))
                continue; /* two symbols, each its own storage */
            if (a->has_object != s->has_object ||
                a->object_value != s->object_value) {
                /* (two symbols too: an alias or a weak symbol can name the same storage,
                   SPEC-vir O2) */
                if (!range_pair_add(S, i, j))
                    return false;
                continue;
            }
            if (a->step != s->step || a->term_value != s->term_value ||
                (a->term_value &&
                 a->term_factor !=
                     s->term_factor)) { /* no constant distance: their ranges */
                if (!range_pair_add(S, i, j))
                    return false;
                continue;
            }
            if ((s->constant - a->constant) % static_cast<int64_t>(S->esz))
                return vectorize_reject(
                    S, "two accesses of one array that overlap in part");
            if ((s->constant - a->constant) % s->step)
                continue; /* aligned elements in different residue classes of the stride */
            /* a touches the store's element d iterations later */
            int64_t d = (s->constant - a->constant) / s->step, g = d;
            if (d < 0)
                g = -d;
            if (!d || g >= static_cast<int64_t>(S->vf))
                continue;
            const Access *E = &S->accesses[j], *Lt = &S->accesses[i];
            if (d > 0)
                E = &S->accesses[i], Lt = &S->accesses[j];
            if (E->store && !Lt->store)
                return vectorize_reject(
                    S, "a value stored and read back 1-3 iterations later");
            if (E->position > Lt->position)
                return vectorize_reject(
                    S, "an access of a later iteration that comes first in the "
                       "body");
        }
    }
    return true;
}

/* ---- staging ---- */

/* a new instruction at the end of the array, in block b; 0 when the array is full */
uint32_t insn_append(State *S, uint32_t b, vir::Op op, vir::Type ty,
                     uint32_t fl, uint32_t a, uint32_t bb, uint32_t c)
{
    vir::Function *f = S->f;
    uint32_t v = f->insn_count;

    if (v >= VIR_MAX_INS) {
        S->out_of_memory = true;
        return vectorize_reject_value(S, "the function is too large");
    }
    f->insns[v] = vir::Insn{.op = op,
                            .type = ty,
                            .flags = static_cast<uint16_t>(fl),
                            .a = a,
                            .b = bb,
                            .c = c};
    S->block_of[v] = b;
    f->insn_count = v + 1;
    return v;
}

/* the integer k of type ty, made in block b (canon moves it to the constants) */
uint32_t constant_integer(State *S, uint32_t b, vir::Type ty, int64_t k)
{
    auto u = static_cast<uint64_t>(k);
    uint32_t hi = 0;

    if (ty != vir::Type::I32)
        hi = static_cast<uint32_t>(u >> 32);
    return insn_append(S, b, vir::Op::Iconst, ty, 0, 0,
                       static_cast<uint32_t>(u), hi);
}

/* a parameter of new block b with its operands per predecessor */
uint32_t parameter_new(State *S, uint32_t b, vir::Type ty, uint32_t x0,
                       uint32_t x1, uint32_t x2)
{
    if (S->parameter_count == MAX_NEW_PARAMETERS)
        return vectorize_reject_value(S, "too many new parameters");
    uint32_t p = insn_append(S, b, vir::Op::Bparam, ty, 0, 0, 0, 0);

    if (!p)
        return 0;
    S->parameters[S->parameter_count++] =
        NewParameter{.value = p, .block = b, .operands = {x0, x1, x2}};
    return p;
}

/* parameter p's operand from its predecessor k */
void parameter_operand_set(State *S, uint32_t p, uint32_t k, uint32_t x)
{
    for (auto &entry : common::vspan(S->parameters.data(), S->parameter_count))
        if (entry.value == p)
            entry.operands[k] = x;
}

uint32_t block_new(State *S)
{
    return S->next_block++;
}

/* the edge from block from to new block to: the arguments of a br, or VIR_BLOCK_NONE when
   to has no parameters */
uint32_t arguments_make(State *S, uint32_t from, uint32_t to)
{
    uint32_t slot = 0;

    if (to == S->vector_body_block) {
        slot = 0;
        if (from == S->vector_body_block)
            slot = 1;
    } else if (to == S->join_block) {
        if (from == S->preheader_block) {
            slot = 0;
        } else if (from == S->vector_exit_block) {
            slot = 1;
        } else {
            slot = 2;
        }
    } else {
        return 0;
    }
    std::array<uint32_t, MAX_NEW_PARAMETERS> w;
    uint32_t n = 0;

    for (const auto &entry :
         common::vspan(S->parameters.data(), S->parameter_count))
        if (entry.block == to)
            w[n++] = entry.operands[slot];
    return vir::extra_add(S->f, w.data(), n);
}

bool block_has_parameters(const State *S, uint32_t b)
{
    for (const auto &entry :
         common::vspan(S->parameters.data(), S->parameter_count))
        if (entry.block == b)
            return true;
    return false;
}

/* block b's terminator; a brif's target with parameters is reached through a block of its own */
bool block_terminate(State *S, uint32_t b, const NewTerminator &t)
{
    if (t.op == vir::Op::Br)
        return insn_append(S, b, vir::Op::Br, vir::Type::Void, 0, t.x, 0,
                           arguments_make(S, b, t.x)) != 0;
    std::array<uint32_t, 2> target = {t.y, t.z};

    for (auto &entry : target) {
        if (!block_has_parameters(S, entry))
            continue;
        uint32_t edge = block_new(S);

        if (edge + 1 >=
            VIR_MAX_BLK) /* (staging_commit counts to next_block inclusive) */
            return vectorize_reject(S, "too many blocks");
        S->edge_source[edge] = b;
        if (!insn_append(S, edge, vir::Op::Br, vir::Type::Void, 0, entry, 0,
                         arguments_make(S, b, entry)))
            return false;
        entry = edge;
    }
    return insn_append(S, b, vir::Op::Brif, vir::Type::Void, 0, t.x, target[0],
                       target[1]) != 0;
}

/* ---- building ---- */

uint32_t scalar_make(State *S, uint32_t v, Mode mode);

/* a copy of pure instruction or load v in block b, its operands through scalar_make */
uint32_t insn_clone(State *S, uint32_t v, uint32_t b, Mode mode)
{
    vir::Insn in = S->insn(v);
    const vir::OpcodeInfo *oi = &vir::opcode_info(in.op);
    OperandValues w = {in.a, in.b, in.c};

    for (size_t k = 0; k < 3; k++)
        if (vir::operand_kind_is_value(oi->operand_kinds[k]) &&
            !(w[k] = scalar_make(S, w[k], mode)))
            return 0;
    return insn_append(S, b, in.op, in.type, in.flags, w[0], w[1], w[2]);
}

/* v as a scalar.  Mode::Entry: at the loop's entry, in VPRE (only what the header computes: VPRE
 * runs whatever the trip count).  Mode::Body: in the vector body, for its first lane.  Mode::T0:
 * in VPH, at the first iteration.  An invariant of the loop is made once, in VPH */
uint32_t scalar_make(State *S, uint32_t v, Mode mode)
{
    Info *x = info_get(S, v);

    if (v >= S->value_count || !info_is_linear(x))
        return vectorize_reject_value(
            S, "a value that is neither invariant nor linear, as a scalar");
    uint32_t vb = S->block_of[v];
    if (vb == VIR_BLOCK_NONE || !S->in_loop[vb])
        return v;
    /* (VPRE dominates the rest; a linear value's snapshot is only its value at the entry) */
    if (x->entry_value && (mode == Mode::Entry || x->kind == Kind::Inv))
        return x->entry_value;
    if (mode != Mode::Entry && x->body_value &&
        (mode == Mode::Body || x->kind == Kind::Inv))
        return x->body_value;
    if (mode == Mode::T0 && x->first_lane_value)
        return x->first_lane_value;
    if (S->insn(v).op == vir::Op::Bparam) { /* an induction */
        for (uint32_t i = 0; i < S->nind; i++)
            if (S->ind[i] == v) {
                if (mode == Mode::Body) {
                    S->ind_read[i] = true;
                    return S->indb[i];
                }
                return incoming(S, v, S->predecessor);
            }
        return vectorize_reject_value(S,
                                      "a parameter that is not an induction");
    }
    /* (tested at its end, the body runs at least once: its arithmetic is safe in VPRE) */
    if (mode == Mode::Entry && vb != S->header &&
        !(S->bottom_tested && S->insn(v).op != vir::Op::Load))
        return vectorize_reject_value(
            S, "the trip count needs a value of the body");
    uint32_t block = 0;
    if (mode == Mode::Entry) {
        block = S->preheader_block;
    } else if (x->kind == Kind::Inv || mode == Mode::T0) {
        block = S->vector_header_block;
    } else {
        block = S->vector_body_block;
    }
    uint32_t r = insn_clone(S, v, block, mode);
    x = &S->infos[v];
    if (mode == Mode::Entry)
        x->entry_value = r;
    else if (x->kind == Kind::Inv || mode == Mode::Body)
        x->body_value = r;
    else
        x->first_lane_value = r;
    return r;
}

/* the vector of the loop's lanes for scalar type ty; Type::Void when ty is not a lane type of this loop */
vir::Type vector_type(const State *S, vir::Type ty)
{
    if (S->lg == 1) { /* 16-bit lanes: the low halves of i32 and i64 values */
        if (ty == vir::Type::I32 || ty == vir::Type::I64)
            return vir::Type::I16x8;
        return vir::Type::Void;
    }
    if (ty != S->ity && ty != S->fty)
        return vir::Type::Void;
    switch (ty) {
    case vir::Type::F32:
        return vir::Type::F32x4;
    case vir::Type::I32:
        return vir::Type::I32x4;
    case vir::Type::F64:
        return vir::Type::F64x2;
    default:
        return vir::Type::I64x2;
    }
}

/* the integer type of an operand that adds to a value of type ty */
vir::Type addend_type(vir::Type ty)
{
    if (ty == vir::Type::I32)
        return vir::Type::I32;
    return vir::Type::I64;
}

/* add, or ptradd for a pointer */
vir::Op add_op(vir::Type ty)
{
    if (ty == vir::Type::Ptr)
        return vir::Op::Ptradd;
    return vir::Op::Add;
}

/* lanes 0, c, 2c, 3c */
uint32_t step_vector(State *S, int64_t c)
{
    uint32_t s = 0, k = 0, vph = S->vector_header_block;

    for (uint32_t i = 0; i < S->nstep; i++)
        if (S->stepc[i] == c)
            return S->stepv[i];
    s = insn_append(S, vph, vir::Op::Vseries, vector_type(S, S->ity), 0, 0, 0,
                    0);
    if (S->ity == vir::Type::I64 &&
        c != 1) { /* (two lanes, no multiply: 0 and c are c & (0, -1)) */
        k = insn_append(S, vph, vir::Op::Vsplat, vir::Type::I64x2, 0,
                        constant_integer(S, vph, vir::Type::I64, c), 0, 0);
        uint32_t negated =
            insn_append(S, vph, vir::Op::Neg, vir::Type::I64x2, 0, s, 0, 0);
        s = insn_append(S, vph, vir::Op::And, vir::Type::I64x2, 0, k, negated,
                        0);
    } else if (static_cast<int32_t>(c) != 1) {
        k = insn_append(
            S, vph, vir::Op::Vsplat, vir::Type::I32x4, 0,
            constant_integer(S, vph, vir::Type::I32, static_cast<int32_t>(c)),
            0, 0);
        s = insn_append(S, vph, vir::Op::Mul, vir::Type::I32x4, 0, s, k, 0);
    }
    if (S->nstep < 4)
        S->stepc[S->nstep] = c, S->stepv[S->nstep++] = s;
    return s;
}

uint32_t address_make(State *S, uint32_t q, bool *rev);
uint32_t vector_make(State *S, uint32_t v);

uint32_t mask_make(State *S, uint32_t v)
{
    Info *x = info_get(S, v);
    uint32_t a = 0, b = 0, r = 0;

    if (x->kind != Kind::Mask)
        return vectorize_reject_value(
            S, "a condition that is not a comparison of lanes");
    if (x->lanes)
        return x->lanes;
    vir::Insn in = S->insn(v);
    if (!(a = vector_make(S, in.a)) || !(b = vector_make(S, in.b)))
        return 0;
    vir::Op op = vir::Op::Vfcmp;
    if (in.op == vir::Op::Icmp)
        op = vir::Op::Vicmp;
    r = insn_append(S, S->vector_body_block, op, vector_type(S, S->ity),
                    in.flags & 15, a, b, 0);
    S->infos[v].lanes = r;
    return r;
}

/* the i32 lanes of a widened value (Kind::W32, or a constant): what its trunc is */
uint32_t lanes_narrow(State *S, uint32_t v)
{
    Info *x = info_get(S, v);
    uint32_t a = 0, b = 0, c = 0, r = 0;

    if (v < S->value_count && x->lanes)
        return x->lanes;
    vir::Insn in = S->insn(v);
    if (info_is_constant(x)) {
        uint32_t vph = S->vector_header_block;

        r = insn_append(S, vph, vir::Op::Vsplat, vir::Type::I32x4, 0,
                        constant_integer(S, vph, vir::Type::I32,
                                         static_cast<int32_t>(x->constant)),
                        0, 0);
    } else if (x->kind == Kind::W32 && in.op == vir::Op::Ext) {
        return vector_make(S, in.a);
    } else if (x->kind == Kind::W32 && in.op == vir::Op::Select) {
        if (!(a = mask_make(S, in.a)) || !(b = lanes_narrow(S, in.b)) ||
            !(c = lanes_narrow(S, in.c)))
            return 0;
        r = insn_append(S, S->vector_body_block, vir::Op::Vbitsel,
                        vir::Type::I32x4, 0, a, b, c);
    } else {
        return vectorize_reject_value(S, "a value that cannot be vectorized");
    }
    if (v < S->value_count)
        S->infos[v].lanes = r;
    return r;
}

/* the operands of in, each through rebuild, then in again in the vector body */
template <typename Rebuild>
uint32_t operands_rebuild(State *S, const vir::Insn &in, Rebuild rebuild)
{
    OperandValues w = {in.a, in.b, in.c};

    for (size_t k = 0; k < 3; k++)
        if (vir::operand_kind_is_value(
                vir::opcode_info(in.op).operand_kinds[k]) &&
            !(w[k] = rebuild(w[k])))
            return 0;
    return insn_append(S, S->vector_body_block, in.op, in.type, in.flags, w[0],
                       w[1], w[2]);
}

/* Reconstruct a scalar address or integer expression for one active lane. */
uint32_t lane_expression_rebuild(State *S, uint32_t v, uint32_t lane,
                                 uint32_t *budget)
{
    if (!*budget)
        return vectorize_reject_value(
            S, "an indexed expression beyond the budget");
    --*budget;
    Info *x = info_get(S, v);
    vir::Insn in = S->insn(v);
    uint32_t vb = S->vector_body_block;
    if (x->kind == Kind::Inv)
        return scalar_make(S, v, Mode::Body);
    if (x->kind == Kind::Lin) {
        uint32_t a = scalar_make(S, v, Mode::Body);
        if (!a || !lane)
            return a;
        return insn_append(
            S, vb, add_op(in.type), in.type, 0, a,
            constant_integer(S, vb, addend_type(in.type), lane * x->step), 0);
    }
    if (x->kind == Kind::Mask) {
        uint32_t a = mask_make(S, v);
        if (!a)
            return 0;
        uint32_t r =
            insn_append(S, vb, vir::Op::Vextract, S->ity, 0, a, lane, 0);
        if (S->ity == vir::Type::I32)
            return r;
        return insn_append(S, vb, vir::Op::Trunc, vir::Type::I32, 0, r, 0, 0);
    }
    if (x->kind == Kind::Vec || x->kind == Kind::Carry) {
        uint32_t a = vector_make(S, v);
        if (!a)
            return 0;
        return insn_append(S, vb, vir::Op::Vextract, in.type, 0, a, lane, 0);
    }
    if (x->kind == Kind::W32 && in.op == vir::Op::Load) {
        if (!x->lanes)
            return vectorize_reject_value(
                S, "an indexed operand used before its load");
        uint32_t a = insn_append(S, vb, vir::Op::Vextract, vir::Type::I32, 0,
                                 x->lanes, lane, 0);
        return insn_append(S, vb, vir::Op::Ext, vir::Type::I64,
                           2 | (in.flags & vir::VirInsnFlagMs), a, 0, 0);
    }
    if (x->kind == Kind::Scalar || x->kind == Kind::W32)
        return operands_rebuild(S, in, [&](uint32_t w) {
            return lane_expression_rebuild(S, w, lane, budget);
        });
    return vectorize_reject_value(S,
                                  "an address operand that cannot be expanded");
}

/* Clone only the recurrence expression; independent work stays packed. */
uint32_t lane_recurrence_rebuild(State *S, uint32_t v, uint32_t lane,
                                 uint32_t *budget)
{
    for (const auto &entry : S->fold_range())
        if (v == entry.p)
            return entry.cur;
    if (info_get(S, v)->kind != Kind::Fold)
        return lane_expression_rebuild(S, v, lane, budget);
    if (!*budget || S->insn(v).op == vir::Op::Bparam)
        return vectorize_reject_value(
            S, "an ordered reduction expression beyond the budget");
    --*budget;
    return operands_rebuild(S, S->insn(v), [&](uint32_t w) {
        return lane_recurrence_rebuild(S, w, lane, budget);
    });
}

/* A vector of the vf scalars in val (lane i = val[i]) at the end of the vector body.  On x86-64
 * 32- and 64-bit lanes are joined by unpacks (punpckldq, punpcklqdq; the integer forms also
 * for floats, whose operator table has no others): three for four lanes, where an insert per
 * lane costs three shuffles each (SSE2 has no insert of a float or dword). */
uint32_t lanes_join(State *S, const uint32_t *val, vir::Type scalar_type)
{
    uint32_t vb = S->vector_body_block;
    vir::Type vt = vector_type(S, scalar_type);
    uint32_t (*code)(const char *) = S->ctx->x86_operator_code;

    if (S->x64 && code && (S->vf == 4 || S->vf == 2) &&
        (S->esz == 4 || S->esz == 8)) {
        std::array<uint32_t, 4> sp = {};

        for (uint32_t lane = 0; lane < S->vf; lane++)
            sp[lane] =
                insn_append(S, vb, vir::Op::Vsplat, vt, 0, val[lane], 0, 0);
        const char *low = "punpckldq", *both = "punpcklqdq";
        if (S->esz == 8)
            low = "punpcklqdq";
        uint32_t x =
            insn_append(S, vb, vir::Op::X86, vt, 0, sp[0], sp[1], code(low));
        if (S->vf == 2)
            return x;
        uint32_t y =
            insn_append(S, vb, vir::Op::X86, vt, 0, sp[2], sp[3], code(low));
        return insn_append(S, vb, vir::Op::X86, vt, 0, x, y, code(both));
    }
    uint32_t x = insn_append(S, vb, vir::Op::Vsplat, vt, 0, val[0], 0, 0);
    for (uint32_t lane = 1; lane < S->vf; lane++)
        x = insn_append(S, vb, vir::Op::Vinsert, vt, 0, x, val[lane], lane);
    return x;
}

/* vf loads (or stores of extracted lanes, when value is not 0) of type ty at a, a + stride, ... */
uint32_t lanes_gather(State *S, const vir::Insn &in, uint32_t a, int64_t stride)
{
    uint32_t vb = S->vector_body_block;
    std::array<uint32_t, 8> val = {};

    for (uint32_t lane = 0; lane < S->vf; lane++) {
        uint32_t addr = a;
        if (lane)
            addr = insn_append(
                S, vb, vir::Op::Ptradd, vir::Type::Ptr, 0, a,
                constant_integer(S, vb, vir::Type::I64, lane * stride), 0);
        val[lane] =
            insn_append(S, vb, vir::Op::Load, in.type, in.flags, addr, in.b, 0);
    }
    return lanes_join(S, val.data(), in.type);
}

/* the lanes of a carried value: lane i the previous iteration's (lane i - 1 of its next value) */
uint32_t carry_lanes(State *S, uint32_t v, vir::Type ty, vir::Type vt)
{
    uint32_t vb = S->vector_body_block, a = 0, b = 0, r = 0;

    for (uint32_t i = 0; i < S->ncarry; i++) {
        if (S->carry[i].p != v)
            continue;
        if (S->carry[i].busy)
            return vectorize_reject_value(S, "a cyclic carried expression");
        S->carry[i].busy = true;
        if (!(a = vector_make(S, S->carry[i].next)))
            return 0;
        r = insn_append(S, vb, vir::Op::Vsplat, vt, 0, S->carry[i].par, 0, 0);
        for (uint32_t lane = 1; lane < S->vf; lane++) {
            b = insn_append(S, vb, vir::Op::Vextract, ty, 0, a, lane - 1, 0);
            r = insn_append(S, vb, vir::Op::Vinsert, vt, 0, r, b, lane);
        }
        S->carry[i].last =
            insn_append(S, vb, vir::Op::Vextract, ty, 0, a, S->vf - 1, 0);
        S->carry[i].busy = false;
        break;
    }
    return r;
}

/* the lanes of `m < w ? 0 : m - w` (clamped_sub_match) */
uint32_t clamped_sub_lanes(State *S, uint32_t m, uint32_t bound, vir::Type vt)
{
    uint32_t vb = S->vector_body_block, vph = S->vector_header_block, a = 0,
             b = 0, c = 0, r = 0;
    uint32_t (*x86_operator_code)(const char *) = S->ctx->x86_operator_code;

    if (S->x64 && x86_operator_code) {
        /* x86-64: psubusw m, min(w, 65535); a bound above 65535 is above every m, and 65535
           leaves every lane 0 as well */
        if (!(a = vector_make(S, m)) ||
            !(c = scalar_make(S, bound, Mode::Body)))
            return 0;
        uint32_t top = constant_integer(S, vph, vir::Type::I32, 0xffff);

        b = insn_append(S, vph, vir::Op::Icmp, vir::Type::I32, 7 /* ule */, c,
                        top, 0);
        c = insn_append(S, vph, vir::Op::Select, vir::Type::I32, 0, b, c, top);
        c = insn_append(S, vph, vir::Op::Vsplat, vt, 0, c, 0, 0);
        return insn_append(S, vb, vir::Op::X86, vt, 0, a, c,
                           x86_operator_code("psubusw"));
    }
    if (!(a = vector_make(S, m)) || !(b = vector_make(S, bound)) ||
        !(c = scalar_make(S, bound, Mode::Body)))
        return 0;
    /* a bound above 65535 is above every m: all lanes 0 */
    c = insn_append(S, vph, vir::Op::Icmp, vir::Type::I32, 7 /* ule */, c,
                    constant_integer(S, vph, vir::Type::I32, 0xffff), 0);
    c = insn_append(S, vph, vir::Op::Sub, vir::Type::I32, 0,
                    constant_integer(S, vph, vir::Type::I32, 0), c, 0);
    c = insn_append(S, vph, vir::Op::Vsplat, vt, 0, c, 0, 0);
    r = insn_append(S, vb, vir::Op::Vicmp, vt, 9 /* uge */, a, b, 0);
    r = insn_append(S, vb, vir::Op::And, vt, 0, r, c, 0);
    a = insn_append(S, vb, vir::Op::Sub, vt, 0, a, b, 0);
    return insn_append(S, vb, vir::Op::And, vt, 0, a, r, 0);
}

/* the lanes of load v, made out of its place for a recurrence that needs it */
uint32_t recurrence_load_lanes(State *S, uint32_t v, const vir::Insn &in,
                               vir::Type vt)
{
    /* A recurrence can need a later load. Move it past no store (an alias or a weak symbol
       can name the same storage as another symbol). */
    const Info *addr = info_get(S, in.a);
    uint32_t pos = UINT32_MAX, a = 0, r = 0;

    for (const auto &entry : common::vspan(S->accesses.data(), S->access_count))
        if (entry.insn == v)
            pos = entry.position;
    if (pos == UINT32_MAX || (addr->step != static_cast<int64_t>(S->esz) &&
                              addr->step != -static_cast<int64_t>(S->esz)))
        return vectorize_reject_value(S, "an indexed recurrence load");
    for (uint32_t k = 0; k < S->access_count; k++)
        if (S->accesses[k].store && S->accesses[k].position < pos &&
            !symbols_distinct(S, access_symbol(S, v),
                              access_symbol(S, S->accesses[k].insn)))
            return vectorize_reject_value(
                S, "a recurrence load that may cross a store");
    bool rev = false;
    if (!(a = address_make(S, v, &rev)))
        return 0;
    r = insn_append(S, S->vector_body_block, vir::Op::Load, vt,
                    in.flags & ~static_cast<uint32_t>(vir::VirInsnFlagMs), a, 0,
                    0); /* a vector access has tag 0 (M2) */
    if (rev)
        r = insn_append(S, S->vector_body_block, vir::Op::Vrev, vt, 0, r, 0, 0);
    return r;
}

/* the lanes of a Kind::Vec value */
uint32_t vec_lanes(State *S, uint32_t v, vir::Type vt)
{
    const vir::Function *f = S->f;
    vir::Insn in = f->insns[v];
    uint32_t vb = S->vector_body_block, a = 0, b = 0, c = 0;

    if (S->lg == 1 && (in.op == vir::Op::Ext || in.op == vir::Op::Trunc))
        return vector_make(S, in.a); /* the same lanes */
    switch (in.op) {
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        if (!(a = vector_make(S, in.a)) || !(b = vector_make(S, in.b)))
            return 0;
        return insn_append(S, vb, in.op, vt, 0, a, b, 0);
    case vir::Op::Fma:
        if (!(a = vector_make(S, in.a)) || !(b = vector_make(S, in.b)) ||
            !(c = vector_make(S, in.c)))
            return 0;
        return insn_append(S, vb, vir::Op::Fma, vt, in.flags, a, b, c);
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
        if (!(a = vector_make(S, in.a)))
            return 0;
        return insn_append(S, vb, in.op, vt, 0, a, 0, 0);
    case vir::Op::Trunc:
        return lanes_narrow(S, in.a);
    case vir::Op::S2f:
        if (f->insns[in.a].type !=
            S->ity) { /* (an exact i32 index into 64-bit lanes) */
            int64_t cc = info_get(S, in.a)->step;

            if (!(a = scalar_make(S, in.a, Mode::Body)))
                return 0;
            a = insn_append(S, vb, vir::Op::Ext, vir::Type::I64,
                            2 | vir::VirInsnFlagMs, a, 0, 0);
            a = insn_append(S, vb, vir::Op::Vsplat, vir::Type::I64x2, 0, a, 0,
                            0);
            a = insn_append(S, vb, vir::Op::Add, vir::Type::I64x2, 0, a,
                            step_vector(S, cc), 0);
        } else if (!(a = vector_make(S, in.a))) {
            return 0;
        }
        return insn_append(S, vb, vir::Op::Vs2f, vt, 0, a, 0, 0);
    case vir::Op::Select: {
        uint32_t m = 0, bound = 0;

        if (clamped_sub_match(S, v, &m, &bound))
            return clamped_sub_lanes(S, m, bound, vt);
        if (!(a = mask_make(S, in.a)) || !(b = vector_make(S, in.b)) ||
            !(c = vector_make(S, in.c)))
            return 0;
        return insn_append(S, vb, vir::Op::Vbitsel, vt, 0, a, b, c);
    }
    case vir::Op::Load:
        return recurrence_load_lanes(S, v, in, vt);
    default: /* (a load: made where the scalar loop has it) */
        return vectorize_reject_value(S, "a lane used before it is made");
    }
}

/* v's lanes */
uint32_t vector_make(State *S, uint32_t v)
{
    Info *x = info_get(S, v);
    uint32_t r = 0, a = 0;

    if (v < S->value_count && x->lanes)
        return x->lanes;
    vir::Type ty = S->insn(v).type, vt = vector_type(S, ty);
    if (vt == vir::Type::Void || v >= S->value_count)
        return vectorize_reject_value(
            S, "a value of another width than the loop's lanes");
    switch (x->kind) {
    case Kind::Inv:
        if (!(a = scalar_make(S, v, Mode::Body)))
            return 0;
        if (S->lg == 1 && ty == vir::Type::I64) /* (vsplat takes an i32) */
            a = insn_append(S, S->vector_header_block, vir::Op::Trunc,
                            vir::Type::I32, 0, a, 0, 0);
        r = insn_append(S, S->vector_header_block, vir::Op::Vsplat, vt, 0, a, 0,
                        0);
        break;
    case Kind::Lin:
        if (ty != S->ity || !(a = scalar_make(S, v, Mode::Body)))
            return vectorize_reject_value(
                S, "a linear value of another width than the lanes");
        a = insn_append(S, S->vector_body_block, vir::Op::Vsplat, vt, 0, a, 0,
                        0);
        r = insn_append(S, S->vector_body_block, vir::Op::Add, vt, 0, a,
                        step_vector(S, x->step), 0);
        break;
    case Kind::Carry:
        r = carry_lanes(S, v, ty, vt);
        break;
    case Kind::Vec:
        r = vec_lanes(S, v, vt);
        break;
    case Kind::Red:
    case Kind::Redupd:
        return vectorize_reject_value(S, "a sum used inside the loop");
    default:
        return vectorize_reject_value(S, "a value that cannot be vectorized");
    }
    if (!r)
        return 0;
    S->infos[v].lanes = r;
    return r;
}

/* the address of the four elements load or store q touches in one go, and whether they are
 * reversed: a pointer of the vector body that steps vf * stride (contiguous reversed accesses use
 * the lowest address) */
uint32_t address_make(State *S, uint32_t q, bool *rev)
{
    uint32_t a = S->insn(q).a, s = 0;

    *rev = info_get(S, a)->step == -static_cast<int64_t>(S->esz);
    for (const auto &entry : common::vspan(S->pin.data(), S->npin))
        if (entry.a == a)
            return entry.par;
    if (S->npin == 32)
        return vectorize_reject_value(S, "too many addresses");
    if (!(s = scalar_make(S, a, Mode::T0)))
        return 0;
    if (*rev)
        s = insn_append(
            S, S->vector_header_block, vir::Op::Ptradd, vir::Type::Ptr, 0, s,
            constant_integer(S, S->vector_header_block, vir::Type::I64,
                             -static_cast<int64_t>(16 - S->esz)),
            0);
    S->pin[S->npin].a = a, S->pin[S->npin].rev = *rev;
    S->pin[S->npin].offset = false;
    if (info_get(S, a)->step == static_cast<int64_t>(S->esz)) {
        /* one byte offset serves every access that steps a vector (16 bytes) each iteration:
           an addressing mode with an index, one increment and the loop's test on it */
        uint32_t vb = S->vector_body_block;

        if (!S->offset_par)
            S->offset_par = parameter_new(
                S, vb, vir::Type::I64,
                constant_integer(S, S->vector_header_block, vir::Type::I64, 0),
                0, 0);
        S->pin[S->npin].offset = true;
        S->pin[S->npin].par = insn_append(
            S, vb, vir::Op::Ptradd, vir::Type::Ptr, 0, s, S->offset_par, 0);
    } else {
        S->pin[S->npin].par =
            parameter_new(S, S->vector_body_block, vir::Type::Ptr, s, 0, 0);
    }
    return S->pin[S->npin++].par;
}

/*
 * Whether the u32 index v, which goes up by step, passes 2^32 - 1 within the vector
 * iterations (nv of them, from v's value at the first); 0 when v cannot be made there.
 */
uint32_t index_wraps(State *S, uint32_t v, int64_t step, uint32_t nv)
{
    uint32_t first = scalar_make(S, v, Mode::T0);

    if (!first)
        return 0;
    uint32_t block = S->vector_header_block;
    uint32_t base =
        insn_append(S, block, vir::Op::Ext, vir::Type::I64, 2, first, 0, 0);
    uint32_t reach =
        insn_append(S, block, vir::Op::Mul, vir::Type::I64, 0, nv,
                    constant_integer(S, block, vir::Type::I64, step), 0);
    uint32_t last =
        insn_append(S, block, vir::Op::Add, vir::Type::I64, 0, base, reach, 0);
    /* (more iterations than indexes: the product itself could wrap) */
    uint32_t many = insn_append(
        S, block, vir::Op::Icmp, vir::Type::I32, 8, nv,
        constant_integer(S, block, vir::Type::I64, 0xffffffffll), 0);
    uint32_t past = insn_append(
        S, block, vir::Op::Icmp, vir::Type::I32, 8, last,
        constant_integer(S, block, vir::Type::I64, 0x100000000ll), 0);

    return insn_append(S, block, vir::Op::Or, vir::Type::I32, 0, many, past, 0);
}

/* [lo, hi): the bytes access x (range_pair_add's index) touches in the vector iterations;
   span = 4 * nv */
bool range_compute(State *S, uint32_t x, uint32_t span, uint32_t *lo,
                   uint32_t *hi)
{
    uint32_t q = 0, vph = S->vector_header_block;
    if (x >= 64) {
        q = S->invariant_loads[x - 64];
    } else {
        q = S->accesses[x].insn;
    }
    uint32_t a = S->insn(q).a, s = scalar_make(S, a, Mode::T0);

    if (!s)
        return false;
    int64_t stride = info_get(S, a)->step, mag = stride;
    if (stride < 0)
        mag = -stride;
    if (x < 64 && mag != S->esz) {
        /* Cover the first through last touched element, including gaps. */
        span = insn_append(S, vph, vir::Op::Lshr, vir::Type::I64, 0, span,
                           constant_integer(S, vph, vir::Type::I64, S->lg), 0);
        span = insn_append(S, vph, vir::Op::Sub, vir::Type::I64, 0, span,
                           constant_integer(S, vph, vir::Type::I64, 1), 0);
        span = insn_append(S, vph, vir::Op::Mul, vir::Type::I64, 0, span,
                           constant_integer(S, vph, vir::Type::I64, mag), 0);
        span = insn_append(S, vph, vir::Op::Add, vir::Type::I64, 0, span,
                           constant_integer(S, vph, vir::Type::I64, S->esz), 0);
    }
    if (x >= 64) {
        *lo = s,
        *hi = insn_append(
            S, vph, vir::Op::Ptradd, vir::Type::Ptr, 0, s,
            constant_integer(S, vph, vir::Type::I64,
                             1 << VIR_INSN_FLAG_WIDTH_LOG2(S->insn(q).flags)),
            0);
    } else if (info_get(S, a)->step > 0) {
        *lo = s, *hi = insn_append(S, vph, vir::Op::Ptradd, vir::Type::Ptr, 0,
                                   s, span, 0);
    } else {
        *hi = insn_append(S, vph, vir::Op::Ptradd, vir::Type::Ptr, 0, s,
                          constant_integer(S, vph, vir::Type::I64, S->esz), 0);
        uint32_t back =
            insn_append(S, vph, vir::Op::Neg, vir::Type::I64, 0, span, 0, 0);
        *lo = insn_append(S, vph, vir::Op::Ptradd, vir::Type::Ptr, 0, *hi, back,
                          0);
    }
    return true;
}

/* nx = p + *K: adds and subtracts of constants on the way from parameter p to its next value.
 * A step that is a value from outside the loop counts as 1 and is noted in S->one */
bool step_chain_find(State *S, uint32_t p, uint32_t nx, int64_t *K, bool *nsw)
{
    const vir::Function *f = S->f;
    uint32_t v = nx, none0 = S->none;
    uint64_t sum =
        0; /* (modulo 2^64, as the updates step: no signed overflow here) */

    *K = 0, *nsw = true;
    for (int n = 0; v != p; n++) {
        int64_t k = 0;

        if (n == 8 || v >= S->value_count || S->block_of[v] == VIR_BLOCK_NONE ||
            !S->in_loop[S->block_of[v]]) {
            S->none = none0;
            return false;
        }
        vir::Insn N = f->insns[v];
        if (N.op != vir::Op::Add && N.op != vir::Op::Sub &&
            N.op != vir::Op::Ptradd) {
            S->none = none0;
            return false;
        }
        uint32_t a = N.a, b = N.b;
        if (integer_constant(f, b, &k)) {
            if (N.op == vir::Op::Sub) {
                sum -= static_cast<uint64_t>(k);
            } else {
                sum += static_cast<uint64_t>(k);
            }
        } else if (N.op == vir::Op::Add && b < S->value_count &&
                   f->insns[b].op != vir::Op::Iconst &&
                   (S->block_of[b] == VIR_BLOCK_NONE ||
                    !S->in_loop[S->block_of[b]]) &&
                   S->none < 8) {
            S->one[S->none++] = b;
            sum += 1;
        } else {
            S->none = none0;
            return false;
        }
        if (N.type == vir::Type::I32 && !(N.flags & vir::VirInsnFlagNsw))
            *nsw = false;
        v = a;
    }
    *K = static_cast<int64_t>(sum);
    if (*K)
        return true;
    S->none = none0;
    return false;
}

/* the inverse of an integer condition (the branch goes on when it fails) */
constexpr std::array<uint32_t, 10> inverse_condition = {1, 0, 5, 4, 3,
                                                        2, 9, 8, 7, 6};

/* the loop goes on while parameter p is below an invariant, unsigned, or not equal to it: the
 * header's test (stepping 1 from below, p reaches the bound before it could wrap; the vector loop
 * is entered only when it starts below: the span's test) */
bool loop_test_is_unsigned_less(const State *S, uint32_t p)
{
    const vir::Function *f = S->f;
    uint32_t t = vir::block_terminator(f, S->header), c = f->insns[t].a, cc = 0;

    if (S->bottom_tested || c >= S->value_count ||
        f->insns[c].op != vir::Op::Icmp || S->block_of[c] != S->header)
        return false;
    cc = f->insns[c].flags & 15;
    if (f->insns[t].b == S->exit)
        cc = inverse_condition[cc];
    return ((cc == 6 || cc == 1) && f->insns[c].a == p) ||
           ((cc == 8 || cc == 1) && f->insns[c].b == p);
}

/* Does the update depend on this carried parameter, without following another parameter? */
bool update_depends_on_parameter(const State *S, uint32_t v, uint32_t p,
                                 uint32_t *budget)
{
    if (v == p)
        return true;
    if (!*budget)
        return true;
    --*budget;
    vir::Insn in = S->insn(v);
    if (S->block_of[v] == VIR_BLOCK_NONE || in.op == vir::Op::Bparam)
        return false;
    OperandValues w = {in.a, in.b, in.c};
    for (size_t k = 0; k < 3; k++)
        if (vir::operand_kind_is_value(
                vir::opcode_info(in.op).operand_kinds[k]) &&
            update_depends_on_parameter(S, w[k], p, budget))
            return true;
    return false;
}

/*
 * Whether the low 16 bits of v are made of the low 16 bits of loads and invariants alone, by
 * operations a 16-bit lane has.
 */
bool half_value(State *S, uint32_t v, uint32_t *budget)
{
    const Info *x = info_get(S, v);
    vir::Insn in = S->insn(v);

    if (!*budget || !is_integer_lane(S, in.type))
        return false;
    (*budget)--;
    if (x->kind == Kind::Inv)
        return true;
    if (x->kind != Kind::Vec)
        return false;
    switch (in.op) {
    case vir::Op::Load:
        return VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 1;
    case vir::Op::Ext:
    case vir::Op::Trunc:
        return half_value(S, in.a, budget);
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
        return half_value(S, in.a, budget) && half_value(S, in.b, budget);
    case vir::Op::Select: {
        uint32_t m = 0, bound = 0;

        return clamped_sub_match(S, v, &m, &bound) && half_value(S, m, budget);
    }
    default:
        return false;
    }
}

/*
 * A loop of 16-bit lanes does less than the others: unit strides in one direction, and stored
 * values of half_value; no sums, recurrences or indexed reads.  Downward, the lanes are not
 * reversed: no value depends on its lane's number.
 */
bool halves_check(State *S)
{
    int64_t direction = 0;

    if (S->reduction_count || S->nfold || S->ncarry || S->gather_count)
        return vectorize_reject(
            S, "16-bit lanes: a sum, a recurrence or an indexed read");
    for (uint32_t i = 0; i < S->access_count; i++) {
        vir::Insn in = S->insn(S->accesses[i].insn);
        uint32_t budget = 64;
        int64_t step = info_get(S, in.a)->step;

        if (!direction)
            direction = step;
        if (VIR_INSN_FLAG_WIDTH_LOG2(in.flags) != 1 || step != direction ||
            (step != 2 && step != -2))
            return vectorize_reject(
                S, "16-bit lanes: an access that is not the next 2 bytes");
        if (S->accesses[i].store && !half_value(S, in.b, &budget))
            return vectorize_reject(
                S, "16-bit lanes: a stored value needs more than add, "
                   "subtract and bit operations");
    }
    return true;
}

/* the body instructions of block b (its parameters and terminator left out) */
struct BodyRange {
    uint32_t first, end;
};
BodyRange block_body(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];
    uint32_t first = k->first + k->parameter_count,
             end = k->first + k->insn_count, t = vir::block_terminator(f, b);

    if (t)
        end = t;
    return BodyRange{.first = first, .end = end};
}

/* the lanes: the width of the loop's first store (of its first load when it stores nothing) */
bool lanes_choose(State *S)
{
    const vir::Function *f = S->f;

    S->lg = 0;
    for (int st = 1; st >= 0 && !S->lg; st--) {
        vir::Op op = vir::Op::Load;
        if (st)
            op = vir::Op::Store;
        for (uint32_t i = 0; i < S->loop_block_count && !S->lg; i++) {
            BodyRange r = block_body(f, S->loop_blocks[i]);

            for (uint32_t q = r.first; q < r.end && !S->lg; q++)
                if (f->insns[q].op == op) {
                    uint32_t w = VIR_INSN_FLAG_WIDTH_LOG2(f->insns[q].flags);

                    if (st && w != 1 && w != 2 && w != 3)
                        return vectorize_reject(
                            S, "a store that is not 2, 4 or 8 bytes");
                    if ((st && w == 1) || w == 2 || w == 3)
                        S->lg = w;
                }
        }
    }
    if (!S->lg)
        S->lg = 2;
    S->esz = 1u << S->lg, S->vf = 16 / S->esz;
    S->ity = vir::Type::I32;
    if (S->lg == 3)
        S->ity = vir::Type::I64;
    switch (S->lg) {
    case 3:
        S->fty = vir::Type::F64;
        break;
    case 2:
        S->fty = vir::Type::F32;
        break;
    default:
        S->fty = vir::Type::Void;
        break;
    }
    return true;
}

/* H's parameter p: an induction, a sum, an ordered reduction or a carried value */
bool header_parameter_classify(State *S, uint32_t p)
{
    const vir::Function *f = S->f;
    uint32_t init = incoming(S, p, S->predecessor),
             nx = incoming(S, p, S->latch), budget = 256;
    vir::Type ty = f->insns[p].type;
    Info r = {.kind = Kind::None};
    int64_t K = 0;
    bool kb = false;

    if (init >= S->value_count || nx >= S->value_count ||
        S->block_of[nx] == VIR_BLOCK_NONE || !S->in_loop[S->block_of[nx]])
        return vectorize_reject(S, "a value carried around the loop that is "
                                   "neither an induction nor a sum");
    if (S->block_of[init] != VIR_BLOCK_NONE && S->in_loop[S->block_of[init]])
        return vectorize_reject(S, "an initial value from inside the loop");
    vir::Insn N = f->insns[nx];
    bool float_sum =
        ty == S->fty &&
        (((N.op == vir::Op::Fadd || N.op == vir::Op::Fmul) &&
          (N.a == p || N.b == p)) ||
         ((N.op == vir::Op::Fsub || N.op == vir::Op::Fdiv) && N.a == p));
    bool integer_sum =
        ty == S->ity && ((N.op == vir::Op::Add && (N.a == p || N.b == p)) ||
                         (N.op == vir::Op::Sub && N.a == p));
    if (step_chain_find(S, p, nx, &K, &kb)) {
        r.kind = Kind::Lin;
    } else if (float_sum || integer_sum) {
        if (S->reduction_count == 8)
            return vectorize_reject(S, "too many sums");
        uint32_t operand = N.a;
        if (N.a == p)
            operand = N.b;
        S->reductions[S->reduction_count++] = Reduction{.parameter = p,
                                                        .update = nx,
                                                        .operand = operand,
                                                        .accumulator = 0,
                                                        .accumulator_next = 0};
        r.kind = Kind::Red;
    } else if ((ty == S->fty || (ty == S->ity && N.op == vir::Op::Select)) &&
               S->nfold < 8 && update_depends_on_parameter(S, nx, p, &budget) &&
               (N.op == vir::Op::Select || N.op == vir::Op::Fadd ||
                N.op == vir::Op::Fsub || N.op == vir::Op::Fmul ||
                N.op == vir::Op::Fdiv)) {
        S->fold[S->nfold].p = p;
        S->fold[S->nfold++].next = nx;
        r.kind = Kind::Fold;
    } else if ((ty == S->fty || ty == S->ity) && S->ncarry < 8 &&
               (N.op == vir::Op::Load || N.op == vir::Op::Fmul ||
                N.op == vir::Op::Fadd || N.op == vir::Op::Fsub ||
                N.op == vir::Op::Bparam)) {
        S->carry[S->ncarry++] = {.p = p, .next = nx, .busy = false};
        r.kind = Kind::Carry;
    } else if (ty == vir::Type::F32 || ty == vir::Type::F64) {
        return vectorize_reject(S, "a float carried around the loop (a "
                                   "reduction or a recurrence: order matters)");
    } else {
        return vectorize_reject(S, "a value carried around the loop that is "
                                   "neither an induction nor a sum");
    }
    if (r.kind == Kind::Lin) {
        Info *ii = info_get(S, init),
             kk = {.kind = Kind::Inv, .is_exact = 1, .step = K};
        bool rep = info_combine(&r, ii, &kk, 1);

        if (S->nind == 32)
            return vectorize_reject(S, "too many inductions");
        r.is_exact = rep && ii->is_exact && (ty != vir::Type::I32 || kb);
        if (!r.is_exact && rep && ii->is_exact && K == 1 &&
            loop_test_is_unsigned_less(S, p) &&
            (!info_is_constant(ii) || ii->constant >= 0))
            r.is_exact = r.is_unsigned =
                1; /* (below an unsigned bound, stepping 1: it cannot wrap) */
        if (!r.is_exact && ty != vir::Type::I32)
            return vectorize_reject(S, "an induction without a linear form");
        S->indk[S->nind] = K;
        S->ind[S->nind++] = p;
    }
    *info_touch(S, p) = r;
    return true;
}

/* the exit test: the loop goes on while u cc n; what the span needs of it */
struct ExitTest {
    uint32_t u, n, cc;
    bool counts_to_zero, incl;
    int64_t c, ac;
    Info *ui;
};

bool exit_test_read(State *S, ExitTest *X)
{
    const vir::Function *f = S->f;
    uint32_t t = vir::block_terminator(f, S->test_block), cond = f->insns[t].a;
    Info zero; /* (the 0 of a count to zero is newer than the records) */

    /* A loop tested at its end holds the test one time fewer than the body runs, so the
       span below leaves the scalar loop the iteration it always does */
    X->counts_to_zero = S->bottom_tested && cond < S->value_count &&
                        f->insns[cond].op != vir::Op::Icmp;
    if (X->counts_to_zero) {
        X->u = cond, X->n = 0, X->cc = 1;
    } else if (cond >= S->value_count || f->insns[cond].op != vir::Op::Icmp ||
               S->block_of[cond] != S->test_block) {
        return vectorize_reject(
            S, "an exit test that is not a comparison in the header");
    } else {
        X->u = f->insns[cond].a, X->n = f->insns[cond].b,
        X->cc = f->insns[cond].flags & 15;
    }
    static constexpr std::array<uint8_t, 10> swapped = {0, 1, 4, 5, 2,
                                                        3, 8, 9, 6, 7};

    if (f->insns[t].b == S->exit)
        X->cc = inverse_condition
            [X->cc]; /* (the loop goes on when the test fails) */
    if (info_get(S, X->u)->kind == Kind::Inv) {
        if (X->counts_to_zero)
            return vectorize_reject(
                S, "an exit test that is not linear against invariant");
        std::swap(X->u, X->n);
        X->cc = swapped[X->cc];
    }
    X->ui = info_get(S, X->u);
    const Info *ni = nullptr;
    zero = Info{.kind = Kind::Inv, .is_exact = 1};
    if (X->counts_to_zero) {
        ni = &zero;
        /* stepping down by 1 until 0: it cannot wrap, and its value is unsigned */
        if (X->ui->kind == Kind::Lin && X->ui->step == -1)
            X->ui->is_exact = X->ui->is_unsigned = 1;
    } else {
        ni = info_get(S, X->n);
    }
    vir::Type ut = f->insns[X->u].type;
    if (X->ui->kind != Kind::Lin || !X->ui->is_exact || ni->kind != Kind::Inv ||
        (ut != vir::Type::I32 && ut != vir::Type::I64 && ut != vir::Type::Ptr))
        return vectorize_reject(
            S, "an exit test that is not linear against invariant");
    int64_t c = X->ui->step, ac = c;
    uint32_t cc = X->cc;
    if (c ==
        0) /* (i - j for two inductions of one step: power_of_two holds for 0) */
        return vectorize_reject(S, "an exit test of step zero");
    if (c == INT64_MIN) /* (no magnitude to take) */
        return vectorize_reject(S, "a step too large");
    if (c < 0)
        ac = -c;
    bool power_of_two = std::has_single_bit(static_cast<uint64_t>(ac));
    if (c > 0 && (cc == 2 || cc == 3) && !X->ui->is_unsigned)
        X->incl = cc == 3;
    else if (c < 0 && (cc == 4 || cc == 5) && !X->ui->is_unsigned)
        X->incl = cc == 5;
    else if (c > 0 && cc == 6 && (X->ui->is_unsigned || ut != vir::Type::I32))
        X->incl = false;
    else if (c < 0 && cc == 8 && ut != vir::Type::I32)
        X->incl = false;
    else if (cc == 1 && power_of_two &&
             (c > 0 || !X->ui->is_unsigned || X->counts_to_zero))
        X->incl = false; /* != : the span must also be a multiple of the step */
    else
        return vectorize_reject(S, "an exit test that is not <, <=, >, >=, != "
                                   "in the direction of the step");
    if (ut == vir::Type::Ptr && cc >= 2 && cc <= 5)
        return vectorize_reject(S, "an exit test that is not <, <=, >, >=, != "
                                   "in the direction of the step");
    if (ac > (1 << 20))
        return vectorize_reject(S, "a step too large");
    X->c = c, X->ac = ac;
    return true;
}

/* a condition anded onto *more (0: none yet) */
void condition_and(State *S, uint32_t b, uint32_t *more, uint32_t m)
{
    if (*more) {
        *more = insn_append(S, b, vir::Op::And, vir::Type::I32, 0, *more, m, 0);
    } else {
        *more = m;
    }
}

/* VPRE: the span, and the test that enters the vector loop; d gets the span */
bool preheader_build(State *S, const ExitTest &X, uint32_t *d,
                     NewTerminator *terminator)
{
    const vir::Function *f = S->f;
    uint32_t pre = S->preheader_block, u0 = scalar_make(S, X.u, Mode::Entry),
             n0 = 0, more = 0, guard = 0;

    if (X.counts_to_zero) {
        n0 = constant_integer(S, pre, f->insns[X.u].type, 0);
    } else {
        n0 = scalar_make(S, X.n, Mode::Entry);
    }
    if (!u0 || !n0)
        return false;
    vir::Type ut = f->insns[X.u].type;
    bool ptr = ut == vir::Type::Ptr;

    if (ut == vir::Type::I32) {
        uint32_t fl = 2;
        if (!X.ui->is_unsigned)
            fl |= vir::VirInsnFlagMs;
        u0 = insn_append(S, pre, vir::Op::Ext, vir::Type::I64, fl, u0, 0, 0);
        n0 = insn_append(S, pre, vir::Op::Ext, vir::Type::I64, fl, n0, 0, 0);
    } else if (
        X.cc ==
        6) { /* (64 bits, unsigned: the span is the difference only when it is not negative) */
        more = insn_append(S, pre, vir::Op::Icmp, vir::Type::I32, 7, u0, n0, 0);
    } else if (X.cc == 8) {
        more = insn_append(S, pre, vir::Op::Icmp, vir::Type::I32, 7, n0, u0, 0);
    } else if (X.cc >= 2 && X.cc <= 5) {
        /* (64 bits, signed: n - u can wrap to a span the loop never runs, as from
           INT64_MAX - 7 to INT64_MIN + 8; it goes on at all only while u cc n) */
        more =
            insn_append(S, pre, vir::Op::Icmp, vir::Type::I32, X.cc, u0, n0, 0);
    }
    for (uint32_t i = 0; i < S->none; i++) { /* a step that is a value: 1 */
        uint32_t o = S->one[i];
        vir::Type ot = addend_type(f->insns[o].type);
        uint32_t m = insn_append(S, pre, vir::Op::Icmp, vir::Type::I32, 0, o,
                                 constant_integer(S, pre, ot, 1), 0);

        condition_and(S, pre, &more, m);
    }
    vir::Op difference = vir::Op::Sub;
    if (ptr)
        difference = vir::Op::Psub;
    if (X.c > 0) {
        *d = insn_append(S, pre, difference, vir::Type::I64, 0, n0, u0, 0);
    } else {
        *d = insn_append(S, pre, difference, vir::Type::I64, 0, u0, n0, 0);
    }
    if (X.cc == 1 && X.ac > 1) {
        uint32_t low =
            insn_append(S, pre, vir::Op::And, vir::Type::I64, 0, *d,
                        constant_integer(S, pre, vir::Type::I64, X.ac - 1), 0);
        uint32_t m =
            insn_append(S, pre, vir::Op::Icmp, vir::Type::I32, 0, low,
                        constant_integer(S, pre, vir::Type::I64, 0), 0);

        condition_and(S, pre, &more, m);
    }
    if (X.incl)
        *d = insn_append(S, pre, vir::Op::Add, vir::Type::I64, 0, *d,
                         constant_integer(S, pre, vir::Type::I64, 1), 0);
    guard = insn_append(S, pre, vir::Op::Icmp, vir::Type::I32, 5, *d,
                        constant_integer(S, pre, vir::Type::I64,
                                         static_cast<int64_t>(S->chunk) * X.ac),
                        0);
    if (more)
        guard = insn_append(S, pre, vir::Op::And, vir::Type::I32, 0, guard,
                            more, 0);
    if (!*d || !guard)
        return false;
    *terminator = NewTerminator{.op = vir::Op::Brif,
                                .x = guard,
                                .y = S->vector_header_block,
                                .z = S->join_block};
    return true;
}

/* VPH: the iterations done on lanes, nv */
uint32_t vector_count_make(State *S, uint32_t d, int64_t ac)
{
    uint32_t vph = S->vector_header_block, nv = d;

    if (ac != 1) {
        nv = insn_append(S, vph, vir::Op::Add, vir::Type::I64, 0, nv,
                         constant_integer(S, vph, vir::Type::I64, ac - 1), 0);
        if (std::has_single_bit(static_cast<uint64_t>(ac))) {
            uint32_t shift = 0;
            for (int64_t v = ac; v > 1; v >>= 1)
                shift++;
            nv =
                insn_append(S, vph, vir::Op::Lshr, vir::Type::I64, 0, nv,
                            constant_integer(S, vph, vir::Type::I64, shift), 0);
        } else {
            nv = insn_append(S, vph, vir::Op::Udiv, vir::Type::I64, 0, nv,
                             constant_integer(S, vph, vir::Type::I64, ac), 0);
        }
    }
    return insn_append(S, vph, vir::Op::And, vir::Type::I64, 0, nv,
                       constant_integer(S, vph, vir::Type::I64,
                                        -static_cast<int64_t>(S->chunk)),
                       0);
}

/* VB's parameters but the addresses' (address_make makes those): operand 0 from VPH, 1 from VB
   (set at the end) */
uint32_t body_parameters_make(State *S, uint32_t nv)
{
    const vir::Function *f = S->f;
    uint32_t vb = S->vector_body_block, z = 0,
             cnt = parameter_new(S, vb, vir::Type::I64, nv, 0, 0);

    for (uint32_t i = 0; i < S->nind; i++) {
        uint32_t p = S->ind[i];

        S->indb[i] = parameter_new(S, vb, f->insns[p].type,
                                   incoming(S, p, S->predecessor), 0, 0);
    }
    for (uint32_t i = 0; i < S->reduction_count; i++) {
        uint32_t p = S->reductions[i].parameter;

        if (f->insns[p].type == S->fty) {
            S->reductions[i].accumulator = parameter_new(
                S, vb, S->fty, incoming(S, p, S->predecessor), 0, 0);
            continue;
        }
        if (!z) {
            uint32_t vph = S->vector_header_block;

            z = insn_append(S, vph, vir::Op::Vsplat, vector_type(S, S->ity), 0,
                            constant_integer(S, vph, S->ity, 0), 0, 0);
        }
        S->reductions[i].accumulator =
            parameter_new(S, vb, vector_type(S, S->ity), z, 0, 0);
    }
    for (uint32_t i = 0; i < S->nfold; i++) {
        uint32_t p = S->fold[i].p;

        S->fold[i].acc = parameter_new(S, vb, f->insns[p].type,
                                       incoming(S, p, S->predecessor), 0, 0);
    }
    for (uint32_t i = 0; i < S->ncarry; i++) {
        uint32_t p = S->carry[i].p;

        S->carry[i].par = parameter_new(S, vb, f->insns[p].type,
                                        incoming(S, p, S->predecessor), 0, 0);
    }
    return cnt;
}

/* The operand of an ordered float sum is a load, and the loop stores nothing: each lane is then
 * a scalar load that the add reads from memory (addss x, [mem]), in place of a vector load and an
 * extract and a move per lane.  The sum's rounding order is the scalar loop's either way. */
bool ordered_load_direct(State *S, uint32_t operand)
{
    const vir::Insn &load = S->insn(operand);

    if (load.op != vir::Op::Load || (load.flags & vir::VirInsnFlagVol) ||
        info_get(S, load.a)->step != static_cast<int64_t>(S->esz))
        return false;
    uint32_t stores = 0;

    for (const auto &entry : common::vspan(S->accesses.data(), S->access_count))
        stores += entry.store;
    return !stores;
}

/* a reduction's update on lanes: a float's lanes consumed in order, an integer's added */
bool reduction_update_build(State *S, uint32_t q, const vir::Insn &in)
{
    uint32_t vb = S->vector_body_block, x = 0;

    for (uint32_t k = 0; k < S->reduction_count; k++) {
        Reduction *R = &S->reductions[k];

        if (R->update != q)
            continue;
        bool real = S->insn(R->parameter).type == S->fty;
        bool direct = real && ordered_load_direct(S, R->operand);

        if (!direct && !(x = vector_make(S, R->operand)))
            return false;
        if (real) {
            /* Preserve the scalar recurrence, including rounding at every step. */
            uint32_t acc = R->accumulator;
            bool left = in.a == R->parameter;

            for (uint32_t lane = 0; lane < S->vf; lane++) {
                uint32_t val = 0;
                if (direct) {
                    const vir::Insn &load = S->insn(R->operand);
                    bool rev = false;
                    uint32_t address = address_make(S, R->operand, &rev);

                    if (!address)
                        return false;
                    if (lane)
                        address = insn_append(
                            S, vb, vir::Op::Ptradd, vir::Type::Ptr, 0, address,
                            constant_integer(S, vb, vir::Type::I64,
                                             static_cast<int64_t>(lane) *
                                                 S->esz),
                            0);
                    val = insn_append(S, vb, vir::Op::Load, load.type,
                                      load.flags, address, load.b, 0);
                } else {
                    val = insn_append(S, vb, vir::Op::Vextract, S->fty, 0, x,
                                      lane, 0);
                }
                if (left) {
                    acc = insn_append(S, vb, in.op, S->fty, in.flags, acc, val,
                                      0);
                } else {
                    acc = insn_append(S, vb, in.op, S->fty, in.flags, val, acc,
                                      0);
                }
            }
            R->accumulator_next = acc;
        } else {
            R->accumulator_next = insn_append(
                S, vb, in.op, vector_type(S, S->ity), 0, R->accumulator, x, 0);
        }
    }
    return true;
}

/* load q on lanes, where the scalar loop has it */
bool load_build(State *S, uint32_t q, const vir::Insn &in)
{
    uint32_t vb = S->vector_body_block, a = 0, x = 0;
    bool rev = false;

    if (S->infos[q].kind == Kind::W32) {
        if (!(a = address_make(S, q, &rev)))
            return false;
        x = insn_append(S, vb, vir::Op::Load, vir::Type::I32x4,
                        in.flags & ~static_cast<uint32_t>(vir::VirInsnFlagMs),
                        a, 0, 0); /* vector: tag 0 (M2) */
        if (rev)
            x = insn_append(S, vb, vir::Op::Vrev, vir::Type::I32x4, 0, x, 0, 0);
        S->infos[q].lanes = x;
        return x != 0;
    }
    if (S->infos[q].kind != Kind::Vec)
        return true;
    if (info_get(S, in.a)->kind == Kind::Scalar) {
        std::array<uint32_t, 8> val = {};
        for (uint32_t lane = 0; lane < S->vf; lane++) {
            uint32_t budget = 256;
            if (!(a = lane_expression_rebuild(S, in.a, lane, &budget)))
                return false;
            val[lane] = insn_append(S, vb, vir::Op::Load, in.type, in.flags, a,
                                    in.b, 0);
        }
        x = lanes_join(S, val.data(), in.type);
        S->infos[q].lanes = x;
        return x != 0;
    }
    if (!(a = address_make(S, q, &rev)))
        return false;
    int64_t stride = info_get(S, in.a)->step;
    if (stride != static_cast<int64_t>(S->esz) &&
        stride != -static_cast<int64_t>(S->esz))
        x = lanes_gather(S, in, a, stride);
    else
        x = insn_append(S, vb, vir::Op::Load, vector_type(S, in.type),
                        in.flags & ~static_cast<uint32_t>(vir::VirInsnFlagMs),
                        a, 0, 0); /* vector: tag 0 (M2) */
    if (rev && S->lg != 1)
        x = insn_append(S, vb, vir::Op::Vrev, vector_type(S, in.type), 0, x, 0,
                        0);
    S->infos[q].lanes = x;
    return x != 0;
}

/* store q of lanes */
bool store_build(State *S, uint32_t q, const vir::Insn &in)
{
    uint32_t vb = S->vector_body_block, a = 0, x = 0;
    bool rev = false;

    if (!(x = vector_make(S, in.b)) || !(a = address_make(S, q, &rev)))
        return false;
    if (rev && S->lg != 1)
        x = insn_append(S, vb, vir::Op::Vrev, S->insn(x).type, 0, x, 0, 0);
    int64_t stride = info_get(S, in.a)->step;
    if (stride != static_cast<int64_t>(S->esz) &&
        stride != -static_cast<int64_t>(S->esz)) {
        for (uint32_t lane = 0; lane < S->vf; lane++) {
            uint32_t addr = a;
            if (lane)
                addr = insn_append(
                    S, vb, vir::Op::Ptradd, vir::Type::Ptr, 0, a,
                    constant_integer(S, vb, vir::Type::I64, lane * stride), 0);
            uint32_t val = insn_append(S, vb, vir::Op::Vextract,
                                       S->insn(in.b).type, 0, x, lane, 0);
            insn_append(S, vb, vir::Op::Store, vir::Type::Void, in.flags, addr,
                        val, 0);
        }
    } else {
        insn_append(S, vb, vir::Op::Store, vir::Type::Void, in.flags, a, x, 0);
    }
    return !S->why;
}

/* the body on lanes, in the scalar loop's order */
bool body_build(State *S)
{
    const vir::Function *f = S->f;

    for (uint32_t i = 0; i < S->loop_block_count && !S->why; i++) {
        BodyRange r = block_body(f, S->loop_blocks[i]);

        for (uint32_t q = r.first; q < r.end && !S->why; q++) {
            vir::Insn in = f->insns[q];
            bool ok = true;

            if (in.op == vir::Op::Load && S->infos[q].lanes)
                continue;
            if (in.op == vir::Op::Load)
                ok = load_build(S, q, in);
            else if (in.op == vir::Op::Store)
                ok = store_build(S, q, in);
            else if (S->infos[q].kind == Kind::Redupd)
                ok = reduction_update_build(S, q, in);
            if (!ok)
                return false;
        }
    }
    return !S->why;
}

/* the ordered reductions: each lane's recurrence in turn */
bool folds_build(State *S)
{
    for (auto &entry : S->fold_range())
        entry.cur = entry.acc;
    for (uint32_t lane = 0; lane < S->vf; lane++) {
        std::array<uint32_t, 8> nx;
        for (uint32_t i = 0; i < S->nfold; i++) {
            uint32_t budget = 256;
            nx[i] = lane_recurrence_rebuild(S, S->fold[i].next, lane, &budget);
            if (!nx[i])
                return false;
        }
        for (uint32_t i = 0; i < S->nfold; i++)
            S->fold[i].cur = nx[i];
    }
    for (auto &entry : S->fold_range()) {
        entry.last = entry.cur;
        parameter_operand_set(S, entry.acc, 1, entry.last);
    }
    return true;
}

/* The vector body a second time, in the same block: the loop then runs two vector iterations a
 * trip (the scalar loop takes up to 2 * vf - 1 elements instead of vf - 1; the count is made a
 * multiple of 2 * vf).  A value of the body that a parameter's next value is read as in the
 * copy: the offset and the inductions advanced by one vector iteration, the pointers likewise,
 * a sum's accumulator the first copy's result.  Copies in the order of the originals, so no
 * access passes another.  A body with a call or an asm (a list of extra words), or too long, is
 * left as it is (unrolled stays false); the count is still a multiple of 2 * vf then. */
void body_unroll(State *S)
{
    vir::Function *f = S->f;
    uint32_t vb = S->vector_body_block;
    constexpr uint32_t LIMIT = 192;
    std::array<uint32_t, 2 * LIMIT + 96> from = {}, to = {};
    std::array<uint32_t, LIMIT> body = {};
    uint32_t n = 0, nb = 0;

    if (S->unroll == 1)
        return;
    for (uint32_t v = S->first_staged; v < f->insn_count; v++) {
        if (S->block_of[v] != vb || f->insns[v].op == vir::Op::Bparam)
            continue;
        vir::Op op = f->insns[v].op;
        if (nb == LIMIT || op == vir::Op::Call || op == vir::Op::Asm ||
            op == vir::Op::Asmgoto || op == vir::Op::Invoke ||
            op == vir::Op::Switch || op == vir::Op::Ibr)
            return;
        body[nb++] = v;
    }
    if (S->offset_par) {
        from[n] = S->offset_par;
        to[n++] =
            insn_append(S, vb, vir::Op::Add, vir::Type::I64, 0, S->offset_par,
                        constant_integer(S, vb, vir::Type::I64, 16), 0);
    }
    for (uint32_t i = 0; i < S->nind; i++) {
        vir::Type ty = f->insns[S->ind[i]].type;

        if (!S->ind_read[i] && (ty == vir::Type::I32 || ty == vir::Type::I64))
            continue;
        from[n] = S->indb[i];
        to[n++] = insn_append(
            S, vb, add_op(ty), ty, 0, S->indb[i],
            constant_integer(S, vb, addend_type(ty),
                             static_cast<int64_t>(
                                 static_cast<uint64_t>(S->indk[i]) * S->vf)),
            0);
    }
    for (uint32_t i = 0; i < S->npin; i++)
        if (!S->pin[i].offset) {
            from[n] = S->pin[i].par;
            to[n++] = insn_append(
                S, vb, vir::Op::Ptradd, vir::Type::Ptr, 0, S->pin[i].par,
                constant_integer(S, vb, vir::Type::I64,
                                 info_get(S, S->pin[i].a)->step * S->vf),
                0);
        }
    for (const auto &reduction :
         common::vspan(S->reductions.data(), S->reduction_count)) {
        from[n] = reduction.accumulator;
        to[n++] = reduction.accumulator_next;
    }
    uint32_t params = n;

    for (uint32_t k = 0; k < nb; k++) {
        vir::Insn in = f->insns[body[k]];
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &in, false);
        while (uint32_t *word = vir::operand_iterator_next(&it))
            for (uint32_t m = n; m-- > 0;)
                if (from[m] == *word) {
                    *word = to[m];
                    break;
                }
        uint32_t c =
            insn_append(S, vb, in.op, in.type, in.flags, in.a, in.b, in.c);
        if (!c)
            return;
        from[n] = body[k];
        to[n++] = c;
    }
    for (uint32_t r = 0; r < S->reduction_count; r++)
        for (uint32_t m = params; m < n; m++)
            if (from[m] == S->reductions[r].accumulator_next) {
                S->reductions[r].accumulator_next = to[m];
                break;
            }
    S->unrolled = true;
}

/* the inductions step four iterations; the counter; VB's terminator */
bool latch_build(State *S, uint32_t cnt, NewTerminator *terminator)
{
    const vir::Function *f = S->f;
    uint32_t vb = S->vector_body_block;

    body_unroll(S);
    S->trip = S->vf;
    if (S->unrolled)
        S->trip = 2 * S->vf;

    for (uint32_t i = 0; i < S->nind; i++) {
        uint32_t p = S->ind[i];
        vir::Type ty = f->insns[p].type;

        if (ty != vir::Type::I32 && ty != vir::Type::I64)
            S->ind_read[i] = true;
        if (!S->ind_read[i]) { /* only the join reads it: induction_final */
            parameter_operand_set(S, S->indb[i], 1, S->indb[i]);
            S->indn[i] = 0;
            continue;
        }
        S->indn[i] = insn_append(
            S, vb, add_op(ty), ty, 0, S->indb[i],
            constant_integer(S, vb, addend_type(ty),
                             static_cast<int64_t>(
                                 static_cast<uint64_t>(S->indk[i]) * S->trip)),
            0);
        parameter_operand_set(S, S->indb[i], 1, S->indn[i]);
    }
    for (const auto &reduction :
         common::vspan(S->reductions.data(), S->reduction_count))
        parameter_operand_set(S, reduction.accumulator, 1,
                              reduction.accumulator_next);
    for (uint32_t i = 0; i < S->npin; i++)
        if (!S->pin[i].offset)
            parameter_operand_set(
                S, S->pin[i].par, 1,
                insn_append(
                    S, vb, vir::Op::Ptradd, vir::Type::Ptr, 0, S->pin[i].par,
                    constant_integer(S, vb, vir::Type::I64,
                                     info_get(S, S->pin[i].a)->step * S->trip),
                    0));
    uint32_t guard = 0;
    if (S->offset_par) { /* the offset runs to the bytes the vector iterations cover */
        uint32_t end = insn_append(
            S, S->vector_header_block, vir::Op::Shl, vir::Type::I64, 0,
            S->nv_count,
            constant_integer(S, S->vector_header_block, vir::Type::I64, S->lg),
            0);
        uint32_t next = insn_append(
            S, vb, vir::Op::Add, vir::Type::I64, 0, S->offset_par,
            constant_integer(S, vb, vir::Type::I64, 16 * (S->trip / S->vf)), 0);
        parameter_operand_set(S, S->offset_par, 1, next);
        parameter_operand_set(S, cnt, 1, cnt); /* (nothing reads it any more) */
        guard =
            insn_append(S, vb, vir::Op::Icmp, vir::Type::I32, 1, next, end, 0);
    } else {
        uint32_t cntn =
            insn_append(S, vb, vir::Op::Add, vir::Type::I64, 0, cnt,
                        constant_integer(S, vb, vir::Type::I64,
                                         -static_cast<int64_t>(S->trip)),
                        0);
        parameter_operand_set(S, cnt, 1, cntn);
        guard = insn_append(S, vb, vir::Op::Icmp, vir::Type::I32, 1, cntn,
                            constant_integer(S, vb, vir::Type::I64, 0), 0);
    }
    if (!guard)
        return false;
    *terminator = NewTerminator{
        .op = vir::Op::Brif, .x = guard, .y = vb, .z = S->vector_exit_block};
    return true;
}

/* induction i after the vector iterations: when the body reads it, the loop's value; else its
 * start plus the elements the iterations cover times its step, made after the loop, so that
 * the induction is not carried through it */
uint32_t induction_final(State *S, uint32_t i, uint32_t init)
{
    vir::Type ty = S->f->insns[S->ind[i]].type;
    uint32_t vx = S->vector_exit_block, n = S->nv_count;

    if (S->ind_read[i])
        return S->indn[i];
    if (ty == vir::Type::I32)
        n = insn_append(S, vx, vir::Op::Trunc, ty, 0, n, 0, 0);
    uint32_t m = insn_append(S, vx, vir::Op::Mul, ty, 0, n,
                             constant_integer(S, vx, ty, S->indk[i]), 0);
    return insn_append(S, vx, add_op(ty), ty, 0, init, m, 0);
}

/* VX and J: H's parameters after the vector iterations (operand 0: none were run); jp gets
   J's parameter per parameter of H */
bool join_build(State *S, uint32_t *jp)
{
    const vir::Function *f = S->f;
    const vir::Block *h = &f->blocks[S->header];
    uint32_t vx = S->vector_exit_block;

    for (uint32_t k = 0; k < h->parameter_count; k++) {
        uint32_t p = h->first + k, init = incoming(S, p, S->predecessor),
                 fin = 0;

        for (uint32_t i = 0; i < S->nind; i++)
            if (S->ind[i] == p)
                fin = induction_final(S, i, init);
        for (uint32_t i = 0; i < S->reduction_count; i++)
            if (S->reductions[i].parameter == p) {
                if (f->insns[p].type == S->fty) {
                    fin = S->reductions[i].accumulator_next;
                    break;
                }
                fin = insn_append(S, vx, vir::Op::Vreduce, S->ity, 0,
                                  S->reductions[i].accumulator_next, 0, 0);
                fin = insn_append(S, vx, vir::Op::Add, S->ity, 0, init, fin, 0);
            }
        for (const auto &entry : common::vspan(S->carry.data(), S->ncarry))
            if (entry.p == p)
                fin = entry.last;
        for (const auto &entry : S->fold_range())
            if (entry.p == p)
                fin = entry.last;
        if (!fin || k == 40)
            return vectorize_reject(S, "a parameter without a final value");
        jp[k] =
            parameter_new(S, S->join_block, f->insns[p].type, init, fin, init);
        if (!jp[k])
            return false;
    }
    return true;
}

/* Two accesses that step by one element each iteration (one stride, one element size) cannot
 * meet unless their first elements are less than a vector apart: the distance of the two starts
 * decides, as LLVM's diff checks do, in place of the ranges of the whole loop (which overlap
 * whenever the arrays do, though the accesses are many elements apart).  *hit is the test (1:
 * keep the scalar loop), or 0 when the pair needs the ranges; false on failure.
 * The distance in elements: 0 is the same element (decided statically), |d| >= vf is far enough
 * (dependences_check's rule). */
bool distance_check_build(State *S, uint32_t x, uint32_t y, uint32_t *hit)
{
    uint32_t vph = S->vector_header_block;

    *hit = 0;
    if (x >= 64 || y >= 64)
        return true;
    uint32_t ax = S->insn(S->accesses[x].insn).a,
             ay = S->insn(S->accesses[y].insn).a;
    int64_t step = info_get(S, ax)->step;

    if (step != info_get(S, ay)->step ||
        (step != static_cast<int64_t>(S->esz) &&
         step != -static_cast<int64_t>(S->esz)))
        return true;
    uint32_t sx = scalar_make(S, ax, Mode::T0),
             sy = scalar_make(S, ay, Mode::T0);

    if (!sx || !sy)
        return false;
    uint32_t bytes = S->vf * S->esz;
    uint32_t d =
        insn_append(S, vph, vir::Op::Psub, vir::Type::I64, 0, sx, sy, 0);
    uint32_t shifted =
        insn_append(S, vph, vir::Op::Add, vir::Type::I64, 0, d,
                    constant_integer(S, vph, vir::Type::I64, bytes - 1), 0);
    uint32_t close =
        insn_append(S, vph, vir::Op::Icmp, vir::Type::I32, 6, shifted,
                    constant_integer(S, vph, vir::Type::I64, 2 * bytes - 1), 0);
    uint32_t apart =
        insn_append(S, vph, vir::Op::Icmp, vir::Type::I32, 1, d,
                    constant_integer(S, vph, vir::Type::I64, 0), 0);

    *hit =
        insn_append(S, vph, vir::Op::And, vir::Type::I32, 0, close, apart, 0);
    return *hit != 0;
}

/* VPH's terminator: an index that would wrap, or a pair of ranges that meet: the loop stays
   scalar */
bool header_checks_build(State *S, uint32_t nv, NewTerminator *terminator)
{
    uint32_t vph = S->vector_header_block, span = 0, any = 0;

    if (!S->nchk && !S->nwrap) {
        *terminator = NewTerminator{
            .op = vir::Op::Br, .x = S->vector_body_block, .y = 0, .z = 0};
        return true;
    }
    for (uint32_t i = 0; i < S->nwrap; i++) {
        uint32_t m = index_wraps(S, S->wrap[i].value, S->wrap[i].step, nv);

        if (!m)
            return false;
        if (any) {
            any =
                insn_append(S, vph, vir::Op::Or, vir::Type::I32, 0, any, m, 0);
        } else {
            any = m;
        }
    }
    if (S->nchk)
        span = insn_append(S, vph, vir::Op::Shl, vir::Type::I64, 0, nv,
                           constant_integer(S, vph, vir::Type::I64, S->lg), 0);
    for (uint32_t i = 0; i < S->nchk; i++) {
        uint32_t l0 = 0, h0 = 0, l1 = 0, h1 = 0;
        uint32_t hit = 0;

        if (!distance_check_build(S, S->chk[i].a, S->chk[i].b, &hit))
            return false;
        if (hit) { /* one stride and one element size: the starts' distance decides */
            if (any) {
                any = insn_append(S, vph, vir::Op::Or, vir::Type::I32, 0, any,
                                  hit, 0);
            } else {
                any = hit;
            }
            continue;
        }
        if (!range_compute(S, S->chk[i].a, span, &l0, &h0) ||
            !range_compute(S, S->chk[i].b, span, &l1, &h1))
            return false;
        uint32_t below =
            insn_append(S, vph, vir::Op::Icmp, vir::Type::I32, 6, l0, h1, 0);
        uint32_t above =
            insn_append(S, vph, vir::Op::Icmp, vir::Type::I32, 6, l1, h0, 0);
        uint32_t m = insn_append(S, vph, vir::Op::And, vir::Type::I32, 0, below,
                                 above, 0);
        if (any) {
            any =
                insn_append(S, vph, vir::Op::Or, vir::Type::I32, 0, any, m, 0);
        } else {
            any = m;
        }
    }
    if (!any)
        return false;
    *terminator = NewTerminator{.op = vir::Op::Brif,
                                .x = any,
                                .y = S->join_block,
                                .z = S->vector_body_block};
    return true;
}

/* block b's terminator with every branch to old replaced by one to to, staged as b's new
   terminator; false when b ends in another kind of branch */
bool terminator_redirect(State *S, uint32_t b, uint32_t old, uint32_t to,
                         uint32_t arguments)
{
    const vir::Function *f = S->f;
    vir::Insn t = f->insns[vir::block_terminator(f, b)];

    if (t.op == vir::Op::Br) {
        t.a = to;
        t.c = arguments;
    } else if (t.op == vir::Op::Brif) {
        if (t.b == old)
            t.b = to;
        if (t.c == old)
            t.c = to;
    } else {
        return false;
    }
    uint32_t v =
        insn_append(S, VIR_BLOCK_NONE, t.op, t.type, t.flags, t.a, t.b, t.c);
    if (!v)
        return false;
    S->terminator_override[b] = v;
    return true;
}

/* the loop headed by S->header (its blocks, P, the latch and the exit set): analysed and, when
   it can be, vectorized */
bool loop_vectorize(State *S)
{
    const vir::Function *f = S->f;
    uint32_t H = S->header, nv = 0, cnt = 0;
    std::array<uint32_t, 40> jp;
    std::array<NewTerminator, 5> term;

    S->nfold = S->ncarry = S->gather_count = S->access_count =
        S->invariant_load_count = S->reduction_count = S->nind = S->nstep =
            S->nchk = S->nwrap = S->npin = S->none = S->offset_par = 0,
    S->pos = 0;
    S->ind_read.fill(false);
    S->unrolled = false;
    S->first_staged = f->insn_count;
    if (!lanes_choose(S))
        return false;
    /* H's parameters */
    const vir::Block *h = &f->blocks[H];
    if (h->parameter_count > 40)
        return vectorize_reject(S, "a parameter without a final value");
    for (uint32_t k = 0; k < h->parameter_count; k++)
        if (!header_parameter_classify(S, h->first + k))
            return false;
    /* the instructions, in the order they run */
    for (uint32_t i = 0; i < S->loop_block_count; i++) {
        uint32_t b = S->loop_blocks[i], tt = vir::block_terminator(f, b);
        BodyRange r = block_body(f, b);

        for (uint32_t q = r.first; q < r.end; q++)
            if (!insn_classify(S, q))
                return false;
        if (tt && f->insns[tt].op == vir::Op::Brif) {
            Info *x = info_get(S, f->insns[tt].a);

            if (x->use_count < 0xffff)
                x->use_count++;
        }
    }
    if (!S->access_count && !S->reduction_count && !S->nfold)
        return vectorize_reject(S, "nothing to vectorize: no store and no sum");
    bool st = S->reduction_count != 0, fold = S->nfold != 0;

    for (const auto &entry : common::vspan(S->accesses.data(), S->access_count))
        st = st || entry.store;
    if (!st && !fold)
        return vectorize_reject(S, "nothing to vectorize: no store and no sum");
    /* An ordered reduction takes its lanes out one by one, in order: by itself it is the scalar
     * loop with a vector load in front.  Measured on arm64 (TSVC s314, s316: a maximum by
     * compare and select, nine times slower than the scalar loop); x86-64 is left as its
     * lowering was written. */
    if (!st && !S->x64)
        return vectorize_reject(S,
                                "only an ordered reduction: nothing to pack");
    for (uint32_t i = 0; i < S->reduction_count; i++)
        if (info_get(S, S->reductions[i].parameter)->use_count != 1 ||
            info_get(S, S->reductions[i].update)->use_count != 0)
            return vectorize_reject(S, "a sum used inside the loop");
    if (S->lg == 1 && !halves_check(S))
        return false;
    if (!dependences_check(S))
        return false;
    ExitTest X;
    if (!exit_test_read(S, &X))
        return false;
    /* P must be redirected: a br or a brif to H */
    uint32_t pt = vir::block_terminator(f, S->predecessor);
    if (!pt ||
        (f->insns[pt].op != vir::Op::Br && f->insns[pt].op != vir::Op::Brif))
        return vectorize_reject(S, "an entry that is not a branch");

    /* (the five blocks and every edge block a brif to a block with parameters makes, all
       indices of the per-block scratch: room for them before any is made) */
    if (S->next_block + 32 > VIR_MAX_BLK)
        return vectorize_reject(S, "too many blocks");

    /* ---- build ---- */
    vir::location_add(S->f,
                      location_of(f, vir::block_terminator(f, S->test_block)));
    S->preheader_block = block_new(S);
    S->vector_header_block = block_new(S);
    S->vector_body_block = block_new(S);
    S->vector_exit_block = block_new(S);
    S->join_block = block_new(S);
    uint32_t d = 0;
    S->unroll = 1;
    if (!S->ncarry && !S->nfold)
        S->unroll = 2;
    S->chunk = S->vf * S->unroll;
    if (!preheader_build(S, X, &d, &term[0]))
        return false;
    if (!(nv = vector_count_make(S, d, X.ac)))
        return false;
    S->nv_count = nv;
    if (!(cnt = body_parameters_make(S, nv)) || S->why)
        return false;
    if (!body_build(S))
        return false;
    for (uint32_t i = 0; i < S->ncarry; i++) {
        if (!S->carry[i].last && !vector_make(S, S->carry[i].p))
            return false;
        parameter_operand_set(S, S->carry[i].par, 1, S->carry[i].last);
    }
    if (!folds_build(S) || !latch_build(S, cnt, &term[2]) ||
        !join_build(S, jp.data()))
        return false;
    term[3] =
        NewTerminator{.op = vir::Op::Br, .x = S->join_block, .y = 0, .z = 0};
    if (!header_checks_build(S, nv, &term[1]))
        return false;
    /* the terminators, with the edges' blocks; J goes to H with jp */
    const std::array<uint32_t, 4> blocks = {
        S->preheader_block, S->vector_header_block, S->vector_body_block,
        S->vector_exit_block};
    for (uint32_t i = 0; i < 4; i++)
        if (!block_terminate(S, blocks[i], term[i]))
            return false;
    uint32_t args = vir::extra_add(S->f, jp.data(), h->parameter_count);
    if (!insn_append(S, S->join_block, vir::Op::Br, vir::Type::Void, 0, H, 0,
                     args))
        return false;
    /* commit: P enters at VPRE; H's entry is J */
    if (!terminator_redirect(S, S->predecessor, H, S->preheader_block, 0))
        return false;
    S->loop_first[H] = S->preheader_block, S->loop_end[H] = S->next_block;
    return true;
}

/* ---- the packed byte OR ---- */

/* Pack the complete 16-byte chunks of a short, fixed-trip unsigned byte OR.  The scalar loop
   handles the remaining bytes and carries the original seed. */
bool byte_or_reduce(State *S)
{
    const vir::Function *f = S->f;
    uint32_t h = S->header, pre = S->predecessor,
             pt = vir::block_terminator(f, pre);
    if (!pt)
        return false;
    vir::Insn entry = f->insns[pt];
    if (entry.op != vir::Op::Br || entry.a != h)
        return false;
    vir::Insn branch = f->insns[vir::block_terminator(f, h)];
    if (branch.op != vir::Op::Brif)
        return false;
    uint32_t cond = branch.a;
    vir::Insn cmp = f->insns[cond];
    if (cmp.op != vir::Op::Icmp)
        return false;
    uint32_t index = cmp.a;
    int64_t limit = 0, initial = 0;
    if (f->insns[index].op != vir::Op::Bparam || S->block_of[index] != h ||
        !integer_constant(f, cmp.b, &limit))
        return false;
    /* Normalize the common i < count and i <= last forms. */
    uint32_t cc = cmp.flags & 15;
    if (branch.b == S->exit)
        cc = inverse_condition[cc];
    if ((cc != 2 && cc != 3 && cc != 6 && cc != 7) || limit < 0 || limit > 256)
        return false;
    auto count = static_cast<uint32_t>(limit);
    if (cc == 3 || cc == 7)
        count++;
    if (count < 16 || count > 256)
        return false;

    const vir::Block *hk = &f->blocks[h];
    uint32_t acc = 0;
    for (uint32_t p = hk->first; p < hk->first + hk->parameter_count; p++) {
        if (p == index)
            continue;
        if (acc || f->insns[p].type != vir::Type::I32)
            return false;
        acc = p;
    }
    if (!acc)
        return false;
    if (!integer_constant(f, incoming(S, index, S->predecessor), &initial) ||
        initial)
        return false;
    uint32_t step = incoming(S, index, S->latch);
    uint32_t update = incoming(S, acc, S->latch);
    vir::Insn add = f->insns[step], merge = f->insns[update];
    if (add.op != vir::Op::Add || add.a != index ||
        !integer_constant(f, add.b, &initial) || initial != 1 ||
        merge.op != vir::Op::Or)
        return false;
    uint32_t left = merge.a, right = merge.b, load = left;
    if (left == acc)
        load = right;
    if ((left != acc && right != acc) || f->insns[load].op != vir::Op::Load ||
        (f->insns[load].flags & (vir::VirInsnFlagVol | vir::VirInsnFlagMs | 3)))
        return false;
    uint32_t addr = f->insns[load].a;
    vir::Insn ptr = f->insns[addr];
    if (ptr.op != vir::Op::Ptradd || ptr.b != index)
        return false;
    uint32_t base = ptr.a;
    if (base >= S->value_count ||
        (S->block_of[base] != VIR_BLOCK_NONE && S->in_loop[S->block_of[base]]))
        return false;
    /* Only the header test may execute on the final (empty) iteration.
       All loop-body operations must belong to the matched expression. */
    for (auto b : S->loop_blocks_range()) {
        BodyRange r = block_body(f, b);

        for (uint32_t q = r.first; q < r.end; q++) {
            bool matched = false;
            if (b == h) {
                matched = q == cond;
            } else {
                matched = q == step || q == addr || q == load || q == update;
            }
            if (!matched)
                return false;
        }
    }
    if (S->block_of[load] == VIR_BLOCK_NONE || !S->in_loop[S->block_of[load]])
        return false;
    /* (what replaces the loop takes its test's location, DESIGN-vir-optimizer 2) */
    vir::location_add(S->f, location_of(f, vir::block_terminator(f, h)));
    uint32_t packed = 0;
    for (uint32_t off = 0; off + 16 <= count; off += 16) {
        uint32_t p = base;
        if (off)
            p = insn_append(S, pre, vir::Op::Ptradd, vir::Type::Ptr, 0, base,
                            constant_integer(S, pre, vir::Type::I64, off), 0);
        uint32_t pair =
            insn_append(S, pre, vir::Op::Load, vir::Type::I64x2, 3, p, 0, 0);
        if (packed) {
            packed = insn_append(S, pre, vir::Op::Or, vir::Type::I64x2, 0,
                                 packed, pair, 0);
        } else {
            packed = pair;
        }
    }
    uint32_t lo =
        insn_append(S, pre, vir::Op::Vextract, vir::Type::I64, 0, packed, 0, 0);
    uint32_t hi =
        insn_append(S, pre, vir::Op::Vextract, vir::Type::I64, 0, packed, 1, 0);
    uint32_t bits =
        insn_append(S, pre, vir::Op::Or, vir::Type::I64, 0, lo, hi, 0);
    for (uint32_t shift = 32; shift >= 8; shift /= 2) {
        uint32_t hi2 =
            insn_append(S, pre, vir::Op::Lshr, vir::Type::I64, 0, bits,
                        constant_integer(S, pre, vir::Type::I64, shift), 0);
        bits =
            insn_append(S, pre, vir::Op::Or, vir::Type::I64, 0, bits, hi2, 0);
    }
    uint32_t byte = /* (the low byte, zero-extended) */
        insn_append(S, pre, vir::Op::Ext, vir::Type::I32, 0, bits, 0, 0);
    uint32_t seed = incoming(S, acc, pre);
    std::array<uint32_t, 2> changed = {
        insn_append(S, pre, vir::Op::Or, vir::Type::I32, 0, seed, byte, 0),
        constant_integer(S, pre, f->insns[index].type, count & ~15u)};
    if (!changed[0] || !changed[1])
        return false;
    /* P's br passes the new seed and the index after the packed bytes */
    std::array<uint32_t, 256> args;
    if (hk->parameter_count > args.size())
        return false;
    for (uint32_t k = 0; k < hk->parameter_count; k++) {
        uint32_t p = hk->first + k;

        if (p == acc) {
            args[k] = changed[0];
        } else if (p == index) {
            args[k] = changed[1];
        } else {
            args[k] = incoming(S, p, pre);
        }
    }
    return terminator_redirect(
        S, pre, h, h, vir::extra_add(S->f, args.data(), hk->parameter_count));
}

/* ---- loop constants ---- */

/* The loop's constants that cost instructions each time round, made once in front of it (block
 * pre, which only the loop follows): a symbol's address, a float constant, a compare's bound
 * that is no immediate.  Only in a loop without calls (they would need callee-saved registers),
 * at most 6, and only as the operands named here: a call's callee and a block copy's size stay
 * constants.  This is the one place VIR hoists anything (PLAN-vir.md: no LICM in 1.0);
 * -fhoist-loop-constants, on at -O2 */

/* the operands of in that may be pinned: bit 0 a, 1 b, 2 c */
uint32_t pinnable_operands(const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Load:
        if (in.flags & vir::VirInsnFlagVol)
            return 0;
        return 1;
    case vir::Op::Ptradd:
        return 1;
    case vir::Op::Store:
        if (in.flags & vir::VirInsnFlagVol)
            return 0;
        return 3;
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fcmp:
        return 3;
    case vir::Op::Fma:
        return 7;
    case vir::Op::Select:
        if (in.type == vir::Type::F32 || in.type == vir::Type::F64)
            return 6;
        return 0;
    case vir::Op::Icmp:
        return 2;
    default:
        return 0;
    }
}

/* constant c is worth a register: a symbol's address, a float but +0, a compare's bound that
   is no immediate */
bool constant_is_pinned(const State *S, const vir::Insn &user,
                        const vir::Insn &c)
{
    if (c.op ==
        vir::Op::
            Iconst) { /* (a compare's bound: add and sub take 12 bits, or 12 shifted by 12) */
        uint64_t u = 0;
        if (c.type == vir::Type::I32) {
            u = static_cast<uint64_t>(
                static_cast<int64_t>(static_cast<int32_t>(c.b)));
        } else {
            u = static_cast<uint64_t>(c.b) | static_cast<uint64_t>(c.c) << 32;
        }
        uint64_t a = u;
        if (static_cast<int64_t>(u) < 0)
            a = 0 - u;
        if (S->x64) /* (a compare takes a 32-bit immediate: the bound stays a constant) */
            return user.op == vir::Op::Icmp && c.type != vir::Type::Ptr &&
                   u != static_cast<uint64_t>(static_cast<int32_t>(u));
        return user.op == vir::Op::Icmp && c.type != vir::Type::Ptr &&
               (a & ~0xfffull) && (a & ~0xfff000ull);
    }
    if (c.op == vir::Op::Fconst)
        return c.b || c.c;
    return c.op == vir::Op::Symaddr;
}

/* the value in block pre that stands for constant v */
uint32_t constant_pin_make(State *S, uint32_t pre, uint32_t v)
{
    vir::Insn c = S->insn(v);

    if (c.op == vir::Op::Symaddr)
        return insn_append(S, pre, vir::Op::Ptradd, vir::Type::Ptr, 0, v,
                           constant_integer(S, pre, vir::Type::I64, 0), 0);
    if (c.op == vir::Op::Iconst)
        return insn_append(S, pre, vir::Op::Add, c.type, 0, v,
                           constant_integer(S, pre, c.type, 0), 0);
    if (c.type == vir::Type::F32)
        return insn_append(
            S, pre, vir::Op::Bitcast, vir::Type::F32, 0,
            constant_integer(S, pre, vir::Type::I32, static_cast<int32_t>(c.b)),
            0, 0);
    return insn_append(S, pre, vir::Op::Bitcast, vir::Type::F64, 0,
                       constant_integer(S, pre, vir::Type::I64,
                                        static_cast<int64_t>(
                                            static_cast<uint64_t>(c.b) |
                                            static_cast<uint64_t>(c.c) << 32)),
                       0, 0);
}

void loop_constants_pin(State *S, uint32_t pre)
{
    vir::Function *f = S->f;
    std::array<uint32_t, 6> from, to;
    uint32_t n = 0;

    for (auto b : S->loop_blocks_range()) {
        BodyRange r = block_body(f, b);

        for (uint32_t q = r.first; q < r.end; q++)
            if (vir::opcode_info(f->insns[q].op).effects &
                (vir::VirEffectC | vir::VirEffectA | vir::VirEffectT))
                return;
    }
    /* a vector splat of a constant (_mm256_set1_epi16(1)): made once in front of the loop,
       equal ones once (a vector constant costs a move, a transfer and a broadcast) */
    std::array<uint32_t, 4> splat_from, splat_to;
    uint32_t splats = 0;

    for (auto b : S->loop_blocks_range()) {
        BodyRange r = block_body(f, b);

        for (uint32_t q = r.first; q < r.end; q++) {
            vir::Insn in = f->insns[q];

            if (in.op == vir::Op::Vsplat &&
                S->block_of[in.a] == VIR_BLOCK_NONE) {
                uint32_t operand = in.a, j = 0;
                for (; j < splats; j++)
                    if (splat_from[j] == operand &&
                        f->insns[splat_to[j]].type == in.type)
                        break;
                if (j == splats) {
                    if (splats == 4)
                        continue;
                    splat_from[j] = operand;
                    /* (a pinned value takes the location of its first user) */
                    vir::location_add(f, location_of(f, q));
                    splat_to[j] = insn_append(S, pre, vir::Op::Vsplat, in.type,
                                              in.flags, operand, in.b, in.c);
                    if (!splat_to[j])
                        return;
                    splats++;
                }
                if (S->replacement_count == MAX_REPLACEMENTS)
                    continue;
                S->replacement[2 * S->replacement_count] = q;
                S->replacement[2 * S->replacement_count + 1] = splat_to[j];
                S->replacement_count++;
                f->insns[q] =
                    vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
                continue;
            }
            uint32_t m = pinnable_operands(in);
            for (size_t k = 0; k < 3; k++) {
                if (!(m >> k & 1))
                    continue;
                uint32_t *w = &(&f->insns[q].a)[k], v = *w, j = 0;

                if (S->block_of[v] != VIR_BLOCK_NONE ||
                    !constant_is_pinned(S, in, f->insns[v]))
                    continue;
                for (j = 0; j < n && from[j] != v; j++)
                    ;
                if (j == n) {
                    if (n == 6)
                        continue;
                    vir::location_add(f, location_of(f, q));
                    uint32_t x = constant_pin_make(S, pre, v);
                    if (!x)
                        return;
                    from[n] = v, to[n++] = x;
                }
                (&f->insns[q].a)[k] = to[j];
            }
        }
    }
}

/* ---- the loops ---- */

/*
 * A loop tested at its end: blocks from H, each with one way in, joined by `br` up to one
 * that ends in `brif` back to H (through an edge's block).  A header that is its own latch is
 * the one-block case.
 */
bool bottom_tested_find(State *S, uint32_t H)
{
    const vir::Function *f = S->f;
    uint32_t cur = H, n = 0;

    while (n < 63) {
        uint32_t tt = vir::block_terminator(f, cur);
        if (!tt)
            return false;
        vir::Insn t = f->insns[tt];

        S->loop_blocks[n++] = cur;
        if (t.op == vir::Op::Brif) {
            bool back_b = vectorize_back(f, t.b, H),
                 back_c = vectorize_back(f, t.c, H);
            if (back_b == back_c)
                return false;
            uint32_t back = t.c;
            S->exit = t.b;
            if (back_b)
                back = t.b, S->exit = t.c;
            S->test_block = cur, S->bottom_tested = true;
            S->latch = cur;
            if (back != H) { /* (an edge's block: the latch, in the loop) */
                S->loop_blocks[n++] = back;
                S->latch = back;
            }
            S->loop_block_count = n;
            return true;
        }
        if (t.op != vir::Op::Br || t.a == H ||
            f->blocks[t.a].predecessor_count != 1 ||
            predecessor(f, t.a, 0) != cur || f->blocks[t.a].parameter_count)
            return false;
        cur = t.a;
    }
    return false;
}

/* a loop tested in its header H: a chain of blocks from one of its brif's targets back to H */
bool top_tested_find(State *S, uint32_t H)
{
    const vir::Function *f = S->f;
    vir::Insn t = f->insns[vir::block_terminator(f, H)];

    for (int arm = 0; arm < 2; arm++) {
        uint32_t cur = t.b, other = t.c, prev = H, n = 1;
        if (arm)
            cur = t.c, other = t.b;

        /* (H's brif straight back to H, through an edge's block, is no chain: as on the pre-IR) */
        if (edge_block_target(f, cur) == H)
            continue;
        S->loop_blocks[0] = H;
        while (cur != H && n < 64 && f->blocks[cur].predecessor_count == 1 &&
               predecessor(f, cur, 0) == prev &&
               !f->blocks[cur].parameter_count) {
            uint32_t tt = vir::block_terminator(f, cur);
            if (!tt || f->insns[tt].op != vir::Op::Br)
                break;
            S->loop_blocks[n++] = cur;
            prev = cur, cur = f->insns[tt].a;
        }
        if (cur == H && n > 1) {
            S->loop_block_count = n, S->latch = prev, S->exit = other;
            return true;
        }
    }
    return false;
}

/* the report line of -fvir-vectorize-report */
void loop_report(const State *S, uint32_t H, const char *what)
{
    const char *name = S->ctx->vectorize_report;

    if (name)
        fprintf(stderr, "vec: %s: loop b%u: %s\n", name, H, what);
}

/*
 * The new blocks in front of their loop's header, as on the pre-IR (its vectorizer put them
 * there in the layout, and `split` each edge's block right after the block it leaves): VPRE, its
 * edges, VPH, its edges, VB, its edge, VX, J.  canon keeps that order when every block comes
 * after its immediate dominator.  The blocks are renumbered and the branches' targets with them.
 */
void blocks_place(State *S)
{
    vir::Function *f = S->f;
    uint32_t n = f->block_count, m = 0, *order = vectorize_arrays.block_order,
             *renumbered = vir::context_get()->bs[7];

    if (n == S->old_block_count)
        return;
    for (uint32_t b = 0; b < S->old_block_count; b++) {
        uint32_t first = S->loop_first[b];

        if (first != VIR_BLOCK_NONE)
            for (uint32_t main = first; main < first + 5; main++) {
                order[m++] = main;
                for (uint32_t e = first + 5; e < S->loop_end[b]; e++)
                    if (S->edge_source[e] == main)
                        order[m++] = e;
            }
        order[m++] = b;
    }
    if (m != n) /* (every new block is a loop's) */
        VBUG("vectorize: a new block that no loop placed");
    for (uint32_t i = 0; i < n; i++) {
        renumbered[order[i]] = i;
        vectorize_arrays.blocks[i] = f->blocks[order[i]];
    }
    /* a labeladdr is a constant, in no block: its block too (computed goto) */
    for (uint32_t v = 1; v < f->constant_count; v++)
        if (f->insns[v].op == vir::Op::Labeladdr && f->insns[v].a < n)
            f->insns[v].a = renumbered[f->insns[v].a];
    for (uint32_t i = 0; i < n; i++) {
        f->blocks[i] = vectorize_arrays.blocks[i];
        const vir::Block *k = &f->blocks[i];

        for (uint32_t q = k->first; q < k->first + k->insn_count; q++) {
            vir::OperandIterator it;
            uint32_t *p = nullptr;

            if (f->insns[q].op == vir::Op::Nop)
                continue;
            vir::operand_iterator_init(&it, f, &f->insns[q], true);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < n)
                    *p = renumbered[*p];
        }
    }
}

/* where a staged instruction goes in its block: parameters, the rest, the terminator (a loop
   constant made in J is staged after J's br) */
int staged_phase(vir::Op op)
{
    if (op == vir::Op::Bparam)
        return 0;
    if (op == vir::Op::Br || op == vir::Op::Brif)
        return 2;
    return 1;
}

/* PLAN-debuginfo D5a': in each block the loop's vectorization made (the checks, the vector loop),
   a variable the loop assigns has no value: the vector loop computes no scalar of it, and the
   value from before would be wrong.  A record before the block's first staged instruction that
   is not a parameter, which the editor carries to its copy.  Staged: [first_insn, insn_count),
   blocks [first_block, next_block). */
void debug_values_cleared(State *S, uint32_t first_insn, uint32_t first_block)
{
    vir::Function *f = S->f;
    uint32_t n = 0, end = f->insn_count;

    if (!f->debug_value_count)
        return;
    /* the variables the loop assigns, once each */
    uint32_t *variables = vectorize_arrays.variables;
    for (const auto &d : common::vspan(f->debug_values, f->debug_value_count))
        if (d.before < first_insn && S->block_of[d.before] != VIR_BLOCK_NONE &&
            S->in_loop[S->block_of[d.before]])
            variables[n++] = d.variable;
    std::sort(variables, variables + n,
              [](uint32_t x, uint32_t y) { return x < y; });
    n = static_cast<uint32_t>(std::unique(variables, variables + n) -
                              variables);
    for (uint32_t b = first_block; n && b < S->next_block; b++) {
        uint32_t first = 0;

        for (uint32_t v = first_insn; v < end && !first; v++)
            if (S->block_of[v] == b && staged_phase(f->insns[v].op) != 0)
                first = v;
        for (uint32_t i = 0;
             first && i < n && f->debug_value_count < VIR_MAX_DEBUG_VALUE; i++)
            f->debug_values[f->debug_value_count++] =
                vir::DebugValue{.before = first,
                                .variable = variables[i],
                                .value = 0,
                                .sequence = 0,
                                .constant = {}};
    }
}

/* the staged instructions given their blocks, the predecessors rebuilt; whether f changed */
bool staging_commit(State *S, uint32_t staged_first)
{
    vir::Function *f = S->f;
    uint32_t staged_end = f->insn_count, *order = vectorize_arrays.order,
             *count = vir::context_get()->bs[10];
    uint32_t nb = S->next_block;

    if (staged_end == staged_first && !S->replacement_count)
        return false;
    /* the staged values by block (a counting sort), parameters before the rest */
    for (uint32_t b = 0; b <= nb; b++)
        count[b] = 0;
    for (uint32_t v = staged_first; v < staged_end; v++)
        if (S->block_of[v] != VIR_BLOCK_NONE)
            count[S->block_of[v] + 1]++;
    for (uint32_t b = 1; b <= nb; b++)
        count[b] += count[b - 1];
    for (int phase = 0; phase < 3;
         phase++) /* parameters, the rest, the terminator */
        for (uint32_t v = staged_first; v < staged_end; v++)
            if (S->block_of[v] != VIR_BLOCK_NONE &&
                staged_phase(f->insns[v].op) == phase)
                order[count[S->block_of[v]]++] = v;
    /* (count[b] is now where block b's run ends) */
    vir::Editor ed(f);
    auto staged_copy = [&](uint32_t b) {
        uint32_t start = 0;
        if (b)
            start = count[b - 1];
        for (uint32_t i = start; i < count[b]; i++)
            ed.copy(order[i]);
    };
    for (uint32_t b = 0; b < S->old_block_count; b++) {
        uint32_t start = 0;
        if (b)
            start = count[b - 1];
        if (count[b] == start && !S->terminator_override[b])
            continue;
        uint32_t first = f->blocks[b].first, last = vir::block_terminator(f, b);
        ed.block_restart(b);
        for (uint32_t i = first; i < last; i++)
            ed.copy(i);
        staged_copy(b);
        if (S->terminator_override[b]) {
            ed.copy(S->terminator_override[b]);
        } else {
            ed.copy(last);
        }
    }
    for (uint32_t b = S->old_block_count; b < nb; b++) {
        if (ed.block_add(0) != b) {
            vir::context_get()->fail = true; /* (blocks already restarted) */
            return false;
        }
        staged_copy(b);
    }
    for (uint32_t i = 0; i < S->replacement_count; i++)
        ed.replace(S->replacement[2 * i], S->replacement[2 * i + 1]);
    if (ed.failed) { /* (blocks already restarted: the function is not as it was) */
        vir::context_get()->fail = true;
        return false;
    }
    blocks_place(S);
    S->ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool vectorize_run(vir::Function *f, vir::PassContext *ctx)
{
    if (ctx->no_vectorize && ctx->no_hoist_loop_constants)
        return false;
    if (!vir::cfg_build(f))
        return false;
    vectorize_arrays_init();
    static thread_local State S;
    S = State{.f = f,
              .ctx = ctx,
              .infos = vectorize_arrays.infos,
              .value_count = f->insn_count,
              .block_of = f->scratch,
              .touched = vectorize_arrays.touched,
              .in_loop = vectorize_arrays.in_loop,
              .x64 = f->target == vir::Target::X8664linux,
              .old_block_count = f->block_count,
              .next_block = f->block_count,
              .replacement = vectorize_arrays.replacement,
              .terminator_override = vir::context_get()->bs[11],
              .loop_first = vir::context_get()->bs[8],
              .loop_end = vir::context_get()->bs[9],
              .edge_source = vir::context_get()->bs[6]};
    uint32_t *candidates = vectorize_arrays.candidates, nh = 0;

    for (uint32_t v = 0; v < f->insn_count; v++)
        S.block_of[v] = VIR_BLOCK_NONE;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        S.terminator_override[b] = 0;
        S.loop_first[b] = VIR_BLOCK_NONE;
        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            S.block_of[i] = b;
        uint32_t t = vir::block_terminator(f, b);
        if (k->predecessor_count == 2 && t &&
            (f->insns[t].op == vir::Op::Brif || f->insns[t].op == vir::Op::Br))
            candidates[nh++] = b;
    }
    uint32_t staged_first = f->insn_count;

    for (uint32_t c = 0; c < nh && !S.out_of_memory; c++) {
        uint32_t H = candidates[c], t = vir::block_terminator(f, H);
        bool found = false, done = false;

        S.bottom_tested = false, S.test_block = H, S.why = nullptr;
        S.parameter_count =
            0; /* (a loop's new parameters are its own: its br lists are made) */
        if (f->insns[t].op == vir::Op::Br) {
            found = bottom_tested_find(&S, H);
        } else {
            found = top_tested_find(&S, H);
        }
        if (!found || vectorize_back(f, S.exit, H))
            continue;
        S.header = H;
        S.latch_index = 2;
        for (uint32_t i = 0; i < 2; i++)
            if (predecessor(f, H, i) == S.latch)
                S.latch_index = i;
        if (S.latch_index > 1)
            continue;
        S.predecessor_index = 1 - S.latch_index;
        S.predecessor = predecessor(f, H, S.predecessor_index);
        if (S.predecessor == S.latch)
            continue;
        for (auto b : S.loop_blocks_range())
            S.in_loop[b] = 1;
        if (!ctx->no_vectorize && !S.bottom_tested && byte_or_reduce(&S)) {
            loop_report(&S, H, "vectorized byte OR");
        } else {
            uint32_t mark_insns = f->insn_count, mark_blocks = S.next_block,
                     mark_parameters = S.parameter_count,
                     mark_extra = f->extra_count,
                     mark_locations = f->location_count;

            done = !ctx->no_vectorize && loop_vectorize(&S);
            if (!done) { /* (what it staged goes, its location run too) */
                f->insn_count = mark_insns, S.next_block = mark_blocks,
                S.parameter_count = mark_parameters,
                f->extra_count = mark_extra;
                f->location_count = mark_locations;
                S.terminator_override[S.predecessor] = 0;
            }
            if (!ctx->no_hoist_loop_constants && (done || !S.bottom_tested)) {
                uint32_t pt = vir::block_terminator(f, S.predecessor);

                if (done)
                    loop_constants_pin(&S, S.join_block);
                else if (f->insns[pt].op == vir::Op::Br && f->insns[pt].a == H)
                    loop_constants_pin(&S, S.predecessor);
            }
            if (done)
                debug_values_cleared(&S, mark_insns, mark_blocks);
            if (!ctx->no_vectorize) {
                if (done) {
                    loop_report(&S, H, "vectorized");
                } else if (S.ctx->vectorize_report) {
                    std::array<char, 200> why;
                    const char *reason = S.why;
                    if (!reason)
                        reason = "?";
                    snprintf(why.data(), why.size(), "no: %s", reason);
                    loop_report(&S, H, why.data());
                }
            }
        }
        for (auto b : S.loop_blocks_range())
            S.in_loop[b] = 0;
        for (uint32_t k = 0; k < S.touched_count; k++)
            S.infos[S.touched[k]] = Info{};
        S.touched_count = 0;
    }
    if (S.out_of_memory) { /* (the function is at VIR's limits: it fails as the editing layer's would) */
        vir::context_get()->fail = true;
        return false;
    }
    return staging_commit(&S, staged_first);
}

} // namespace vir
