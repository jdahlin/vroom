/*
 * vectorize (doc/PLAN-vir-passes.md P6, the port of codegen/vir/vectorize.cpp, byte-reduction.cpp
 * and loop-constants.cpp): the loop vectorizer (SPEC-vir.md 7.5), the
 * packed byte OR, and the loop constants made once in front of a loop.
 *
 * A loop it takes: innermost; the header H has two predecessors (P outside, the latch) and ends
 * in `brif icmp(u, n)` with u linear in the iteration and n invariant; the body is a chain of
 * blocks with one way in and one way out.  Every parameter of H is an induction (p + K each
 * iteration), a reduction of integers, a shifted value or an ordered reduction (of floats, a
 * chosen value).  The instructions are pure, loads
 * or stores; a load or store of 4 or 8 bytes has a constant element-aligned stride.  Indexed reads
 * require proven separation from every written object; invariant reads must be unreachable by
 * the loop's stores.
 *
 * A loop of bytes does eight a time, two rounds each trip.  What it leaves, up to 15 bytes and all of
 * a shorter count, is vectorize-rest's: the same once more on the loop left, four a time (a row of
 * a mask is often shorter than 16: Skia's coverage of a path's edge).  Not where addresses are
 * compared at run time: that would be done twice.
 *
 * A loop whose memory is all of 2-byte integers and that computes with more than those (a sound
 * filter's sums, a mix of samples clamped to a sample) has lanes of 32 bits, `words`: what the
 * 16-bit lanes refuse is looked at once more so.  The accesses are of the next element, or read
 * both halves of a pair (`t[i]`, `t[i + 1]`, i += 2).  x86-64's alone: it is made of its
 * punpcklwd, packssdw and pmaddwd.
 *
 * Registers of 256 and 512 bits (PassContext::loop_vector_bytes, what the CPU does best): the loop is made
 * as for 128 bits, of vectors of f32x4 and so on that only say what the lanes are; insn_append writes
 * each as the target's instruction on the wide register, whose VIR types have no lanes.  Only loops of 32-
 * and 64-bit lanes side by side in memory; one with an operation that the target does not have wide is
 * done again at half the width (too_wide).  vectorize-rest then takes what it leaves 128 bits a time, once.
 *
 * A reduction of integers (Join) starts in each lane from what changes nothing and is joined at the
 * exit: a sum; one of 8 bytes of 4-byte elements, widened two lanes at a time; and, or, xor; the
 * smallest or largest.  Sums and and, or, xor may have up to four terms a round (`r = r ^ i ^ a[i]`).
 * A counter whose lanes are read is a vector of its own that each trip adds to, for two of them.
 * A loop that only sums bytes, or how far two bytes are apart, does 16 a
 * round (psadbw; 8 through 2-byte lanes where there is none).  One that sums products of two bytes, or
 * of two 2-byte elements where there is no pmaddwd, does 8.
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
 * comparison (MASK), a reduction's parameter (RED) or its update (REDUPD).  `exact` says the linear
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
#include "loop-constants.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"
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
constexpr uint32_t MAX_ROUNDS = 4; /* vector iterations in one trip */

/* loads, or stores, of every field of an array's records, one of each field a round: whole vectors
   and shuffles between those and the fields' lanes.  Four elements side by side of a longer row
   (`m[i][0]` to `m[i][3]`) are such a record, with a vector of each round's row */
struct Record {
    std::array<uint32_t, 4> fields =
        {}; /* the accesses' instructions, by address */
    uint32_t count = 0;
    uint32_t made_at = 0; /* the first of the loads, the last of the stores */
    int64_t apart = 16;   /* the bytes from one vector to the next */
};
constexpr uint32_t RECORDS_MAX = 16;

/* how an integer reduction joins two values.  Each may be done in any order, lane by lane:
   sums wrap */
enum class Join : uint8_t {
    Sum,
    WideSum,   /* i32 lanes added to i64 ones */
    NarrowSum, /* elements of 1 or 2 bytes, products of two, or how far two bytes are apart, added in
                  wider lanes */
    Bits,      /* and, or, xor */
    Extremum   /* the smallest or the largest */
};

/* a term that a round joins to a reduction: update = the value before <op> operand */
struct Term {
    uint32_t update = 0, operand = 0;
};

struct Reduction {
    uint32_t parameter = 0, update = 0, operand = 0, accumulator = 0,
             accumulator_next = 0;
    /* Sum, Bits: the terms in front of the last (`r = r ^ i ^ a[i]`), in the order they run */
    std::array<Term, 3> terms = {};
    uint32_t term_count = 0;
    Join join = Join::Sum;
    vir::Op bits = vir::Op::Or; /* Bits: which */
    uint32_t picks = 0;         /* Extremum: x is taken when `x picks y` */
    bool is_signed = false;     /* WideSum: the lanes are sign-extended */
    uint32_t other =
        0; /* NarrowSum: the byte subtracted, or the other factor; 0 none */
    bool is_product = false;           /* ... which of them */
    vir::Type lanes = vir::Type::Void; /* of the accumulators */
    uint32_t start = 0;                /* what those start from (in VPH) */
    /* sums_split: the accumulators of the second round and those behind it, and what they are next */
    std::array<uint32_t, MAX_ROUNDS - 1> more = {}, more_next = {};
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
constexpr uint32_t MIN_CHECKS = 8, MAX_CHECKS = 48; /* pairs of ranges */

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
    uint32_t *variables;   /* -g: the variables a vectorized loop assigns */
};
thread_local Arrays vectorize_arrays;

void vectorize_arrays_init()
{
    Arrays *a = &vectorize_arrays;

    if (a->variables) /* (the last reservation: a failed one is tried again) */
        return;
    a->infos = static_cast<Info *>(port::vreserve(
        static_cast<size_t>(vir::MAX_INS) * sizeof(Info), "vir: vectorize"));
    a->touched = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(vir::MAX_INS) * 4, "vir: vectorize"));
    a->in_loop = static_cast<uint8_t *>(
        port::vreserve(static_cast<size_t>(vir::MAX_BLK), "vir: vectorize"));
    a->candidates = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(vir::MAX_BLK) * 4, "vir: vectorize"));
    a->order = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(vir::MAX_INS) * 4, "vir: vectorize"));
    a->replacement = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(MAX_REPLACEMENTS) * 8, "vir: vectorize"));
    a->block_order = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(vir::MAX_BLK) * 4, "vir: vectorize"));
    a->variables = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(vir::MAX_DEBUG_VALUE) * 4, "vir: vectorize"));
}

/* an instruction's operands a, b, c and their records */
using OperandValues = std::array<uint32_t, 3>;
using Operands = std::array<Info *, 3>;

struct State {
    vir::Function *f{};
    vir::PassContext *ctx{};
    vir::alias::Pointers pointers;
    Info *infos{};
    uint32_t
        value_count{}; /* the function's values before the pass: the records' range */
    uint32_t *
        block_of{}; /* per value (f->scratch): its block; vir::BLOCK_NONE a constant */
    uint32_t *touched{};
    uint32_t touched_count{};
    bool out_of_memory{};
    uint8_t *in_loop{};                     /* per block: in the loop */
    std::array<uint32_t, 64> loop_blocks{}; /* the loop's blocks, H first */
    uint32_t loop_block_count{};
    uint32_t header{}, predecessor{}, latch{}, exit{}, predecessor_index{},
        latch_index{}; /* header, entry predecessor, latch, exit; their slots in H's predecessors */
    uint32_t test_block{}; /* ends in the exit test: the header, or the latch */
    bool
        bottom_tested{}; /* ... the latch: the body runs before the first test */
    const vir::TargetTraits *traits{};
    uint32_t preheader_block{}, vector_header_block{}, vector_body_block{},
        vector_exit_block{}, join_block{};
    std::array<Access, 64> accesses{};
    uint32_t access_count{};
    std::array<uint32_t, 64> gathers{};
    uint32_t gather_count{};
    std::array<Record, RECORDS_MAX> records{};
    uint32_t record_count{};
    std::array<uint32_t, 64> invariant_loads{}; /* loads taken as invariant */
    uint32_t invariant_load_count{};
    std::array<Reduction, 8> reductions{};
    uint32_t reduction_count{};
    struct Fold {
        uint32_t p, next, acc, last, cur;
    };
    std::array<Fold, 8> fold{};
    uint32_t nfold{};
    /* a value that a round takes from the one before: H's parameter p, or the load p of what the
       round before stored */
    struct Carry {
        uint32_t p, next; /* ... and what makes it for the next round */
        uint32_t par;     /* VB's: the lanes of `next` in the vector before */
        uint32_t lanes;   /* ... in this one */
        bool busy;
    };
    std::array<Carry, 8> carry{};
    uint32_t ncarry{};
    std::array<uint32_t, 32> ind{}, indb{},
        indn{}; /* H's inductions; VB's parameter and its next value */
    std::array<bool, 32> ind_read{}; /* the vector body reads VB's parameter */
    uint32_t nind{};
    std::array<int64_t, 32> indk{}; /* ... what an iteration adds */
    std::array<uint32_t, 8>
        one{}; /* steps that are values: the vector loop runs when each is 1 */
    uint32_t none{};
    std::array<uint32_t, 4> stepv{};
    std::array<int64_t, 4> stepc{};
    uint32_t nstep{}; /* lanes 0, c, 2c, 3c (in VPH) */
    /* a linear value whose lanes the body reads: VB's parameter for them, and its step */
    struct Series {
        uint32_t lanes = 0;
        int64_t step = 0;
    };
    std::array<Series, 2> series{};
    uint32_t series_count{};
    /* an access's index, or 64 + an invariant load's, and how far around it the other fields of its
       record are that are checked with it */
    struct Side {
        uint32_t access = 0;
        int64_t from = 0, to = 0;
    };
    struct Check {
        Side a, b;
        bool
            strict; /* they may not start at one element either: a load passes the store */
    };
    std::array<Check, MAX_CHECKS> chk{};
    uint32_t nchk{}; /* pairs whose ranges must not meet (run time) */
    struct Wrap {
        uint32_t value;
        int64_t step;
    };
    std::array<Wrap, 8> wrap{};
    uint32_t
        nwrap{}; /* u32 indexes taken as linear: the vector loop runs when none wraps in it */
    struct Pin {
        uint32_t a, par;
        bool rev;
        bool
            offset; /* par is the start plus the offset parameter, not a parameter */
    };
    std::array<Pin, 32> pin{};
    uint32_t npin{}; /* per address: VB's pointer to its four elements */
    uint32_t
        offset_par{}; /* VB's byte offset of the vector iterations (0: no address uses it) */
    uint32_t nv_count{}; /* the elements the vector iterations cover */
    uint32_t
        unroll{}; /* vector iterations a trip of the vector loop may hold: 1, 2 or 4 */
    uint32_t
        chunk{}; /* the count of elements is a multiple of this: vf * unroll */
    uint32_t trip{}; /* the elements one trip of the vector loop covers */
    uint32_t
        first_staged{}; /* the first instruction this loop's rewrite made */
    bool unrolled{};    /* the body is there `unroll` times */
    uint32_t sum_accumulators{}; /* what the target asks for (PassContext) */
    bool sums_split{}; /* each round adds to integer accumulators of its own */
    bool
        narrow_sums{}; /* the loop only adds up elements of 1 or 2 bytes (narrow_sums_match) */
    bool byte_sums{}; /* ... all of them unsigned bytes */
    bool
        half_sums{}; /* what the loop adds up is read for its low 16 bits (half_sums_match) */
    uint32_t vf{}, esz{},
        lg{};     /* lanes; an element's bytes in memory, their log2 */
    bool words{}; /* 32-bit lanes, of elements of 2 bytes */
    bool
        narrow_stores{}; /* 32-bit lanes, and stores of 2 bytes, each of a lane by itself */
    bool halves{};           /* 16-bit lanes, of elements of 2 bytes or 1 */
    uint32_t vector_bytes{}; /* of the registers: 16, 32 or 64 */
    bool too_wide{};         /* the loop may do on narrower ones */
    bool wide_rest{};        /* the rest of a loop on wide registers */
    bool
        rest{}; /* what a loop of eight bytes a time left, now four (vectorize-rest) */
    vir::Type ity{}, fty{}; /* ... its integer and float types */
    uint32_t pos{};
    const char *why{}; /* why not (NULL: so far, yes) */

    /* staging */
    uint32_t
        old_block_count{}; /* blocks before the pass; new ones count up from here */
    uint32_t next_block{};
    std::array<NewParameter, MAX_NEW_PARAMETERS> parameters{};
    uint32_t parameter_count{};
    uint32_t *replacement{};
    uint32_t replacement_count{};
    uint32_t *
        terminator_override{}; /* per old block (context bs): a staged terminator, 0 none */
    uint32_t *loop_first{},
        *loop_end{}; /* per old block (context bs): a vectorized loop's header:
                                        its new blocks [first, end), vir::BLOCK_NONE none */
    uint32_t *
        edge_source{}; /* per new block (context bs): an edge's block: the block it leaves */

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

bool vectorize_reject(State *state, const char *why)
{
    if (!state->why)
        state->why = why;
    return false;
}

uint32_t vectorize_reject_value(State *state, const char *why)
{
    vectorize_reject(state, why);
    return 0;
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
    return f->locations[lo - 1].source_location;
}

/* the predecessors of b (vir::cfg_build) */
uint32_t predecessor(const vir::Function *f, uint32_t b, uint32_t i)
{
    return f->extra[f->blocks[b].predecessor_first + i];
}

/* the value parameter p of block h gets from its predecessor q (whose br passes it) */
uint32_t incoming(const State *state, uint32_t p, uint32_t q)
{
    const vir::Function *f = state->f;
    uint32_t h = state->block_of[p], t = vir::block_terminator(f, q);

    return f->extra[f->insns[t].c + (p - f->blocks[h].first)];
}

/* b is an edge's own block: no parameters, a br alone, one predecessor; its target, or
   vir::BLOCK_NONE */
uint32_t edge_block_target(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];

    if (k->parameter_count || k->insn_count != 1 || k->predecessor_count != 1)
        return vir::BLOCK_NONE;
    const vir::Insn *t = &f->insns[k->first];
    if (t->op != vir::Op::Br)
        return vir::BLOCK_NONE;
    return t->a;
}

/* a branch to b goes back to h: b is h, or an edge's block in front of it */
bool vectorize_back(const vir::Function *f, uint32_t b, uint32_t h)
{
    return b == h || edge_block_target(f, b) == h;
}

/* ---- the records ---- */

Info *info_touch(State *state, uint32_t v)
{
    state->touched[state->touched_count++] = v;
    return &state->infos[v];
}

/* v's record; a value from outside the loop gets one on first sight */
Info *info_get(State *state, uint32_t v)
{
    static thread_local Info bad;
    const vir::Function *f = state->f;
    Info *x = nullptr;

    if (v >= state->value_count) {
        bad = Info{.kind = Kind::Bad};
        return &bad;
    }
    x = &state->infos[v];
    if (x->kind != Kind::None)
        return x;
    uint32_t b = state->block_of[v];
    const vir::Insn *q = &f->insns[v];
    if (b != vir::BLOCK_NONE &&
        state->in_loop
            [b]) { /* (used before it was classified: not in the chain's order) */
        bad = Info{.kind = Kind::Bad};
        return &bad;
    }
    info_touch(state, v);
    *x = Info{.kind = Kind::Inv, .is_exact = 1};
    if (b == vir::BLOCK_NONE && q->op == vir::Op::Iconst) {
        if (q->type == vir::Type::I32) {
            x->constant = static_cast<int64_t>(static_cast<int32_t>(q->b));
        } else {
            x->constant =
                static_cast<int64_t>(static_cast<uint64_t>(q->b) |
                                     static_cast<uint64_t>(q->c) << 32);
        }
    } else if (b == vir::BLOCK_NONE && q->op == vir::Op::Symaddr) {
        x->has_object = Object::Sym, x->object_value = q->a;
        x->constant = static_cast<int64_t>(static_cast<uint64_t>(q->b) |
                                           static_cast<uint64_t>(q->c) << 32);
    } else if (q->type == vir::Type::Ptr) {
        x->has_object = Object::Ptr, x->object_value = v;
    } else {
        x->term_value = v, x->term_factor = 1;
        for (uint32_t i = 0; i < state->none; i++)
            if (state->one[i] == v) /* (the vector loop runs when it is) */
                x->term_value = 0, x->term_factor = 0, x->constant = 1;
    }
    return x;
}

/* a constant */
bool info_is_constant(const Info *x)
{
    return x->kind == Kind::Inv && x->is_exact && !x->term_value &&
           x->has_object == Object::None;
}
/* what a comparison is that does not hold (0), or does (1) */
bool is_truth(const Info *x, int64_t value)
{
    return info_is_constant(x) && x->constant == value;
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
void info_opaque_set(const State *state, uint32_t q, Info *r)
{
    Object ok = r->has_object;
    uint32_t ov = r->object_value;

    *r = Info{.kind = Kind::Inv,
              .is_exact = 1,
              .use_count = r->use_count,
              .term_value = q,
              .term_factor = 1};
    if (state->insn(q).type == vir::Type::Ptr) {
        if (ok != Object::None) {
            r->has_object = ok, r->object_value = ov;
        } else {
            r->has_object = Object::Ptr, r->object_value = q;
            r->term_value = 0, r->term_factor = 0;
        }
    }
}

/* whether ty is the type of a scalar that the loop's integer lanes hold */
bool is_integer_lane(const State *state, vir::Type ty)
{
    if (state->halves) /* (the low half of either width) */
        return ty == vir::Type::I32 || ty == vir::Type::I64;
    return ty == state->ity;
}

/*
 * q is `m < w ? 0 : m - w` or `m >= w ? m - w : 0` with m a zero-extended 16-bit load and w
 * invariant (zlib's slide_hash): in 16-bit lanes a saturating subtraction.  Gives m and w.
 */
bool clamped_sub_match(State *state, uint32_t q, uint32_t *m, uint32_t *w)
{
    const vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    int64_t zero = 0;

    if (!state->halves || in.op != vir::Op::Select)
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
    if (!vir::alias::signed_constant(f, zero_arm, &zero) || zero)
        return false;
    vir::Insn difference = f->insns[difference_arm];
    /* an extension from 8 bits narrows the 16-bit lane: not this shape */
    if ((difference.op == vir::Op::Ext &&
         vir::insn_width_log2(difference.flags) >= 1) ||
        difference.op == vir::Op::Trunc)
        difference = f->insns[difference.a];
    if (difference.op != vir::Op::Sub)
        return false;
    *m = test.a;
    *w = test.b;
    vir::Insn load = f->insns[*m];
    return difference.a == *m && difference.b == *w &&
           load.op == vir::Op::Load && load.type == vir::Type::I32 &&
           vir::insn_width_log2(load.flags) == 1 &&
           !(load.flags & vir::VirInsnFlagMs) &&
           f->insns[*w].type == vir::Type::I32 &&
           info_get(state, *w)->kind == Kind::Inv;
}

bool defined_in_loop(const State *state, uint32_t v)
{
    const uint32_t b = state->block_of[v];
    return b != vir::BLOCK_NONE && state->in_loop[b];
}

/* the kind of an add, sub or ptradd */
void classify_additive(State *state, const vir::Insn &in, uint32_t q,
                       Operands &o, bool allinv, Info *r)
{
    if (info_is_linear(o[0]) && info_is_linear(o[1])) {
        int s = 1;
        if (in.op == vir::Op::Sub)
            s = -1;
        bool rep = info_combine(r, o[0], o[1], s);
        /* (two invariants of their own, a row's start and where this loop begins in it: together
           they are what q is in the first round) */
        if (!rep && !allinv && in.type != vir::Type::Ptr &&
            o[0]->has_object == Object::None &&
            o[1]->has_object == Object::None) {
            r->term_value = q, r->term_factor = 1, r->constant = 0;
            rep = true;
        }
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
            info_opaque_set(state, q, r);
        else if (!ex && in.type != vir::Type::I32)
            r->kind = Kind::Bad;
    } else if (is_integer_lane(state, in.type) && info_is_lane(o[0]) &&
               info_is_lane(o[1])) {
        r->kind = Kind::Vec;
    } else {
        r->kind = Kind::Bad;
    }
}

constexpr uint64_t NO_MAXIMUM = ~uint64_t{0};
uint64_t maximum_find(const State *state, uint32_t v, uint32_t budget);

/* the smaller or the larger of a and b, neither above 65535: in 16-bit lanes a saturating
   difference and a sum or a difference */
struct Extremum {
    uint32_t a = 0, b = 0;
    bool is_maximum = false;
    uint64_t most = 0;
};

/* x, a value of 16 bits at most, without what widens or narrows it */
uint32_t unwidened(const State *state, uint32_t x)
{
    for (const vir::Insn *in = &state->insn(x);
         in->op == vir::Op::Trunc ||
         (in->op == vir::Op::Ext && vir::insn_width_log2(in->flags) == 2);
         in = &state->insn(x))
        x = in->a;
    return x;
}

bool same_small_value(const State *state, uint32_t x, uint32_t y)
{
    int64_t k = 0, l = 0;

    x = unwidened(state, x), y = unwidened(state, y);
    return x == y || (vir::alias::signed_constant(state->f, x, &k) &&
                      vir::alias::signed_constant(state->f, y, &l) && k == l);
}

/* q is `a < b ? a : b` or the like, a and b known to be from 0 to 65535 (however they are
   compared, then) */
bool extremum_match(const State *state, uint32_t q, uint32_t budget,
                    Extremum *r)
{
    const vir::Insn &in = state->insn(q);

    if (!state->halves || in.op != vir::Op::Select)
        return false;
    const vir::Insn &test = state->insn(in.a);
    const uint32_t cc = test.flags & 15;
    if (test.op != vir::Op::Icmp || cc < 2 /* eq, ne */)
        return false;
    /* slt sle, sgt sge, ult ule, ugt uge */
    const bool is_less = cc == 2 || cc == 3 || cc == 6 || cc == 7;
    if (same_small_value(state, in.b, test.a) &&
        same_small_value(state, in.c, test.b))
        r->is_maximum = !is_less;
    else if (same_small_value(state, in.b, test.b) &&
             same_small_value(state, in.c, test.a))
        r->is_maximum = is_less;
    else
        return false;
    const uint64_t a = maximum_find(state, test.a, budget),
                   b = maximum_find(state, test.b, budget);
    if (a > 0xffff || b > 0xffff)
        return false;
    r->a = test.a, r->b = test.b;
    r->most = std::min(a, b);
    if (r->is_maximum)
        r->most = std::max(a, b);
    return true;
}

/* in is `(k - t) * a + t * b`, a mix of a and b: no more than k times the larger of them, where the
   products' own maxima would be twice that; else NO_MAXIMUM */
uint64_t mix_maximum(const State *state, const vir::Insn &in, uint32_t budget)
{
    const vir::Insn &x = state->insn(in.a), &y = state->insn(in.b);
    int64_t k = 0;

    if (in.op != vir::Op::Add || x.op != vir::Op::Mul || y.op != vir::Op::Mul)
        return NO_MAXIMUM;
    /* (either product may have the complement, on either side) */
    for (uint32_t way = 0; way < 8; way++) {
        std::array<uint32_t, 2> p = {x.a, x.b}, q = {y.a, y.b};
        if (way & 1)
            std::swap(p, q);
        if (way & 2)
            std::swap(p[0], p[1]);
        if (way & 4)
            std::swap(q[0], q[1]);
        const vir::Insn &complement = state->insn(p[0]);
        if (complement.op != vir::Op::Sub || complement.b != q[0] ||
            !vir::alias::signed_constant(state->f, complement.a, &k) || k < 0 ||
            maximum_find(state, q[0], budget - 1) > static_cast<uint64_t>(k))
            continue;
        const uint64_t a = maximum_find(state, p[1], budget - 1),
                       b = maximum_find(state, q[1], budget - 1);
        if (k > 0xffff || a > 0x7fff || b > 0x7fff)
            return NO_MAXIMUM;
        return static_cast<uint64_t>(k) * std::max(a, b);
    }
    return NO_MAXIMUM;
}

/* No value of v is above this, read as unsigned; NO_MAXIMUM: not known.  A 16-bit lane has the low
   bits alone, so a right shift is one of the lane where nothing can be above 65535: Skia's
   (a * b + 128) of two bytes is 65153 at most. */
uint64_t maximum_find(const State *state, uint32_t v, uint32_t budget)
{
    const vir::Insn &in = state->insn(v);
    int64_t k = 0;

    if (vir::alias::signed_constant(state->f, v, &k)) {
        if (k >= 0)
            return static_cast<uint64_t>(k);
        return NO_MAXIMUM;
    }
    if (!budget)
        return NO_MAXIMUM;
    const uint32_t bytes = 1U << vir::insn_width_log2(in.flags);
    uint64_t width = NO_MAXIMUM;
    if (bytes < 4)
        width = (uint64_t{1} << (8 * bytes)) - 1;
    const bool extends_sign = in.flags & vir::VirInsnFlagMs;
    if (in.op == vir::Op::Load && !extends_sign)
        return width;
    if (Extremum extremum; extremum_match(state, v, budget - 1, &extremum))
        return extremum.most;
    if (in.op != vir::Op::Ext && in.op != vir::Op::Trunc &&
        in.op != vir::Op::Add && in.op != vir::Op::Sub &&
        in.op != vir::Op::Mul && in.op != vir::Op::And &&
        in.op != vir::Op::Or && in.op != vir::Op::Xor &&
        in.op != vir::Op::Lshr && in.op != vir::Op::Ashr)
        return NO_MAXIMUM;
    const uint64_t mix = mix_maximum(state, in, budget);
    if (mix != NO_MAXIMUM)
        return mix;
    const uint64_t a = maximum_find(state, in.a, budget - 1);
    if (in.op == vir::Op::Trunc || in.op == vir::Op::Ext) {
        if (in.op == vir::Op::Trunc || (extends_sign && a <= width / 2))
            width = a;
        else if (extends_sign)
            return NO_MAXIMUM;
        else
            width = std::min(a, width);
        if (width > 0x7fffffff) /* (or the 32 bits may wrap) */
            return NO_MAXIMUM;
        return width;
    }
    if (in.op == vir::Op::Lshr || in.op == vir::Op::Ashr) {
        if (a == NO_MAXIMUM ||
            !vir::alias::signed_constant(state->f, in.b, &k) || k < 0 || k > 31)
            return NO_MAXIMUM;
        return a >> k;
    }
    const uint64_t b = maximum_find(state, in.b, budget - 1);
    if (in.op == vir::Op::And)
        return std::min(a, b);
    /* (255 - x and the like: the constant is the most, and x is no more) */
    if (in.op == vir::Op::Sub) {
        if (vir::alias::signed_constant(state->f, in.a, &k) && b <= a)
            return a;
        return NO_MAXIMUM;
    }
    if (a > 0xffffff || b > 0xffffff)
        return NO_MAXIMUM;
    uint64_t most = a + b;
    if (in.op == vir::Op::Mul)
        most = a * b;
    else if (in.op != vir::Op::Add)
        most = std::bit_ceil((a | b) + 1) - 1;
    if (most > 0x7fffffff)
        return NO_MAXIMUM;
    return most;
}

uint64_t lane_maximum(const State *state, uint32_t v)
{
    return maximum_find(state, v, 8);
}

/* x * 257 >> 16, x being value + rounding */
struct DivisionBy255 {
    uint32_t value = 0; /* 0: not that */
    int64_t rounding = 0;
};

/* in is `x * 257 >> 16`, whose product a 16-bit lane does not hold, and x + (x >> 8) fits one:
   then it is (x + (x >> 8)) >> 8, for every x.  (A division by 255 that rounds, x being the
   dividend and 128; the simplifier writes (y + 128) * 257 as y * 257 + 32896.) */
DivisionBy255 division_by_255(const State *state, const vir::Insn &in)
{
    DivisionBy255 r;
    int64_t k = 0;

    if (!vir::alias::signed_constant(state->f, in.b, &k) || k != 16)
        return {};
    vir::Insn product = state->insn(in.a);
    if (product.op == vir::Op::Add &&
        vir::alias::signed_constant(state->f, product.b, &k)) {
        if (k < 0 || k > 0xffff * 257 || k % 257)
            return {};
        r.rounding = k / 257;
        product = state->insn(product.a);
    }
    if (product.op != vir::Op::Mul ||
        !vir::alias::signed_constant(state->f, product.b, &k) || k != 257)
        return {};
    const uint64_t most = lane_maximum(state, product.a);
    if (most > 0xffff)
        return {};
    const uint64_t x = most + static_cast<uint64_t>(r.rounding);
    if (x + (x >> 8) <= 0xffff)
        r.value = product.a;
    return r;
}

/* the kind of a shift of lanes, all by one constant (a count of its own per lane is an instruction
   SSE2 has not) */
void classify_shift(const State *state, const vir::Insn &in, const Operands &o,
                    Info *r)
{
    r->kind = Kind::Bad;
    if (state->halves) {
        /* (what comes down must be in the lane; then there is no sign either) */
        if (in.op != vir::Op::Shl && o[0]->kind == Kind::Vec &&
            info_is_constant(o[1]) && o[1]->constant >= 0 &&
            o[1]->constant < 16 && lane_maximum(state, in.a) <= 0xffff)
            r->kind = Kind::Vec;
        if (in.op != vir::Op::Shl && o[0]->kind == Kind::Vec &&
            division_by_255(state, in).value)
            r->kind = Kind::Vec;
        return;
    }
    if (in.type == state->ity && info_is_lane(o[0]) && info_is_constant(o[1]) &&
        o[1]->constant >= 0 &&
        o[1]->constant < 8 * int64_t{vir::type_size(state->ity)})
        r->kind = Kind::Vec;
}

/* whether v counts the rounds of a loop around this one (`v = v + 1`): it is 1 in one of them at
   most, and as a step the test for that would cost all the others (a sieve's step is a prime) */
bool value_counts_rounds(const State *state, uint32_t v)
{
    const vir::Function *f = state->f;
    const uint32_t b = state->block_of[v];

    if (f->insns[v].op != vir::Op::Bparam || b == vir::BLOCK_NONE)
        return false;
    const vir::Block &header = f->blocks[b];
    for (uint32_t i = 0; i < header.predecessor_count; i++) {
        const uint32_t t =
            vir::block_terminator(f, f->extra[header.predecessor_first + i]);
        if (!t || f->insns[t].op != vir::Op::Br)
            continue;
        const vir::Insn &next =
            f->insns[f->extra[f->insns[t].c + (v - header.first)]];
        int64_t step = 0;
        if (next.op == vir::Op::Add && next.a == v &&
            vir::alias::signed_constant(f, next.b, &step) && step)
            return true;
    }
    return false;
}

/* whether all that the loop does with q is to address memory */
bool only_addresses(const State *state, uint32_t q, uint32_t depth)
{
    const vir::Function *f = state->f;

    if (!depth)
        return false;
    for (const uint32_t b : state->loop_blocks_range()) {
        const vir::Block &block = f->blocks[b];
        for (uint32_t v = block.first; v < block.first + block.insn_count;
             v++) {
            vir::Insn in = f->insns[v];
            bool reads = false;
            vir::OperandIterator it =
                vir::operand_iterator(state->f, &in, false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                reads = reads || *o == q;
            if (!reads || (in.op == vir::Op::Ptradd && in.a != q))
                continue;
            if ((in.op != vir::Op::Ext && in.op != vir::Op::Add &&
                 in.op != vir::Op::Mul && in.op != vir::Op::Shl) ||
                !only_addresses(state, v, depth - 1))
                return false;
        }
    }
    return true;
}

/* q is `i * k` that only addresses memory, k an unknown value from outside the loop: the stride of
   a row or of an interleaved channel, which is often 1.  The vector loop then runs when it is
   (LLVM versions such a loop too), and it counts as 1: noted in state->one */
void stride_is_one(State *state, const vir::Insn &in, uint32_t q, Operands &o)
{
    if (in.op != vir::Op::Mul || state->none == state->one.size())
        return;
    for (const size_t k : {size_t{0}, size_t{1}}) {
        const std::array<uint32_t, 2> w = {in.a, in.b};
        if (o[k]->kind != Kind::Inv || o[k]->has_object != Object::None ||
            info_is_constant(o[k]) || o[1 - k]->kind != Kind::Lin ||
            defined_in_loop(state, w[k]) || value_counts_rounds(state, w[k]) ||
            !only_addresses(state, q, 6))
            continue;
        state->one[state->none++] = w[k];
        o[k]->term_value = 0, o[k]->term_factor = 0, o[k]->constant = 1;
        return;
    }
}

/* the kind of a mul or shl */
void classify_multiplicative(State *state, const vir::Insn &in, uint32_t q,
                             Operands &o, bool allinv, Info *r)
{
    int kc = -1;
    stride_is_one(state, in, q, o);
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
        uint64_t k = 0;
        if (in.op == vir::Op::Mul) {
            k = static_cast<uint64_t>(o[static_cast<size_t>(kc)]->constant);
        } else {
            k = 1ull << o[1]->constant;
        }
        Kind kind = Kind::Lin;
        if (allinv)
            kind = Kind::Inv;
        *r = Info{
            .kind = kind,
            .step = static_cast<int64_t>(static_cast<uint64_t>(x->step) * k),
            .term_value = x->term_value,
            .term_factor =
                static_cast<int64_t>(static_cast<uint64_t>(x->term_factor) * k),
            .constant =
                static_cast<int64_t>(static_cast<uint64_t>(x->constant) * k)};
        r->is_exact = x->is_exact &&
                      (in.type != vir::Type::I32 ||
                       ((in.flags & vir::VirInsnFlagNsw) && !x->is_unsigned));
        if (!r->term_factor)
            r->term_value = 0;
        if (allinv && !r->is_exact)
            info_opaque_set(state, q, r);
        else if (!r->is_exact && in.type != vir::Type::I32)
            r->kind = Kind::Bad;
    } else if (allinv) {
        info_opaque_set(state, q, r);
    } else if (in.op == vir::Op::Shl) {
        classify_shift(state, in, o, r);
    } else if (in.op == vir::Op::Mul &&
               (state->halves ||
                (in.type == vir::Type::I32 && state->ity == vir::Type::I32)) &&
               info_is_lane(o[0]) && info_is_lane(o[1])) {
        r->kind = Kind::Vec;
    } else {
        r->kind = Kind::Bad; /* (no multiply on 64-bit lanes) */
    }
}

/* the kind of an ext */
void classify_extension(State *state, const vir::Insn &in, uint32_t q,
                        const OperandValues &w, Operands &o, bool allinv,
                        Info *r)
{
    const vir::Function *f = state->f;
    bool from_i32 = vir::insn_width_log2(in.flags) == 2 &&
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
        info_opaque_set(state, q, r);
    } else if (from_i32 && !(in.flags & vir::VirInsnFlagMs) &&
               o[0]->kind == Kind::Lin && o[0]->step > 0 &&
               o[0]->step <= (1 << 20) && state->nwrap < 8) {
        /* p[off + i] with unsigned off or i: linear while off + i stays below 2^32, which
           is tested before the vector loop.  Its term is itself, so that no other access
           is taken to be at a known distance */
        state->wrap[state->nwrap].value = w[0];
        state->wrap[state->nwrap++].step = o[0]->step;
        *r = Info{.kind = Kind::Lin,
                  .is_exact = 1,
                  .step = o[0]->step,
                  .term_value = q,
                  .term_factor = 1};
    } else if (info_is_lane(o[0]) &&
               (((state->lg == 2 || state->words) &&
                 in.type == vir::Type::I32 &&
                 f->insns[w[0]].type == vir::Type::I32) ||
                (state->halves && (vir::insn_width_log2(in.flags) >= 1 ||
                                   !(in.flags & vir::VirInsnFlagMs))))) {
        r->kind = Kind::
            Vec; /* (a mask or two shifts; 16-bit lanes: the low half is kept) */
    } else if (from_i32 && state->ity == vir::Type::I32 &&
               (info_is_lane(o[0]) || o[0]->kind == Kind::Mask)) {
        r->kind = Kind::
            W32; /* (a front end may select int values as i64 and truncates) */
    } else {
        r->kind = Kind::Bad;
    }
}

/* the kind of a load; false: the loop is not vectorized */
bool classify_load(State *state, const vir::Insn &in, uint32_t q, Operands &o,
                   Info *r)
{
    if (vir::type_is_vector(in.type))
        return vectorize_reject(state, "a vector load");
    if (in.flags & vir::VirInsnFlagVol)
        return vectorize_reject(state, "a volatile load");
    if (!info_is_linear(o[0]) || !o[0]->is_exact ||
        o[0]->has_object == Object::None) {
        r->kind = Kind::Bad;
    } else if (o[0]->kind == Kind::Inv) {
        if (state->invariant_load_count == 64)
            return vectorize_reject(state, "too many invariant loads");
        state->invariant_loads[state->invariant_load_count++] = q;
        info_opaque_set(state, q, r);
    } else if (state->lg == 2 && vir::insn_width_log2(in.flags) == 2 &&
               in.type == vir::Type::I64 &&
               (o[0]->step == 4 || o[0]->step == -4)) {
        if (state->access_count == 64)
            return vectorize_reject(state, "too many accesses");
        state->accesses[state->access_count++] =
            Access{.insn = q, .position = state->pos, .store = false};
        r->kind = Kind::W32;
    } else if (vir::insn_width_log2(in.flags) == state->lg &&
               (in.type == state->fty || is_integer_lane(state, in.type)) &&
               (o[0]->step && o[0]->step % state->esz == 0 &&
                o[0]->step >= -(1 << 20) && o[0]->step <= (1 << 20))) {
        if (state->access_count == 64)
            return vectorize_reject(state, "too many accesses");
        state->accesses[state->access_count++] =
            Access{.insn = q, .position = state->pos, .store = false};
        r->kind = Kind::Vec;
    } else {
        r->kind = Kind::Bad;
    }
    return true;
}

/* the kind of a store (it has no value); false: the loop is not vectorized */
bool classify_store(State *state, const vir::Insn &in, uint32_t q,
                    const OperandValues &w, Operands &o, Info *r)
{
    vir::Type vt = state->insn(w[1]).type;

    if (vir::type_is_vector(vt))
        return vectorize_reject(state, "a vector store");
    if (in.flags & vir::VirInsnFlagVol)
        return vectorize_reject(state, "a volatile store");
    if (!info_is_linear(o[0]) || !o[0]->is_exact ||
        o[0]->has_object == Object::None)
        return vectorize_reject(state,
                                "a store whose address is not base + linear");
    if (!o[0]->step || o[0]->step % state->esz || o[0]->step < -(1 << 20) ||
        o[0]->step > (1 << 20)) {
        if (o[0]->step)
            return vectorize_reject(
                state, "a store with a stride other than its size");
        return vectorize_reject(state, "a store to one address");
    }
    const uint32_t width = vir::insn_width_log2(in.flags);
    const bool is_narrow =
        state->narrow_stores && width == 1 && vt == vir::Type::I32;
    if (!is_narrow && (width != state->lg ||
                       (vt != state->fty && !is_integer_lane(state, vt))))
        return vectorize_reject(
            state, "a store of another width than the loop's lanes");
    /* (a step of a lane is that of a vector's store, which would write between them) */
    if (is_narrow && (o[0]->step == int64_t{state->esz} ||
                      o[0]->step == -int64_t{state->esz}))
        return vectorize_reject(state, "stores of 2 bytes, a lane apart");
    if (!info_is_lane(o[1]))
        return vectorize_reject(state,
                                "a stored value that cannot be vectorized");
    if (state->access_count == 64)
        return vectorize_reject(state, "too many accesses");
    state->accesses[state->access_count++] =
        Access{.insn = q, .position = state->pos, .store = true};
    r->kind = Kind::Bad; /* (no value) */
    return true;
}

/* a lane kind for an operation that is all-invariant or else a lane when the test holds */
/* whether floating-point operations may go to lanes: not in a function that reads or sets the
   floating-point environment, where their order is part of the result (SPEC-vir 7.3) */
bool fp_lanes_allowed(const State *state)
{
    return !(state->f->flags & vir::VirFunctionFlagFenv);
}

void classify_lanewise(const State *state, uint32_t q, bool allinv, bool lane,
                       Info *r)
{
    if (allinv) {
        info_opaque_set(state, q, r);
    } else if (lane) {
        r->kind = Kind::Vec;
    } else {
        r->kind = Kind::Bad;
    }
}

/* the term, but the last, that instruction q joins to a reduction; null: none */
const Term *earlier_term(const State *state, uint32_t q)
{
    for (const Reduction &reduction :
         common::vspan(state->reductions.data(), state->reduction_count))
        for (const Term &term :
             common::vspan(reduction.terms.data(), reduction.term_count))
            if (term.update == q)
                return &term;
    return nullptr;
}

/* whether the target orders integer lanes of this size: SSE2 does those of 32 bits alone */
bool compares_lanes(const State *state)
{
    return state->traits->compares_long_lanes || state->ity != vir::Type::I64 ||
           state->ctx->compares_long_lanes;
}

/* instruction q of the loop: its kind.  false: the loop is not vectorized */
bool insn_classify(State *state, uint32_t q)
{
    const vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    const vir::OpcodeInfo *oi = &vir::opcode_info(in.op);
    OperandValues w = {in.a, in.b, in.c};
    Operands o = {nullptr, nullptr, nullptr};
    Info r = {.kind = Kind::None};
    bool allinv = true;
    uint32_t no = 0;

    for (size_t k = 0; k < 3; k++)
        if (vir::operand_kind_is_value(oi->operand_kinds[k])) {
            o[k] = info_get(state, w[k]);
            if (w[k] < state->value_count && o[k]->use_count < 0xffff)
                o[k]->use_count++;
            allinv = allinv && o[k]->kind == Kind::Inv;
            no++;
        }
    bool done = false;
    for (auto *entry : common::vspan(o.data(), no))
        if (entry->kind == Kind::Fold) {
            if (!(oi->effects & vir::VirEffectP))
                return vectorize_reject(
                    state, "an ordered reduction used by an effect");
            for (uint32_t i = 0; i < state->reduction_count; i++)
                if (state->reductions[i].update == q)
                    return vectorize_reject(state,
                                            "a sum of an ordered reduction");
            r.kind = Kind::Fold;
            done = true;
            break;
        }
    for (uint32_t i = 0; i < state->reduction_count && !done; i++)
        if (state->reductions[i].update == q) {
            const Info *operand = info_get(state, state->reductions[i].operand);

            const Join join = state->reductions[i].join;
            bool ok = info_is_lane(operand) ||
                      (join == Join::Sum && operand->kind == Kind::Mask);

            if (join == Join::WideSum)
                ok = operand->kind == Kind::W32;
            if (join == Join::NarrowSum) {
                /* (how far bytes are from one that is the same each round, too) */
                const uint32_t other = state->reductions[i].other;
                auto second = Kind::Inv;

                if (other)
                    second = info_get(state, other)->kind;
                ok = (operand->kind == Kind::Vec &&
                      (second == Kind::Vec || second == Kind::Inv)) ||
                     (operand->kind == Kind::Inv && second == Kind::Vec);
            }
            if (!ok)
                return vectorize_reject(state, "a sum of what is not a lane");
            r.kind = Kind::Redupd;
            done = true;
        }
    const Term *term = earlier_term(state, q);
    if (term && !done) {
        if (!info_is_lane(info_get(state, term->operand)))
            return vectorize_reject(state, "a sum of what is not a lane");
        r.kind = Kind::Redupd;
        done = true;
    }
    if (!done) {
        switch (in.op) {
        case vir::Op::Add:
        case vir::Op::Sub:
        case vir::Op::Ptradd:
            classify_additive(state, in, q, o, allinv, &r);
            break;
        case vir::Op::Mul:
        case vir::Op::Shl:
            classify_multiplicative(state, in, q, o, allinv, &r);
            break;
        case vir::Op::Lshr:
        case vir::Op::Ashr:
            if (allinv)
                info_opaque_set(state, q, &r);
            else
                classify_shift(state, in, o, &r);
            break;
        case vir::Op::And:
        case vir::Op::Or:
        case vir::Op::Xor:
            if (o[0]->kind == Kind::Mask && o[1]->kind == Kind::Mask) {
                r.kind = Kind::Mask;
                break;
            }
            [[fallthrough]];
        case vir::Op::Neg:
        case vir::Op::Not:
            classify_lanewise(state, q, allinv,
                              is_integer_lane(state, in.type) &&
                                  info_is_lane(o[0]) &&
                                  (no < 2 || info_is_lane(o[1])),
                              &r);
            break;
        case vir::Op::Ext:
            classify_extension(state, in, q, w, o, allinv, &r);
            break;
        case vir::Op::
            I2p: /* an address computed as an integer: its invariant term is the object */
            if (info_is_linear(o[0]) && o[0]->is_exact &&
                (o[0]->has_object != Object::None ||
                 (o[0]->term_value && o[0]->term_factor == 1 &&
                  !defined_in_loop(state, o[0]->term_value)))) {
                r = *o[0];
                r.use_count = 0,
                r.entry_value = r.body_value = r.first_lane_value = r.lanes = 0;
                if (r.has_object == Object::None)
                    r.has_object = Object::Ptr, r.object_value = r.term_value,
                    r.term_value = 0, r.term_factor = 0;
            } else if (allinv) {
                info_opaque_set(state, q, &r);
            } else {
                r.kind = Kind::Bad;
            }
            break;
        case vir::Op::Trunc:
            if (allinv)
                info_opaque_set(state, q, &r);
            else if (state->halves && o[0]->kind == Kind::Vec)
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
            if (allinv)
                info_opaque_set(state, q, &r);
            else if (f->insns[w[0]].type == state->ity &&
                     compares_lanes(state) && info_is_lane(o[0]) &&
                     info_is_lane(o[1]))
                r.kind = Kind::Mask;
            else
                r.kind = Kind::Bad;
            break;
        }
        case vir::Op::Fcmp:
            if (allinv)
                info_opaque_set(state, q, &r);
            else if (f->insns[w[0]].type == state->fty && info_is_lane(o[0]) &&
                     info_is_lane(o[1]))
                r.kind = Kind::Mask;
            else
                r.kind = Kind::Bad;
            break;
        case vir::Op::Select: {
            uint32_t m = 0, bound = 0;

            if (allinv)
                info_opaque_set(state, q, &r);
            else if (Extremum extremum;
                     clamped_sub_match(state, q, &m, &bound) ||
                     (extremum_match(state, q, 8, &extremum) &&
                      info_is_lane(info_get(state, extremum.a)) &&
                      info_is_lane(info_get(state, extremum.b))))
                r.kind = Kind::Vec;
            else if (o[0]->kind == Kind::Mask &&
                     (in.type == state->ity || in.type == state->fty) &&
                     info_is_lane(o[1]) && info_is_lane(o[2]))
                r.kind = Kind::Vec;
            else if (o[0]->kind == Kind::Mask && in.type == vir::Type::I32 &&
                     ((o[1]->kind == Kind::Mask && is_truth(o[2], 0)) ||
                      (o[2]->kind == Kind::Mask && is_truth(o[1], 1))))
                r.kind = Kind::Mask; /* (both hold; one of them does) */
            else if (o[0]->kind == Kind::Mask && in.type == vir::Type::I64 &&
                     state->ity == vir::Type::I32 &&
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
        case vir::Op::Fround:
            classify_lanewise(state, q, allinv,
                              fp_lanes_allowed(state) &&
                                  in.type == state->fty && info_is_lane(o[0]) &&
                                  (no < 2 || info_is_lane(o[1])),
                              &r);
            break;
        case vir::Op::Fma:
            classify_lanewise(state, q, allinv,
                              fp_lanes_allowed(state) &&
                                  in.type == state->fty && info_is_lane(o[0]) &&
                                  info_is_lane(o[1]) && info_is_lane(o[2]),
                              &r);
            break;
        case vir::Op::S2f:
            classify_lanewise(state, q, allinv,
                              fp_lanes_allowed(state) &&
                                  ((in.type == state->fty &&
                                    f->insns[w[0]].type == state->ity &&
                                    info_is_lane(o[0])) ||
                                   (in.type == vir::Type::F64 &&
                                    state->fty == vir::Type::F64 &&
                                    f->insns[w[0]].type == vir::Type::I32 &&
                                    o[0]->kind == Kind::Lin && o[0]->is_exact &&
                                    !o[0]->is_unsigned)),
                              &r);
            break;
        case vir::Op::F2s:
            classify_lanewise(state, q, allinv,
                              fp_lanes_allowed(state) && state->lg == 2 &&
                                  in.type == vir::Type::I32 &&
                                  f->insns[w[0]].type == vir::Type::F32 &&
                                  info_is_lane(o[0]),
                              &r);
            break;
        case vir::Op::Sdiv:
        case vir::Op::Udiv:
        case vir::Op::Srem:
        case vir::Op::Urem:
        case vir::Op::Umulhi:
        case vir::Op::Smulhi:
        case vir::Op::Clz:
        case vir::Op::Ctz:
        case vir::Op::Popcnt:
        case vir::Op::Bswap:
        case vir::Op::U2f:
        case vir::Op::F2u:
        case vir::Op::Fext:
        case vir::Op::Ftrunc:
        case vir::Op::Bitcast:
        case vir::Op::Psub:
        case vir::Op::P2i:
            classify_lanewise(state, q, allinv, false, &r);
            break;
        case vir::Op::Load:
            if (!classify_load(state, in, q, o, &r))
                return false;
            break;
        case vir::Op::Store:
            if (!classify_store(state, in, q, w, o, &r))
                return false;
            break;
        default:
            return vectorize_reject(
                state, "an instruction with effects (a call, a block copy, an "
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
            vir::insn_width_log2(in.flags) == state->lg &&
            (in.type == state->fty || in.type == state->ity)) {
            if (state->gather_count == 64)
                return vectorize_reject(state, "too many indexed reads");
            state->gathers[state->gather_count++] = q;
            r.kind = Kind::Vec;
        }
    }
    Info *x = info_touch(state, q);
    uint16_t nu = x->use_count;

    *x = r;
    x->use_count = nu;
    state->pos++;
    return true;
}

/* the bytes from access x to access y, a field of the same record of one array; false: it is none */
bool field_distance(State *state, uint32_t x, uint32_t y, int64_t *distance)
{
    *distance = 0;
    if (x == y)
        return true;
    if (x >= 64 || y >= 64)
        return false;
    const Info *a = info_get(state, state->insn(state->accesses[x].insn).a),
               *b = info_get(state, state->insn(state->accesses[y].insn).a);
    *distance = b->constant - a->constant;
    return a->step > state->esz && a->step == b->step &&
           a->has_object == b->has_object &&
           a->object_value == b->object_value &&
           a->term_value == b->term_value && a->term_factor == b->term_factor &&
           *distance < a->step && -*distance < a->step;
}

/* access x is one that side's range covers */
bool side_covers(State *state, const State::Side &side, uint32_t x)
{
    int64_t distance = 0;

    return field_distance(state, side.access, x, &distance) &&
           distance >= side.from && distance <= side.to;
}

/* side with access x in its range; false: no field of the same record */
bool side_widen(State *state, State::Side *side, uint32_t x)
{
    int64_t distance = 0;

    if (!field_distance(state, side->access, x, &distance))
        return false;
    side->from = std::min(side->from, distance);
    side->to = std::max(side->to, distance);
    return side->from == side->to ||
           side->to - side->from <
               info_get(state, state->insn(state->accesses[x].insn).a)->step;
}

/* the ranges of x and y must be checked apart when the loop is entered (at most 8 pairs, and in a long
   loop one for each 4 instructions, which a few rounds pay for; the fields of one record are one range) */
bool range_pair_add(State *state, uint32_t x, uint32_t y)
{
    for (auto &entry : common::vspan(state->chk.data(), state->nchk)) {
        State::Side a = entry.a, b = entry.b;
        if (side_widen(state, &a, x) && side_widen(state, &b, y)) {
            entry.a = a, entry.b = b;
            return true;
        }
    }
    if (state->nchk == std::clamp(state->pos / 4, MIN_CHECKS, MAX_CHECKS))
        return vectorize_reject(
            state, "too many pairs of accesses to tell apart at run time");
    state->chk[state->nchk++] = {
        .a = {.access = x}, .b = {.access = y}, .strict = false};
    return true;
}

/* the symbol (emitter ref) under address v when it is a symaddr plus offsets, else UINT32_MAX */
uint32_t address_symbol(const State *state, uint32_t v)
{
    const vir::Function *f = state->f;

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
bool symbols_distinct(const State *state, uint32_t a, uint32_t b)
{
    const vir::PassContext *ctx = state->ctx;

    return a != UINT32_MAX && b != UINT32_MAX && a != b &&
           ctx->symbol_owns_storage &&
           ctx->symbol_owns_storage(ctx->symbol_data, a) &&
           ctx->symbol_owns_storage(ctx->symbol_data, b);
}

/* no byte that access p reaches is one that access q does, whatever the round: the types that they are
   accessed as, two symbols, or what the pointers are based on */
bool accesses_distinct(const State *state, uint32_t p, uint32_t q)
{
    const vir::Insn &x = state->f->insns[p], &y = state->f->insns[q];
    const uint32_t a = x.a, b = y.a;

    return !vir::may_alias(vir::access_tag(&x), vir::access_tag(&y)) ||
           symbols_distinct(state, address_symbol(state, a),
                            address_symbol(state, b)) ||
           vir::alias::pointers_distinct(state->pointers, a, b);
}

/* whether value v's computation in the loop reads memory (a load, at most budget values
   looked at; out of budget counts as yes) */
bool reads_memory(const State *state, uint32_t v, uint32_t *budget)
{
    vir::Function *f = state->f;
    vir::Insn *in = &f->insns[v];

    /* (one from in front of the loop is there already, whatever it was made from) */
    if (!defined_in_loop(state, v))
        return false;
    if (!(*budget)--)
        return true;
    if (in->op == vir::Op::Load || in->op == vir::Op::Call)
        return true;
    if (vir::opcode_is_constant(in->op) || in->op == vir::Op::Param)
        return false;
    vir::OperandIterator it = vir::operand_iterator(f, in, false);
    for (uint32_t *w = nullptr; (w = vir::operand_iterator_next(&it));)
        if (reads_memory(state, *w, budget))
            return true;
    return false;
}

/* whether store access k may write, in one vector's rounds, an element that load q reads in them.
   (Where that is asked when the loop is entered, the test has to be strict, then.) */
bool store_near(State *state, uint32_t q, uint32_t k)
{
    const uint32_t store = state->accesses[k].insn;

    if (accesses_distinct(state, q, store))
        return false;
    for (auto &check : common::vspan(state->chk.data(), state->nchk)) {
        for (uint32_t j = 0; j < state->access_count; j++) {
            if (state->accesses[j].insn != q)
                continue;
            if ((side_covers(state, check.a, k) &&
                 side_covers(state, check.b, j)) ||
                (side_covers(state, check.b, k) &&
                 side_covers(state, check.a, j))) {
                check.strict = true;
                return false;
            }
        }
    }
    /* (the distance is known, dependences_check's) */
    const Info *s = info_get(state, state->insn(store).a),
               *a = info_get(state, state->insn(q).a);
    if ((s->constant - a->constant) % s->step)
        return false; /* (another field) */
    const int64_t d = (s->constant - a->constant) / s->step;
    return d < state->vf && -d < static_cast<int64_t>(state->vf);
}

/* access k is of the same array's records as `like`, and does the same with them */
bool is_of_record(State *state, const Access &like, uint32_t k)
{
    const Access &access = state->accesses[k];
    const vir::Insn &in = state->insn(access.insn),
                    &first = state->insn(like.insn);
    const Info *x = info_get(state, in.a), *y = info_get(state, first.a);

    if (access.store != like.store || x->has_object != y->has_object ||
        x->object_value != y->object_value || x->step != y->step ||
        x->term_value != y->term_value || x->term_factor != y->term_factor)
        return false;
    if (access.store)
        return state->insn(in.b).type == state->insn(first.b).type;
    return in.type == first.type;
}

bool is_field(const Record &record, uint32_t q)
{
    for (const uint32_t field :
         common::vspan(record.fields.data(), record.count))
        if (field == q)
            return true;
    return false;
}

/* whether the accesses of `record` may all be done where the first load, or the last store, is.  A
   load passes the stores in front of it, a store what is behind it: those are of other places */
bool record_moves(State *state, const Record &record, bool store)
{
    for (uint32_t j = 0; j < state->access_count; j++) {
        const Access &field = state->accesses[j];
        if (is_field(record, field.insn))
            for (uint32_t k = 0; k < state->access_count; k++) {
                const Access &other = state->accesses[k];
                if (store && other.position > field.position &&
                    !is_field(record, other.insn) &&
                    store_near(state, other.insn, j))
                    return false;
                if (!store && other.store && other.position < field.position &&
                    store_near(state, field.insn, k))
                    return false;
            }
    }
    return true;
}

/* the records the loop reads or writes every field of (two or four fields of a lane's size, so many
   that whole vectors hold them) */
void records_find(State *state)
{
    const auto size = static_cast<int64_t>(state->esz);

    state->record_count = 0;
    if (!state->traits->record_lanes || state->lg < 2 || state->words ||
        state->rest)
        return;
    for (uint32_t i = 0; i < state->access_count; i++) {
        const Access like = state->accesses[i];
        const Info *address = info_get(state, state->insn(like.insn).a);
        const int64_t elements = address->step / size;
        const bool is_row = state->vf == 4 && elements > 4;
        int64_t count = elements, width = address->step;
        if (is_row)
            count = 4, width = 4 * size;

        if ((count != 2 && (count != 4 || state->vf != 4)) ||
            address->step % size || state->record_count == RECORDS_MAX ||
            (!like.store && state->infos[like.insn].kind != Kind::Vec) ||
            (state->narrow_stores && like.store))
            continue;
        /* (the first record is where the lowest field is) */
        int64_t lowest = address->constant;
        for (uint32_t k = 0; k < state->access_count; k++)
            if (is_of_record(state, like, k))
                lowest = std::min(
                    lowest,
                    info_get(state, state->insn(state->accesses[k].insn).a)
                        ->constant);
        const int64_t start =
            address->constant - (address->constant - lowest) % width;
        if (address->constant != start)
            continue; /* (found from its first field) */
        Record record = {.count = static_cast<uint32_t>(count)};
        uint32_t found = 0, at = like.position;
        record.made_at = like.insn;
        if (is_row)
            record.apart = address->step;
        for (uint32_t k = 0; k < state->access_count; k++) {
            const Access &access = state->accesses[k];
            if (!is_of_record(state, like, k))
                continue;
            const int64_t offset =
                info_get(state, state->insn(access.insn).a)->constant - start;
            if (offset < 0 || offset >= width)
                continue;
            found++; /* (one twice: more than there are fields, or one is missing) */
            if (offset % size == 0)
                record.fields[static_cast<size_t>(offset / size)] = access.insn;
            if (like.store ? access.position > at : access.position < at) {
                at = access.position;
                record.made_at = access.insn;
            }
        }
        bool whole = found == record.count;
        for (const uint32_t field :
             common::vspan(record.fields.data(), record.count))
            whole = whole && field;
        if (whole && record_moves(state, record, like.store))
            state->records[state->record_count++] = record;
    }
}

/* the record that access q is a field of; null: none */
const Record *record_of(const State *state, uint32_t q)
{
    for (const Record &record :
         common::vspan(state->records.data(), state->record_count))
        if (is_field(record, q))
            return &record;
    return nullptr;
}

/* load reads what store wrote in the round before: it takes the value, from its register */
bool store_forward(State *state, const Access &store, const Access &load)
{
    const vir::Insn &from = state->insn(store.insn),
                    &to = state->insn(load.insn);
    const int64_t step = info_get(state, to.a)->step;
    const auto size = static_cast<int64_t>(state->esz);

    if (state->halves || state->words || state->ncarry == state->carry.size() ||
        state->insn(from.b).type != to.type || (step != size && step != -size))
        return false;
    state->carry[state->ncarry++] = {.p = load.insn, .next = from.b};
    return true;
}

/* 6.3: every store against every other access.  One object (a symbol, or one pointer value) is
 * decided here by the distance; anything else by a range check when the loop is entered: two
 * different symbols too, since an alias or a weak symbol can name the same storage (SPEC-vir O2) */
bool dependences_check(State *state)
{
    const vir::Function *f = state->f;

    /* An indexed read has no range to check: the loop must store nothing */
    for (uint32_t i = 0; i < state->gather_count; i++)
        for (uint32_t j = 0; j < state->access_count; j++)
            if (state->accesses[j].store &&
                !accesses_distinct(state, state->gathers[i],
                                   state->accesses[j].insn))
                return vectorize_reject(
                    state, "an indexed read that may alias a store");
    for (uint32_t i = 0; i < state->invariant_load_count; i++) {
        /* An invariant load runs in the vector preheader, before the range check: an address
           read from memory a store may change can be one the scalar loop never loads */
        uint32_t budget = 64;
        bool address_read =
            reads_memory(state, f->insns[state->invariant_loads[i]].a, &budget);
        for (uint32_t j = 0; j < state->access_count; j++) {
            if (state->accesses[j].store && address_read)
                return vectorize_reject(
                    state,
                    "an invariant load whose address may change with a store");
            if (!state->accesses[j].store ||
                accesses_distinct(state, state->invariant_loads[i],
                                  state->accesses[j].insn))
                continue;
            if (!range_pair_add(state, j, 64 + i))
                return false;
        }
    }
    for (uint32_t i = 0; i < state->access_count; i++) {
        const Info *s = info_get(state, f->insns[state->accesses[i].insn].a);

        if (!state->accesses[i].store)
            continue;
        for (uint32_t j = 0; j < state->access_count; j++) {
            const Info *a =
                info_get(state, f->insns[state->accesses[j].insn].a);

            if (j == i || (state->accesses[j].store && j < i))
                continue;
            if (accesses_distinct(state, state->accesses[i].insn,
                                  state->accesses[j].insn))
                continue; /* (two objects) */
            if (a->has_object != s->has_object ||
                a->object_value != s->object_value) {
                /* (two symbols too: an alias or a weak symbol can name the same storage,
                   SPEC-vir O2) */
                if (!range_pair_add(state, i, j))
                    return false;
                continue;
            }
            if (a->step != s->step || a->term_value != s->term_value ||
                (a->term_value &&
                 a->term_factor !=
                     s->term_factor)) { /* no constant distance: their ranges */
                if (!range_pair_add(state, i, j))
                    return false;
                continue;
            }
            if ((s->constant - a->constant) % static_cast<int64_t>(state->esz))
                return vectorize_reject(
                    state, "two accesses of one array that overlap in part");
            if ((s->constant - a->constant) % s->step)
                continue; /* aligned elements in different residue classes of the stride */
            /* a touches the store's element d iterations later */
            int64_t d = (s->constant - a->constant) / s->step, g = d;
            if (d < 0)
                g = -d;
            if (!d || g >= static_cast<int64_t>(state->vf))
                continue;
            const Access *access = &state->accesses[j],
                         *lt = &state->accesses[i];
            if (d > 0)
                access = &state->accesses[i], lt = &state->accesses[j];
            if (access->store && !lt->store) {
                if (g != 1 || !store_forward(state, *access, *lt))
                    return vectorize_reject(
                        state,
                        "a value stored and read back 1-3 iterations later");
                continue;
            }
            if (access->position > lt->position)
                return vectorize_reject(
                    state,
                    "an access of a later iteration that comes first in the "
                    "body");
        }
    }
    return true;
}

/* the loads that take what the round before stored: no other store may write their element in
   between */
bool forwards_check(State *state)
{
    for (const auto &carry :
         common::vspan(state->carry.data(), state->ncarry)) {
        if (state->insn(carry.p).op != vir::Op::Load)
            continue;
        for (uint32_t k = 0; k < state->access_count; k++)
            if (state->accesses[k].store &&
                state->insn(state->accesses[k].insn).b != carry.next &&
                store_near(state, carry.p, k))
                return vectorize_reject(
                    state, "a value stored and read back past another store");
    }
    return true;
}

/* ---- staging ---- */

/* a new instruction at the end of the array, in block b; 0 when the array is full */
uint32_t insn_make(State *state, uint32_t b, vir::Op op, vir::Type ty,
                   uint32_t fl, uint32_t a, uint32_t bb, uint32_t c)
{
    vir::Function *f = state->f;
    uint32_t v = f->insn_count;

    if (v >= vir::MAX_INS) {
        state->out_of_memory = true;
        return vectorize_reject_value(state, "the function is too large");
    }
    f->insns[v] = vir::Insn{.op = op,
                            .type = ty,
                            .flags = static_cast<uint16_t>(fl),
                            .a = a,
                            .b = bb,
                            .c = c};
    state->block_of[v] = b;
    f->insn_count = v + 1;
    return v;
}

/* the integer k of type ty, made in block b (canon moves it to the constants) */
uint32_t constant_integer(State *state, uint32_t b, vir::Type ty, int64_t k)
{
    auto u = static_cast<uint64_t>(k);
    uint32_t hi = 0;

    if (ty != vir::Type::I32)
        hi = static_cast<uint32_t>(u >> 32);
    return insn_make(state, b, vir::Op::Iconst, ty, 0, 0,
                     static_cast<uint32_t>(u), hi);
}

/* the loop's 256 or 512 bits */
vir::Type wide_type(const State *state)
{
    if (state->vector_bytes == 64)
        return vir::Type::I64x8;
    return vir::Type::I64x4;
}

bool is_wide(vir::Type ty)
{
    return ty == vir::Type::I64x4 || ty == vir::Type::I64x8;
}

/* the loop is tried again on registers of half the width */
uint32_t wide_refuse(State *state)
{
    state->too_wide = true;
    return vectorize_reject_value(state,
                                  "an operation the wide registers lack");
}

/* 64 bits in every 64 of a wide register; known here, so made in front of the loop */
uint32_t wide_constant(State *state, uint32_t b, uint64_t pattern)
{
    return insn_make(state, b, vir::Op::Vsplat, wide_type(state), 0,
                     constant_integer(state, b, vir::Type::I64,
                                      static_cast<int64_t>(pattern)),
                     0, 0);
}

/* bit 31 or 63 of each lane */
uint64_t lane_signs(vir::Type lanes)
{
    if (vir::type_lane_size(lanes) == 4)
        return 0x8000000080000000ull;
    return 1ull << 63;
}

/* the scalar a in every lane */
uint32_t wide_splat(State *state, uint32_t b, vir::Type lanes, uint32_t a)
{
    const vir::Insn &in = state->insn(a);

    if (in.op == vir::Op::Iconst || in.op == vir::Op::Fconst) {
        uint64_t pattern = in.b;
        if (vir::type_lane_size(lanes) == 4)
            pattern |= pattern << 32;
        else
            pattern |= uint64_t{in.c} << 32;
        return wide_constant(state, b, pattern);
    }
    if (lanes == vir::Type::I64x2)
        return insn_make(state, b, vir::Op::Vsplat, wide_type(state), 0, a, 0,
                         0);
    vir::WideOperation operation;
    if (!state->ctx->wide_operation({.op = vir::Op::Vsplat,
                                     .lanes = lanes,
                                     .bytes = state->vector_bytes},
                                    &operation))
        return wide_refuse(state);
    return insn_make(state, b, vir::Op::X86, wide_type(state), 0, a, a,
                     operation.code);
}

/* the operation the target has for op on lanes, of x, y and z */
uint32_t wide_operation(State *state, uint32_t b, const LaneRequest &request,
                        uint32_t x, uint32_t y, uint32_t z)
{
    const vir::Type ty = wide_type(state);
    vir::WideOperation operation;

    if (!state->ctx->wide_operation(request, &operation))
        return wide_refuse(state);
    if (operation.is_fused)
        return insn_make(state, b, vir::Op::X86Dot, ty, operation.code, z, x,
                         y);
    const uint32_t exclusive = state->ctx->x86_operator_code("pxor");
    if (operation.swaps)
        std::swap(x, y);
    if (operation.turns_signs) {
        const uint32_t signs = wide_constant(state, state->vector_header_block,
                                             lane_signs(request.lanes));
        x = insn_make(state, b, vir::Op::X86, ty, 0, x, signs, exclusive);
        y = insn_make(state, b, vir::Op::X86, ty, 0, y, signs, exclusive);
    }
    uint32_t v = insn_make(state, b, vir::Op::X86, ty, 0, x, y, operation.code);
    if (operation.then)
        v = insn_make(state, b, vir::Op::X86, ty, 0, v, v, operation.then);
    if (operation.inverts)
        v = insn_make(state, b, vir::Op::X86, ty, 0, v,
                      wide_constant(state, state->vector_header_block, ~0ull),
                      exclusive);
    return v;
}

/* the instruction op of lanes on the loop's wide registers */
uint32_t wide_append(State *state, uint32_t b, vir::Op op, vir::Type lanes,
                     uint32_t fl, uint32_t x, uint32_t y, uint32_t z)
{
    const vir::Type ty = wide_type(state);
    const uint32_t header = state->vector_header_block;
    LaneRequest request = {
        .op = op, .lanes = lanes, .bytes = state->vector_bytes, .detail = fl};

    switch (op) {
    case vir::Op::Bparam:
    case vir::Op::Vbitsel:
        return insn_make(state, b, op, ty, 0, x, y, z);
    case vir::Op::Load:
        return insn_make(state, b, op, ty, fl | 3, x, 0, 0);
    case vir::Op::Bitcast: /* (the register has no lanes) */
        return x;
    case vir::Op::Vsplat:
        return wide_splat(state, b, lanes, x);
    case vir::Op::Neg:
        request.op = vir::Op::Sub;
        return wide_operation(state, b, request,
                              wide_constant(state, header, 0), x, 0);
    case vir::Op::Not:
    case vir::Op::Fneg:
    case vir::Op::Fabs: {
        uint64_t pattern = lane_signs(lanes);
        const char *name = "pxor";
        if (op == vir::Op::Not)
            pattern = ~0ull;
        if (op == vir::Op::Fabs) {
            pattern = ~pattern;
            name = "pand";
        }
        return insn_make(state, b, vir::Op::X86, ty, 0, x,
                         wide_constant(state, header, pattern),
                         state->ctx->x86_operator_code(name));
    }
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr: {
        int64_t count = 0;
        if (!vir::alias::signed_constant(state->f, y, &count))
            return wide_refuse(state);
        request.detail = static_cast<uint32_t>(count);
        return wide_operation(state, b, request, x, x, 0);
    }
    case vir::Op::Vrev:
    case vir::Op::Vs2f:
    case vir::Op::Vf2s:
    case vir::Op::Fsqrt:
        return wide_operation(state, b, request, x, x, 0);
    default:
        return wide_operation(state, b, request, x, y, z);
    }
}

/* the same, or the value it is known to be: a loop that starts at 0 and steps by one element of
   one byte would else compute with both on each way in */
uint32_t insn_append(State *state, uint32_t b, vir::Op op, vir::Type ty,
                     uint32_t fl, uint32_t a, uint32_t bb, uint32_t c)
{
    const vir::Function *f = state->f;
    int64_t left = 0, right = 0;

    if (vir::type_is_vector(ty)) {
        if (state->vector_bytes > 16 && !is_wide(ty))
            return wide_append(state, b, op, ty, fl, a, bb, c);
        return insn_make(state, b, op, ty, fl, a, bb, c);
    }
    if (op == vir::Op::Store && is_wide(f->insns[bb].type))
        fl |= 3; /* (its width is that of a wide register's lane) */
    if (op == vir::Op::Ext && vir::alias::signed_constant(f, a, &left) && !left)
        return constant_integer(state, b, ty, 0);
    if (op == vir::Op::Mul || op == vir::Op::Shl) {
        if (vir::alias::signed_constant(f, a, &left) && !left &&
            f->insns[a].type == ty)
            return a;
        if (vir::alias::signed_constant(f, bb, &right) &&
            f->insns[a].type == ty && right == (op == vir::Op::Mul))
            return a;
    }
    if (op == vir::Op::Add || op == vir::Op::Sub || op == vir::Op::Ptradd) {
        if (vir::alias::signed_constant(f, bb, &right) && !right &&
            f->insns[a].type == ty)
            return a;
        if (op == vir::Op::Add && vir::alias::signed_constant(f, a, &left) &&
            !left && f->insns[bb].type == ty)
            return bb;
    }
    return insn_make(state, b, op, ty, fl, a, bb, c);
}

/* a parameter of new block b with its operands per predecessor */
uint32_t parameter_new(State *state, uint32_t b, vir::Type ty, uint32_t x0,
                       uint32_t x1, uint32_t x2)
{
    if (state->parameter_count == MAX_NEW_PARAMETERS)
        return vectorize_reject_value(state, "too many new parameters");
    uint32_t p = insn_append(state, b, vir::Op::Bparam, ty, 0, 0, 0, 0);

    if (!p)
        return 0;
    state->parameters[state->parameter_count++] =
        NewParameter{.value = p, .block = b, .operands = {x0, x1, x2}};
    return p;
}

/* parameter p's operand from its predecessor k */
void parameter_operand_set(State *state, uint32_t p, uint32_t k, uint32_t x)
{
    for (auto &entry :
         common::vspan(state->parameters.data(), state->parameter_count))
        if (entry.value == p)
            entry.operands[k] = x;
}

uint32_t block_new(State *state)
{
    return state->next_block++;
}

/* the edge from block from to new block to: the arguments of a br, or vir::BLOCK_NONE when
   to has no parameters */
uint32_t arguments_make(State *state, uint32_t from, uint32_t to)
{
    uint32_t slot = 0;

    if (to == state->vector_body_block) {
        slot = 0;
        if (from == state->vector_body_block)
            slot = 1;
    } else if (to == state->join_block) {
        if (from == state->preheader_block) {
            slot = 0;
        } else if (from == state->vector_exit_block) {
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
         common::vspan(state->parameters.data(), state->parameter_count))
        if (entry.block == to)
            w[n++] = entry.operands[slot];
    return vir::extra_add(state->f, w.data(), n);
}

bool block_has_parameters(const State *state, uint32_t b)
{
    for (const auto &entry :
         common::vspan(state->parameters.data(), state->parameter_count))
        if (entry.block == b)
            return true;
    return false;
}

/* block b's terminator; a brif's target with parameters is reached through a block of its own */
bool block_terminate(State *state, uint32_t b, const NewTerminator &t)
{
    if (t.op == vir::Op::Br)
        return insn_append(state, b, vir::Op::Br, vir::Type::Void, 0, t.x, 0,
                           arguments_make(state, b, t.x)) != 0;
    std::array<uint32_t, 2> target = {t.y, t.z};

    for (auto &entry : target) {
        if (!block_has_parameters(state, entry))
            continue;
        uint32_t edge = block_new(state);

        if (edge + 1 >=
            vir::MAX_BLK) /* (staging_commit counts to next_block inclusive) */
            return vectorize_reject(state, "too many blocks");
        state->edge_source[edge] = b;
        if (!insn_append(state, edge, vir::Op::Br, vir::Type::Void, 0, entry, 0,
                         arguments_make(state, b, entry)))
            return false;
        entry = edge;
    }
    return insn_append(state, b, vir::Op::Brif, vir::Type::Void, 0, t.x,
                       target[0], target[1]) != 0;
}

/* ---- building ---- */

uint32_t scalar_make(State *state, uint32_t v, Mode mode);

/* a copy of pure instruction or load v in block b, its operands through scalar_make */
uint32_t insn_clone(State *s, uint32_t v, uint32_t b, Mode mode)
{
    vir::Insn in = s->insn(v);
    const vir::OpcodeInfo *oi = &vir::opcode_info(in.op);
    OperandValues w = {in.a, in.b, in.c};

    for (size_t k = 0; k < 3; k++)
        if (vir::operand_kind_is_value(oi->operand_kinds[k]) &&
            !(w[k] = scalar_make(s, w[k], mode)))
            return 0;
    return insn_append(s, b, in.op, in.type, in.flags, w[0], w[1], w[2]);
}

/* v as a scalar.  Mode::Entry: at the loop's entry, in VPRE (only what the header computes: VPRE
 * runs whatever the trip count).  Mode::Body: in the vector body, for its first lane.  Mode::T0:
 * in VPH, at the first iteration.  An invariant of the loop is made once, in VPH */
uint32_t scalar_make(State *state, uint32_t v, Mode mode)
{
    Info *x = info_get(state, v);

    if (v >= state->value_count || !info_is_linear(x))
        return vectorize_reject_value(
            state, "a value that is neither invariant nor linear, as a scalar");
    uint32_t vb = state->block_of[v];
    if (vb == vir::BLOCK_NONE || !state->in_loop[vb])
        return v;
    /* (VPRE dominates the rest; a linear value's snapshot is only its value at the entry) */
    if (x->entry_value && (mode == Mode::Entry || x->kind == Kind::Inv))
        return x->entry_value;
    if (mode != Mode::Entry && x->body_value &&
        (mode == Mode::Body || x->kind == Kind::Inv))
        return x->body_value;
    if (mode == Mode::T0 && x->first_lane_value)
        return x->first_lane_value;
    if (state->insn(v).op == vir::Op::Bparam) { /* an induction */
        for (uint32_t i = 0; i < state->nind; i++)
            if (state->ind[i] == v) {
                if (mode == Mode::Body) {
                    state->ind_read[i] = true;
                    return state->indb[i];
                }
                return incoming(state, v, state->predecessor);
            }
        return vectorize_reject_value(state,
                                      "a parameter that is not an induction");
    }
    /* (tested at its end, the body runs at least once: its arithmetic is safe in VPRE) */
    if (mode == Mode::Entry && vb != state->header &&
        !(state->bottom_tested && state->insn(v).op != vir::Op::Load))
        return vectorize_reject_value(
            state, "the trip count needs a value of the body");
    uint32_t block = 0;
    if (mode == Mode::Entry) {
        block = state->preheader_block;
    } else if (x->kind == Kind::Inv || mode == Mode::T0) {
        block = state->vector_header_block;
    } else {
        block = state->vector_body_block;
    }
    uint32_t r = insn_clone(state, v, block, mode);
    x = &state->infos[v];
    if (mode == Mode::Entry)
        x->entry_value = r;
    else if (x->kind == Kind::Inv || mode == Mode::Body)
        x->body_value = r;
    else
        x->first_lane_value = r;
    return r;
}

/* the vector of the loop's lanes for scalar type ty; Type::Void when ty is not a lane type of this loop */
vir::Type vector_type(const State *state, vir::Type ty)
{
    if (state
            ->halves) { /* 16-bit lanes: the low halves of i32 and i64 values */
        if (ty == vir::Type::I32 || ty == vir::Type::I64)
            return vir::Type::I16x8;
        return vir::Type::Void;
    }
    if (ty != state->ity && ty != state->fty)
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

/* whether address v steps with the loop as an integer that i2p makes a pointer of */
bool address_is_integer(State *state, uint32_t v)
{
    while (v < state->value_count && state->insn(v).op == vir::Op::Ptradd)
        v = state->insn(v).a;
    return v < state->value_count && state->insn(v).op == vir::Op::I2p &&
           info_get(state, v)->kind == Kind::Lin;
}

/* address a, which stands for v of the loop, by bytes further.  A sum of integers stays one, under i2p: it may reach
 * another object than the pointer it began with, where ptradd may not (SPEC-vir 6.7).  Its number is taken in
 * number_block: the loop's header for an address that does not change in the body */
uint32_t address_advance(State *state, uint32_t block, uint32_t number_block,
                         uint32_t v, uint32_t a, uint32_t by)
{
    int64_t constant = 0;

    if (vir::alias::signed_constant(state->f, by, &constant) && !constant)
        return a;
    if (!address_is_integer(state, v))
        return insn_append(state, block, vir::Op::Ptradd, vir::Type::Ptr, 0, a,
                           by, 0);
    uint32_t number = insn_append(state, number_block, vir::Op::P2i,
                                  vir::Type::I64, 0, a, 0, 0);
    uint32_t sum = insn_append(state, block, vir::Op::Add, vir::Type::I64, 0,
                               number, by, 0);
    return insn_append(state, block, vir::Op::I2p, vir::Type::Ptr, 0, sum, 0,
                       0);
}

/* lanes 0, c, 2c, ... of a wide register */
uint32_t wide_steps(State *state, int64_t c)
{
    std::array<uint32_t, 16> words = {};

    for (uint32_t lane = 0; lane < state->vf; lane++) {
        const uint64_t value = static_cast<uint64_t>(c) * lane;
        const uint32_t at = lane * state->esz / 4;
        words[at] = static_cast<uint32_t>(value);
        if (state->esz == 8)
            words[at + 1] = static_cast<uint32_t>(value >> 32);
    }
    return insn_make(
        state, state->vector_header_block, vir::Op::Vconst, wide_type(state), 0,
        vir::extra_add(state->f, words.data(), state->vector_bytes / 4), 0, 0);
}

/* lanes 0, c, 2c, 3c */
uint32_t step_vector(State *state, int64_t c)
{
    uint32_t s = 0, k = 0, vph = state->vector_header_block;

    for (uint32_t i = 0; i < state->nstep; i++)
        if (state->stepc[i] == c)
            return state->stepv[i];
    if (state->vector_bytes > 16) {
        s = wide_steps(state, c);
        if (state->nstep < 4)
            state->stepc[state->nstep] = c, state->stepv[state->nstep++] = s;
        return s;
    }
    s = insn_append(state, vph, vir::Op::Vseries,
                    vector_type(state, state->ity), 0, 0, 0, 0);
    if (state->ity == vir::Type::I64 &&
        c != 1) { /* (two lanes, no multiply: 0 and c are c & (0, -1)) */
        k = insn_append(state, vph, vir::Op::Vsplat, vir::Type::I64x2, 0,
                        constant_integer(state, vph, vir::Type::I64, c), 0, 0);
        uint32_t negated =
            insn_append(state, vph, vir::Op::Neg, vir::Type::I64x2, 0, s, 0, 0);
        s = insn_append(state, vph, vir::Op::And, vir::Type::I64x2, 0, k,
                        negated, 0);
    } else if (static_cast<int32_t>(c) != 1) {
        k = insn_append(state, vph, vir::Op::Vsplat, vir::Type::I32x4, 0,
                        constant_integer(state, vph, vir::Type::I32,
                                         static_cast<int32_t>(c)),
                        0, 0);
        s = insn_append(state, vph, vir::Op::Mul, vir::Type::I32x4, 0, s, k, 0);
    }
    if (state->nstep < 4)
        state->stepc[state->nstep] = c, state->stepv[state->nstep++] = s;
    return s;
}

/* `count` steps of `step`, on every lane, made in `block` */
uint32_t series_advance(State *state, uint32_t block, uint32_t lanes,
                        int64_t step, uint32_t count)
{
    const vir::Type type = vector_type(state, state->ity);
    const auto by = static_cast<int64_t>(static_cast<uint64_t>(step) * count);

    return insn_append(
        state, block, vir::Op::Add, type, 0, lanes,
        insn_append(state, block, vir::Op::Vsplat, type, 0,
                    constant_integer(state, block, state->ity, by), 0, 0),
        0);
}

/* the lanes of linear value v, a parameter of the vector body that each trip adds to; 0 when
   there are as many as registers are worth.  (Else they are made each time from the first one's
   register: a move, a shuffle and an addition) */
uint32_t series_make(State *state, uint32_t v)
{
    const int64_t step = info_get(state, v)->step;
    const vir::Type type = vector_type(state, state->ity);

    if (state->series_count == state->series.size())
        return 0;
    const uint32_t first = scalar_make(state, v, Mode::T0);
    if (!first)
        return 0;
    const uint32_t vph = state->vector_header_block;
    /* (one after the other: arguments that each make an instruction have no order) */
    const uint32_t equal =
        insn_append(state, vph, vir::Op::Vsplat, type, 0, first, 0, 0);
    const uint32_t steps = step_vector(state, step);
    const uint32_t start =
        insn_append(state, vph, vir::Op::Add, type, 0, equal, steps, 0);
    const uint32_t lanes =
        parameter_new(state, state->vector_body_block, type, start, 0, 0);
    state->series[state->series_count++] = {.lanes = lanes, .step = step};
    return lanes;
}

uint32_t address_make(State *state, uint32_t q, bool *rev);
uint32_t vector_make(State *s, uint32_t v);
uint32_t constant_lanes(State *state, vir::Type lanes, int64_t k);

/* the lanes of a that stand in order cc to b's.  pcmpgtq knows signed ones: the signs of others are
   turned over first, by lanes made in front of the loop, where the lowering would make them each time */
uint32_t lanes_compare(State *state, uint32_t block, vir::Type lanes,
                       uint32_t cc, uint32_t a, uint32_t b)
{
    if (!state->traits->compares_long_lanes && lanes == vir::Type::I64x2 &&
        state->vector_bytes == 16 && cc >= 6) {
        const uint32_t signs =
            constant_lanes(state, lanes, std::numeric_limits<int64_t>::min());
        a = insn_append(state, block, vir::Op::Xor, lanes, 0, a, signs, 0);
        b = insn_append(state, block, vir::Op::Xor, lanes, 0, b, signs, 0);
        cc -= 4;
    }
    return insn_append(state, block, vir::Op::Vicmp, lanes, cc, a, b, 0);
}

uint32_t mask_make(State *s_state, uint32_t v)
{
    Info *x = info_get(s_state, v);
    uint32_t a = 0, b = 0, r = 0;

    if (x->kind != Kind::Mask)
        return vectorize_reject_value(
            s_state, "a condition that is not a comparison of lanes");
    if (x->lanes)
        return x->lanes;
    vir::Insn in = s_state->insn(v);
    const vir::Type lanes = vector_type(s_state, s_state->ity);
    if (in.op == vir::Op::Fcmp || in.op == vir::Op::Icmp) {
        if (!(a = vector_make(s_state, in.a)) ||
            !(b = vector_make(s_state, in.b)))
            return 0;
        if (in.op == vir::Op::Icmp)
            r = lanes_compare(s_state, s_state->vector_body_block, lanes,
                              in.flags & 15, a, b);
        else
            r = insn_append(s_state, s_state->vector_body_block, vir::Op::Vfcmp,
                            lanes, in.flags & 15, a, b, 0);
    } else { /* (of two comparisons) */
        vir::Op op = in.op;
        uint32_t other = in.b;
        if (op == vir::Op::Select) {
            op = vir::Op::And;
            if (info_get(s_state, in.b)->kind != Kind::Mask) {
                op = vir::Op::Or;
                other = in.c;
            }
        }
        if (!(a = mask_make(s_state, in.a)) || !(b = mask_make(s_state, other)))
            return 0;
        r = insn_append(s_state, s_state->vector_body_block, op, lanes, 0, a, b,
                        0);
    }
    s_state->infos[v].lanes = r;
    return r;
}

/* the i32 lanes of a widened value (Kind::W32, or a constant): what its trunc is */
uint32_t lanes_narrow(State *state, uint32_t v)
{
    Info *x = info_get(state, v);
    uint32_t a = 0, b = 0, c = 0, r = 0;

    if (v < state->value_count && x->lanes)
        return x->lanes;
    vir::Insn in = state->insn(v);
    if (info_is_constant(x)) {
        uint32_t vph = state->vector_header_block;

        r = insn_append(state, vph, vir::Op::Vsplat, vir::Type::I32x4, 0,
                        constant_integer(state, vph, vir::Type::I32,
                                         static_cast<int32_t>(x->constant)),
                        0, 0);
    } else if (x->kind == Kind::W32 && in.op == vir::Op::Ext &&
               info_get(state, in.a)->kind == Kind::Mask) {
        if (!(a = mask_make(state, in.a)))
            return 0;
        r = insn_append(state, state->vector_body_block, vir::Op::And,
                        vir::Type::I32x4, 0, a,
                        constant_lanes(state, vir::Type::I32x4, 1), 0);
    } else if (x->kind == Kind::W32 && in.op == vir::Op::Ext) {
        return vector_make(state, in.a);
    } else if (x->kind == Kind::W32 && in.op == vir::Op::Select) {
        if (!(a = mask_make(state, in.a)) || !(b = lanes_narrow(state, in.b)) ||
            !(c = lanes_narrow(state, in.c)))
            return 0;
        r = insn_append(state, state->vector_body_block, vir::Op::Vbitsel,
                        vir::Type::I32x4, 0, a, b, c);
    } else {
        return vectorize_reject_value(state,
                                      "a value that cannot be vectorized");
    }
    if (v < state->value_count)
        state->infos[v].lanes = r;
    return r;
}

/* the operands of in, each through rebuild, then in again in the vector body */
template <typename Rebuild>
uint32_t operands_rebuild(State *state, const vir::Insn &in, Rebuild rebuild)
{
    OperandValues w = {in.a, in.b, in.c};

    for (size_t k = 0; k < 3; k++)
        if (vir::operand_kind_is_value(
                vir::opcode_info(in.op).operand_kinds[k]) &&
            !(w[k] = rebuild(w[k])))
            return 0;
    return insn_append(state, state->vector_body_block, in.op, in.type,
                       in.flags, w[0], w[1], w[2]);
}

/* Reconstruct a scalar address or integer expression for one active lane. */
uint32_t lane_expression_rebuild(State *state, uint32_t v, uint32_t lane,
                                 uint32_t *budget)
{
    if (!*budget)
        return vectorize_reject_value(
            state, "an indexed expression beyond the budget");
    --*budget;
    Info *x = info_get(state, v);
    vir::Insn in = state->insn(v);
    uint32_t vb = state->vector_body_block;
    if (x->kind == Kind::Inv)
        return scalar_make(state, v, Mode::Body);
    if (x->kind == Kind::Lin) {
        uint32_t a = scalar_make(state, v, Mode::Body);
        if (!a || !lane)
            return a;
        if (in.type == vir::Type::Ptr)
            return address_advance(
                state, vb, vb, v, a,
                constant_integer(state, vb, vir::Type::I64, lane * x->step));
        return insn_append(
            state, vb, vir::Op::Add, in.type, 0, a,
            constant_integer(state, vb, addend_type(in.type), lane * x->step),
            0);
    }
    if (x->kind == Kind::Mask) {
        uint32_t a = mask_make(state, v);
        if (!a)
            return 0;
        uint32_t r = insn_append(state, vb, vir::Op::Vextract, state->ity, 0, a,
                                 lane, 0);
        if (state->ity == vir::Type::I32)
            return r;
        return insn_append(state, vb, vir::Op::Trunc, vir::Type::I32, 0, r, 0,
                           0);
    }
    if (x->kind == Kind::Vec || x->kind == Kind::Carry) {
        uint32_t a = vector_make(state, v);
        if (!a)
            return 0;
        return insn_append(state, vb, vir::Op::Vextract, in.type, 0, a, lane,
                           0);
    }
    if (x->kind == Kind::W32 && in.op == vir::Op::Load) {
        if (!x->lanes)
            return vectorize_reject_value(
                state, "an indexed operand used before its load");
        uint32_t a = insn_append(state, vb, vir::Op::Vextract, vir::Type::I32,
                                 0, x->lanes, lane, 0);
        return insn_append(state, vb, vir::Op::Ext, vir::Type::I64,
                           2 | (in.flags & vir::VirInsnFlagMs), a, 0, 0);
    }
    if (x->kind == Kind::Scalar || x->kind == Kind::W32)
        return operands_rebuild(state, in, [&](uint32_t w) {
            return lane_expression_rebuild(state, w, lane, budget);
        });
    return vectorize_reject_value(state,
                                  "an address operand that cannot be expanded");
}

/* Clone only the recurrence expression; independent work stays packed. */
uint32_t lane_recurrence_rebuild(State *state, uint32_t v, uint32_t lane,
                                 uint32_t *budget)
{
    for (const auto &entry : state->fold_range())
        if (v == entry.p)
            return entry.cur;
    if (info_get(state, v)->kind != Kind::Fold)
        return lane_expression_rebuild(state, v, lane, budget);
    if (!*budget || state->insn(v).op == vir::Op::Bparam)
        return vectorize_reject_value(
            state, "an ordered reduction expression beyond the budget");
    --*budget;
    return operands_rebuild(state, state->insn(v), [&](uint32_t w) {
        return lane_recurrence_rebuild(state, w, lane, budget);
    });
}

/* A vector of the vf scalars in val (lane i = val[i]) at the end of the vector body.  On x86-64
 * 32- and 64-bit lanes are joined by unpacks (punpckldq, punpcklqdq; the integer forms also
 * for floats, whose operator table has no others): three for four lanes, where an insert per
 * lane costs three shuffles each (SSE2 has no insert of a float or dword). */
uint32_t lanes_join(State *state, const uint32_t *val, vir::Type scalar_type)
{
    uint32_t vb = state->vector_body_block;
    vir::Type vt = vector_type(state, scalar_type);
    uint32_t (*code)(const char *) = state->ctx->x86_operator_code;

    if (code && (state->vf == 4 || state->vf == 2) &&
        (state->esz == 4 || state->esz == 8)) {
        std::array<uint32_t, 4> sp = {};

        for (uint32_t lane = 0; lane < state->vf; lane++)
            sp[lane] =
                insn_append(state, vb, vir::Op::Vsplat, vt, 0, val[lane], 0, 0);
        const char *low = "punpckldq", *both = "punpcklqdq";
        if (state->esz == 8)
            low = "punpcklqdq";
        uint32_t x = insn_append(state, vb, vir::Op::X86, vt, 0, sp[0], sp[1],
                                 code(low));
        if (state->vf == 2)
            return x;
        uint32_t y = insn_append(state, vb, vir::Op::X86, vt, 0, sp[2], sp[3],
                                 code(low));
        return insn_append(state, vb, vir::Op::X86, vt, 0, x, y, code(both));
    }
    uint32_t x = insn_append(state, vb, vir::Op::Vsplat, vt, 0, val[0], 0, 0);
    for (uint32_t lane = 1; lane < state->vf; lane++)
        x = insn_append(state, vb, vir::Op::Vinsert, vt, 0, x, val[lane], lane);
    return x;
}

/* vf loads (or stores of extracted lanes, when value is not 0) of type ty at a, a + stride, ... */
uint32_t lanes_gather(State *state, const vir::Insn &in, uint32_t a,
                      int64_t stride)
{
    uint32_t vb = state->vector_body_block;
    std::array<uint32_t, 8> val = {};

    for (uint32_t lane = 0; lane < state->vf; lane++) {
        uint32_t addr = a;
        if (lane)
            addr = address_advance(
                state, vb, vb, in.a, a,
                constant_integer(state, vb, vir::Type::I64, lane * stride));
        val[lane] = insn_append(state, vb, vir::Op::Load, in.type, in.flags,
                                addr, in.b, 0);
    }
    return lanes_join(state, val.data(), in.type);
}

/* the 4-byte words of x (0 to 3) and y (4 to 7) that `words` names */
uint32_t words_shuffle(State *state, uint32_t x, uint32_t y,
                       const std::array<uint32_t, 4> &words)
{
    std::array<uint32_t, 4> choices = {};

    for (size_t k = 0; k < 4; k++)
        choices[k] = words[k] * 0x04040404 + 0x03020100;
    const uint32_t list = vir::extra_add(state->f, choices.data(), 4);
    return insn_append(state, state->vector_body_block, vir::Op::Vshuffle,
                       state->insn(x).type, 0, x, y, list);
}

/* the vectors that hold records, from the lanes of each field (to_fields: the other way), in place */
void record_turn(State *state, std::array<uint32_t, 4> &x, uint32_t count,
                 bool to_fields)
{
    using Words = std::array<uint32_t, 4>;
    constexpr Words LOW = {0, 4, 1, 5}, HIGH = {2, 6, 3, 7},
                    LOW_HALVES = {0, 1, 4, 5}, HIGH_HALVES = {2, 3, 6, 7},
                    EVEN = {0, 2, 4, 6}, ODD = {1, 3, 5, 7};
    const std::array<uint32_t, 4> from = x;
    Words low = LOW, high = HIGH;

    if (state->vf == 2)
        low = LOW_HALVES, high = HIGH_HALVES;
    else if (count == 2 && to_fields)
        low = EVEN, high = ODD;
    const uint32_t a = words_shuffle(state, from[0], from[1], low),
                   b = words_shuffle(state, from[0], from[1], high);
    if (count == 2) {
        x[0] = a, x[1] = b;
        return;
    }
    /* (four by four: the same either way) */
    const uint32_t c = words_shuffle(state, from[2], from[3], low),
                   d = words_shuffle(state, from[2], from[3], high);
    x[0] = words_shuffle(state, a, c, LOW_HALVES);
    x[1] = words_shuffle(state, a, c, HIGH_HALVES);
    x[2] = words_shuffle(state, b, d, LOW_HALVES);
    x[3] = words_shuffle(state, b, d, HIGH_HALVES);
}

/* the address of vector k of those that hold `record`; 0 with a reason */
uint32_t record_address(State *state, const Record &record, uint32_t k)
{
    const uint32_t vb = state->vector_body_block, first = record.fields[0];
    bool rev = false;
    const uint32_t a = address_make(state, first, &rev);

    if (!a || !k)
        return a;
    return address_advance(
        state, vb, vb, state->insn(first).a, a,
        constant_integer(state, vb, vir::Type::I64, k * record.apart));
}

/* the alias tag of the vectors that hold `record`: that of its fields, 0 where they have several */
uint32_t record_tag(const State *state, const Record &record)
{
    const uint32_t tag = vir::access_tag(&state->insn(record.fields[0]));

    for (const uint32_t field :
         common::vspan(record.fields.data(), record.count))
        if (vir::access_tag(&state->insn(field)) != tag)
            return 0;
    return tag;
}

/* the lanes of every load of `record` */
bool record_load(State *state, const Record &record)
{
    const vir::Insn in = state->insn(record.fields[0]);
    std::array<uint32_t, 4> x = {};

    for (uint32_t k = 0; k < record.count; k++) {
        const uint32_t a = record_address(state, record, k);
        if (!a)
            return false;
        x[k] = insn_append(state, state->vector_body_block, vir::Op::Load,
                           vector_type(state, in.type), in.flags, a,
                           record_tag(state, record), 0);
    }
    record_turn(state, x, record.count, true);
    for (uint32_t k = 0; k < record.count; k++)
        state->infos[record.fields[k]].lanes = x[k];
    return !state->why;
}

/* every store of `record` */
bool record_store(State *state, const Record &record)
{
    const vir::Insn in = state->insn(record.fields[0]);
    std::array<uint32_t, 4> x = {};

    for (uint32_t k = 0; k < record.count; k++)
        if (!(x[k] = vector_make(state, state->insn(record.fields[k]).b)))
            return false;
    record_turn(state, x, record.count, false);
    for (uint32_t k = 0; k < record.count; k++) {
        const uint32_t a = record_address(state, record, k);
        if (!a)
            return false;
        insn_append(state, state->vector_body_block, vir::Op::Store,
                    vir::Type::Void, in.flags, a, x[k],
                    record_tag(state, record));
    }
    return !state->why;
}

/* the last lane of x, then those of y but its last */
uint32_t lanes_after(State *state, uint32_t x, uint32_t y, vir::Type vt)
{
    const uint32_t vb = state->vector_body_block;

    if (state->traits->shuffles_bytes) {
        std::array<uint32_t, 4> choices = {}; /* 16 bytes of x and y */
        for (uint32_t k = 0; k < 16; k++)
            choices[k / 4] |= (k + 16 - state->esz) << (8 * (k % 4));
        const uint32_t list = vir::extra_add(state->f, choices.data(), 4);
        return insn_append(state, vb, vir::Op::Vshuffle, vt, 0, x, y, list);
    }
    const vir::Type ty = vir::type_element(vt);
    uint32_t lane =
        insn_append(state, vb, vir::Op::Vextract, ty, 0, x, state->vf - 1, 0);
    uint32_t r = insn_append(state, vb, vir::Op::Vsplat, vt, 0, lane, 0, 0);
    for (uint32_t k = 1; k < state->vf; k++) {
        lane = insn_append(state, vb, vir::Op::Vextract, ty, 0, y, k - 1, 0);
        r = insn_append(state, vb, vir::Op::Vinsert, vt, 0, r, lane, k);
    }
    return r;
}

/* the lanes of a carried value: lane i the previous iteration's (lane i - 1 of its next value);
   0 with no reason: v is no such value */
uint32_t carry_lanes(State *state, uint32_t v, vir::Type vt)
{
    for (auto &carry : common::vspan(state->carry.data(), state->ncarry)) {
        if (carry.p != v)
            continue;
        if (carry.busy)
            return vectorize_reject_value(state, "a cyclic carried expression");
        carry.busy = true;
        carry.lanes = vector_make(state, carry.next);
        carry.busy = false;
        if (!carry.lanes)
            return 0;
        return lanes_after(state, carry.par, carry.lanes, vt);
    }
    return 0;
}

/* the lanes of `m < w ? 0 : m - w` (clamped_sub_match) */
uint32_t clamped_sub_lanes(State *state, uint32_t m, uint32_t bound,
                           vir::Type vt)
{
    uint32_t vb = state->vector_body_block, vph = state->vector_header_block,
             a = 0, b = 0, c = 0, r = 0;
    uint32_t (*x86_operator_code)(const char *) = state->ctx->x86_operator_code;

    if (x86_operator_code) {
        /* x86-64: psubusw m, min(w, 65535); a bound above 65535 is above every m, and 65535
           leaves every lane 0 as well */
        if (!(a = vector_make(state, m)) ||
            !(c = scalar_make(state, bound, Mode::Body)))
            return 0;
        uint32_t top = constant_integer(state, vph, vir::Type::I32, 0xffff);

        b = insn_append(state, vph, vir::Op::Icmp, vir::Type::I32, 7 /* ule */,
                        c, top, 0);
        c = insn_append(state, vph, vir::Op::Select, vir::Type::I32, 0, b, c,
                        top);
        c = insn_append(state, vph, vir::Op::Vsplat, vt, 0, c, 0, 0);
        return insn_append(state, vb, vir::Op::X86, vt, 0, a, c,
                           x86_operator_code("psubusw"));
    }
    if (!(a = vector_make(state, m)) || !(b = vector_make(state, bound)) ||
        !(c = scalar_make(state, bound, Mode::Body)))
        return 0;
    /* a bound above 65535 is above every m: all lanes 0 */
    c = insn_append(state, vph, vir::Op::Icmp, vir::Type::I32, 7 /* ule */, c,
                    constant_integer(state, vph, vir::Type::I32, 0xffff), 0);
    c = insn_append(state, vph, vir::Op::Sub, vir::Type::I32, 0,
                    constant_integer(state, vph, vir::Type::I32, 0), c, 0);
    c = insn_append(state, vph, vir::Op::Vsplat, vt, 0, c, 0, 0);
    r = insn_append(state, vb, vir::Op::Vicmp, vt, 9 /* uge */, a, b, 0);
    r = insn_append(state, vb, vir::Op::And, vt, 0, r, c, 0);
    a = insn_append(state, vb, vir::Op::Sub, vt, 0, a, b, 0);
    return insn_append(state, vb, vir::Op::And, vt, 0, a, r, 0);
}

/* the lanes of load v, made out of its place for a recurrence that needs it */
uint32_t recurrence_load_lanes(State *state, uint32_t v, const vir::Insn &in,
                               vir::Type vt)
{
    /* A recurrence can need a later load. Move it past no store (an alias or a weak symbol
       can name the same storage as another symbol). */
    const Info *addr = info_get(state, in.a);
    uint32_t pos = UINT32_MAX, a = 0, r = 0;

    for (const auto &entry :
         common::vspan(state->accesses.data(), state->access_count))
        if (entry.insn == v)
            pos = entry.position;
    if (pos == UINT32_MAX || (addr->step != static_cast<int64_t>(state->esz) &&
                              addr->step != -static_cast<int64_t>(state->esz)))
        return vectorize_reject_value(state, "an indexed recurrence load");
    for (uint32_t k = 0; k < state->access_count; k++)
        if (state->accesses[k].store && state->accesses[k].position < pos &&
            store_near(state, v, k))
            return vectorize_reject_value(
                state, "a recurrence load that may cross a store");
    bool rev = false;
    if (!(a = address_make(state, v, &rev)))
        return 0;
    r = insn_append(state, state->vector_body_block, vir::Op::Load, vt,
                    in.flags & ~static_cast<uint32_t>(vir::VirInsnFlagMs), a,
                    in.b, 0);
    if (rev)
        r = insn_append(state, state->vector_body_block, vir::Op::Vrev, vt, 0,
                        r, 0, 0);
    return r;
}

/* how the 8 bytes of eight 1-byte elements are loaded and stored: an f64 at any address, tag 0 */
constexpr uint32_t BYTES_ACCESS = 3;
/* ... and the 4 bytes of four, as an integer's low half */
constexpr uint32_t FOUR_BYTES_ACCESS = 2;

uint32_t bytes_load(State *state, uint32_t address)
{
    const uint32_t vb = state->vector_body_block;

    if (state->vf == 8)
        return insn_append(state, vb, vir::Op::Load, vir::Type::F64,
                           BYTES_ACCESS, address, 0, 0);
    const uint32_t bits = insn_append(state, vb, vir::Op::Load, vir::Type::I64,
                                      FOUR_BYTES_ACCESS, address, 0, 0);
    return insn_append(state, vb, vir::Op::Bitcast, vir::Type::F64, 0, bits, 0,
                       0);
}

void bytes_store(State *state, uint32_t address, uint32_t x)
{
    const uint32_t vb = state->vector_body_block;
    uint32_t access = BYTES_ACCESS;

    if (state->vf != 8) {
        x = insn_append(state, vb, vir::Op::Bitcast, vir::Type::I64, 0, x, 0,
                        0);
        access = FOUR_BYTES_ACCESS;
    }
    insn_append(state, vb, vir::Op::Store, vir::Type::Void, access, address, x,
                0);
}

/* 255 in each 16-bit lane */
uint32_t byte_mask(State *state)
{
    const uint32_t vph = state->vector_header_block;

    return insn_append(state, vph, vir::Op::Vsplat, vir::Type::I16x8, 0,
                       constant_integer(state, vph, vir::Type::I32, 0xff), 0,
                       0);
}

/* min(a, b) is a less what it has above b, max(a, b) is b and that */
uint32_t extremum_lanes(State *state, const Extremum &extremum, vir::Type vt)
{
    const uint32_t vb = state->vector_body_block,
                   a = vector_make(state, extremum.a),
                   b = vector_make(state, extremum.b);

    if (!a || !b)
        return 0;
    uint32_t above = 0;
    if (state->ctx->x86_operator_code) {
        above = insn_append(state, vb, vir::Op::X86, vt, 0, a, b,
                            state->ctx->x86_operator_code("psubusw"));
    } else {
        const uint32_t is_above =
            insn_append(state, vb, vir::Op::Vicmp, vt, 9 /* uge */, a, b, 0);
        above = insn_append(state, vb, vir::Op::Sub, vt, 0, a, b, 0);
        above = insn_append(state, vb, vir::Op::And, vt, 0, above, is_above, 0);
    }
    if (extremum.is_maximum)
        return insn_append(state, vb, vir::Op::Add, vt, 0, b, above, 0);
    return insn_append(state, vb, vir::Op::Sub, vt, 0, a, above, 0);
}

/* the load of the element in front of load q's, a pair of which each round reads both; 0 none */
uint32_t pair_low(State *state, uint32_t q)
{
    const Info *x = info_get(state, state->insn(q).a);

    for (const Access &access :
         common::vspan(state->accesses.data(), state->access_count)) {
        const Info *y = info_get(state, state->insn(access.insn).a);
        if (y->has_object == x->has_object &&
            y->object_value == x->object_value && y->step == x->step &&
            y->term_value == x->term_value &&
            y->term_factor == x->term_factor &&
            y->constant + state->esz == x->constant)
            return access.insn;
    }
    return 0;
}

/* whether load q reads one half of a pair whose other half is read too */
bool pair_is_whole(State *state, uint32_t q)
{
    if (pair_low(state, q))
        return true;
    for (const Access &access :
         common::vspan(state->accesses.data(), state->access_count))
        if (pair_low(state, access.insn) == q)
            return true;
    return false;
}

uint32_t x86_make(State *state, const char *name, vir::Type type, uint32_t a,
                  uint32_t b)
{
    return insn_append(state, state->vector_body_block, vir::Op::X86, type, 0,
                       a, b, state->ctx->x86_operator_code(name));
}

/* x shifted by 16 bits, each lane */
uint32_t words_shift(State *state, vir::Op op, uint32_t x)
{
    const uint32_t vb = state->vector_body_block;

    return insn_append(state, vb, op, vir::Type::I32x4, 0, x,
                       constant_integer(state, vb, vir::Type::I32, 16), 0);
}

/* what the lanes v are the high halves of, sign-extended; 0: v is made otherwise */
uint32_t high_words_of(const State *state, uint32_t v)
{
    const vir::Insn &in = state->insn(v);
    int64_t k = 0;

    if (in.op == vir::Op::Ashr &&
        vir::alias::signed_constant(state->f, in.b, &k) && k == 16)
        return in.a;
    return 0;
}

/* ... the low halves of */
uint32_t low_words_of(const State *state, uint32_t v)
{
    const uint32_t high = high_words_of(state, v);
    int64_t k = 0;

    if (high && state->insn(high).op == vir::Op::Shl &&
        vir::alias::signed_constant(state->f, state->insn(high).b, &k) &&
        k == 16)
        return state->insn(high).a;
    return 0;
}

/* a * b, 16-bit numbers in 32-bit lanes, by pmaddwd: a product of the lanes' low halves and one of
   their high ones, which a's zeros make 0, added (SSE2's only other way is two pmuludq and three
   shuffles); 0: not such numbers */
uint32_t words_multiply(State *state, uint32_t a, uint32_t b)
{
    const uint32_t high = high_words_of(state, a);

    if (!high || !high_words_of(state, b))
        return 0;
    if (const uint32_t low = low_words_of(state, b))
        b = low;
    return x86_make(state, "pmaddwd", vir::Type::I32x4,
                    words_shift(state, vir::Op::Lshr, high), b);
}

/* v, a sum of two products, those of the low and of the high halves of the same lanes: pmaddwd */
uint32_t words_products_sum(State *state, const vir::Insn &in)
{
    const vir::Insn x = state->insn(in.a), y = state->insn(in.b);

    if (in.op != vir::Op::Add || x.op != vir::Op::Mul || y.op != vir::Op::Mul)
        return 0;
    const std::array<uint32_t, 4> factors = {x.a, x.b, y.a, y.b};
    std::array<uint32_t, 4> low = {}, high = {};
    for (size_t k = 0; k < 4; k++) {
        const uint32_t lanes = vector_make(state, factors[k]);
        if (!lanes)
            return 0;
        low[k] = low_words_of(state, lanes);
        if (!low[k])
            high[k] = high_words_of(state, lanes);
    }
    for (const size_t first : {size_t{0}, size_t{2}}) {
        const size_t second = 2 - first;
        const uint32_t a = low[first], b = low[first + 1];
        if (a && b &&
            ((high[second] == a && high[second + 1] == b) ||
             (high[second] == b && high[second + 1] == a)))
            return x86_make(state, "pmaddwd", vir::Type::I32x4, a, b);
    }
    return 0;
}

/* v is `x < k ? x : k` (is_minimum) or `x > k ? x : k`, signed: x; else 0 */
uint32_t bounded_by(const State *state, uint32_t v, int64_t bound,
                    bool is_minimum)
{
    const vir::Insn &in = state->insn(v);
    int64_t taken = 0, tested = 0;

    if (in.op != vir::Op::Select || in.type != vir::Type::I32)
        return 0;
    const vir::Insn &test = state->insn(in.a);
    const uint32_t cc = test.flags & 15; /* 2 slt, 3 sle, 4 sgt, 5 sge */
    if (test.op != vir::Op::Icmp || cc < 2 || cc > 5 ||
        !vir::alias::signed_constant(state->f, test.b, &tested))
        return 0;
    const bool is_less = cc < 4;
    uint32_t x = in.b, k = in.c;
    if (is_less != is_minimum)
        std::swap(x, k);
    if (x != test.a || !vir::alias::signed_constant(state->f, k, &taken) ||
        taken != bound)
        return 0;
    /* (x < k + 1 is x <= k; and at x = k either way gives k) */
    const int64_t edge = tested - bound;
    if (!edge || edge == (cc == 2 || cc == 5 ? 1 : -1))
        return x;
    return 0;
}

/* what is stored for v: x for x kept within a 16-bit number, as packssdw does it; else v */
uint32_t clamped_by_packing(const State *state, uint32_t v)
{
    for (const bool is_minimum : {true, false}) {
        const int64_t bound = is_minimum ? INT16_MAX : INT16_MIN;
        const int64_t other = is_minimum ? INT16_MIN : INT16_MAX;
        const uint32_t x = bounded_by(state, v, bound, is_minimum);
        if (!x)
            continue;
        if (const uint32_t y = bounded_by(state, x, other, !is_minimum))
            return y;
    }
    return v;
}

/* the lanes of load q, which reads one half of a pair; of the loads of both, from one vector */
uint32_t pair_load(State *state, uint32_t q)
{
    bool rev = false;
    uint32_t low = pair_low(state, q);
    if (!low)
        low = q;
    const uint32_t a = address_make(state, low, &rev);
    if (!a)
        return 0;
    const uint32_t both =
        insn_append(state, state->vector_body_block, vir::Op::Load,
                    vir::Type::I32x4, 2, a, 0, 0);
    for (const Access &access :
         common::vspan(state->accesses.data(), state->access_count)) {
        uint32_t x = both;
        if (access.insn == low)
            x = words_shift(state, vir::Op::Shl, both);
        else if (pair_low(state, access.insn) != low)
            continue;
        vir::Op shift = vir::Op::Lshr;
        if (state->insn(access.insn).flags & vir::VirInsnFlagMs)
            shift = vir::Op::Ashr;
        state->infos[access.insn].lanes = words_shift(state, shift, x);
    }
    return state->infos[q].lanes;
}

/* the lanes of load q, of 2-byte elements */
uint32_t words_load(State *state, uint32_t q, const vir::Insn &in)
{
    const uint32_t vb = state->vector_body_block;
    const bool is_signed = in.flags & vir::VirInsnFlagMs;
    const auto size = static_cast<int64_t>(state->esz);
    bool rev = false;

    if (info_get(state, in.a)->step == 2 * size)
        return pair_load(state, q);
    const uint32_t a = address_make(state, q, &rev);
    if (!a)
        return 0;
    uint32_t x = insn_append(state, vb, vir::Op::Load, vir::Type::F64,
                             BYTES_ACCESS, a, 0, 0);
    x = x86_make(state, "movq", vir::Type::F64x2, x, x);
    x = insn_append(state, vb, vir::Op::Bitcast, vir::Type::I32x4, 0, x, 0, 0);
    x = x86_make(state, "punpcklwd", vir::Type::I32x4, x, x);
    vir::Op shift = vir::Op::Lshr;
    if (is_signed)
        shift = vir::Op::Ashr;
    x = words_shift(state, shift, x);
    if (rev)
        x = insn_append(state, vb, vir::Op::Vrev, vir::Type::I32x4, 0, x, 0, 0);
    return x;
}

/* the low halves of what v's lanes are, stored at address a */
bool words_store(State *state, uint32_t v, uint32_t a, bool rev)
{
    const uint32_t vb = state->vector_body_block,
                   stored = clamped_by_packing(state, v);
    uint32_t x = vector_make(state, stored);

    if (!x)
        return false;
    /* (packssdw keeps a lane that is a signed 16-bit number) */
    if (stored == v && !high_words_of(state, x))
        x = words_shift(state, vir::Op::Ashr,
                        words_shift(state, vir::Op::Shl, x));
    if (rev)
        x = insn_append(state, vb, vir::Op::Vrev, vir::Type::I32x4, 0, x, 0, 0);
    x = x86_make(state, "packssdw", vir::Type::I32x4, x, x);
    x = insn_append(state, vb, vir::Op::Bitcast, vir::Type::F64x2, 0, x, 0, 0);
    x = insn_append(state, vb, vir::Op::Vextract, vir::Type::F64, 0, x, 0, 0);
    insn_append(state, vb, vir::Op::Store, vir::Type::Void, BYTES_ACCESS, a, x,
                0);
    return !state->why;
}

/* the lanes a shifted right by count, the sign coming in.  x86-64 has that for 64-bit lanes in
   AVX-512 alone; elsewhere they are shifted without it, and the bit the sign is at then, turned over and
   taken away again, borrows from all above it */
uint32_t long_lanes_ashr(State *state, uint32_t a, int64_t count)
{
    constexpr vir::Type lanes = vir::Type::I64x2;
    const uint32_t vb = state->vector_body_block,
                   k = constant_integer(state, vb, vir::Type::I32, count);
    vir::WideOperation whole;

    if (state->traits->shifts_long_lanes_signed ||
        (state->vector_bytes > 16 &&
         state->ctx->wide_operation({.op = vir::Op::Ashr,
                                     .lanes = lanes,
                                     .bytes = state->vector_bytes,
                                     .detail = static_cast<uint32_t>(count)},
                                    &whole)))
        return insn_append(state, vb, vir::Op::Ashr, lanes, 0, a, k, 0);
    const uint32_t sign = constant_lanes(
        state, lanes, static_cast<int64_t>((uint64_t{1} << 63) >> count));
    a = insn_append(state, vb, vir::Op::Lshr, lanes, 0, a, k, 0);
    a = insn_append(state, vb, vir::Op::Xor, lanes, 0, a, sign, 0);
    return insn_append(state, vb, vir::Op::Sub, lanes, 0, a, sign, 0);
}

/* the lanes of a Kind::Vec value */
uint32_t vec_lanes(State *state, uint32_t v, vir::Type vt)
{
    const vir::Function *f = state->f;
    vir::Insn in = f->insns[v];
    uint32_t vb = state->vector_body_block, a = 0, b = 0, c = 0;

    if (state->halves &&
        (in.op == vir::Op::Trunc ||
         (in.op == vir::Op::Ext && (vir::insn_width_log2(in.flags) ||
                                    lane_maximum(state, in.a) <= 0xff))))
        return vector_make(state, in.a); /* the same lanes */
    if (state->words)
        if (const uint32_t sum = words_products_sum(state, in))
            return sum;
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
        if (!(a = vector_make(state, in.a)) || !(b = vector_make(state, in.b)))
            return 0;
        if (state->words && in.op == vir::Op::Mul)
            if (const uint32_t product = words_multiply(state, a, b))
                return product;
        return insn_append(state, vb, in.op, vt, 0, a, b, 0);
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        if (const DivisionBy255 d = division_by_255(state, in);
            state->halves && in.op != vir::Op::Shl && d.value) {
            const uint32_t eight =
                constant_integer(state, vb, vir::Type::I32, 8);
            if (!(a = vector_make(state, d.value)))
                return 0;
            if (d.rounding) {
                const uint32_t vph = state->vector_header_block;
                b = insn_append(
                    state, vph, vir::Op::Vsplat, vt, 0,
                    constant_integer(state, vph, vir::Type::I32, d.rounding), 0,
                    0);
                a = insn_append(state, vb, vir::Op::Add, vt, 0, a, b, 0);
            }
            b = insn_append(state, vb, vir::Op::Lshr, vt, 0, a, eight, 0);
            a = insn_append(state, vb, vir::Op::Add, vt, 0, a, b, 0);
            return insn_append(state, vb, vir::Op::Lshr, vt, 0, a, eight, 0);
        }
        if (!(a = vector_make(state, in.a)))
            return 0;
        if (state->halves)
            in.op = vir::Op::Lshr;
        if (in.op == vir::Op::Ashr && vt == vir::Type::I64x2)
            return long_lanes_ashr(state, a, info_get(state, in.b)->constant);
        return insn_append(state, vb, in.op, vt, 0, a,
                           constant_integer(state, vb, vir::Type::I32,
                                            info_get(state, in.b)->constant),
                           0);
    case vir::Op::Ext: { /* (from the low bits of an i32 lane) */
        const int64_t width = 8 << vir::insn_width_log2(in.flags);

        if (!(a = vector_make(state, in.a)) || width >= 32)
            return a;
        if (state->halves)
            return insn_append(state, vb, vir::Op::And, vt, 0, a,
                               byte_mask(state), 0);
        if (!(in.flags & vir::VirInsnFlagMs)) {
            uint32_t vph = state->vector_header_block;

            b = insn_append(state, vph, vir::Op::Vsplat, vt, 0,
                            constant_integer(state, vph, vir::Type::I32,
                                             (int64_t{1} << width) - 1),
                            0, 0);
            return insn_append(state, vb, vir::Op::And, vt, 0, a, b, 0);
        }
        b = constant_integer(state, vb, vir::Type::I32, 32 - width);
        a = insn_append(state, vb, vir::Op::Shl, vt, 0, a, b, 0);
        return insn_append(state, vb, vir::Op::Ashr, vt, 0, a, b, 0);
    }
    case vir::Op::Fma:
        if (!(a = vector_make(state, in.a)) ||
            !(b = vector_make(state, in.b)) || !(c = vector_make(state, in.c)))
            return 0;
        return insn_append(state, vb, vir::Op::Fma, vt, in.flags, a, b, c);
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
    case vir::Op::Fround: {
        uint16_t mode = 0;
        if (in.op == vir::Op::Fround)
            mode = in.flags;
        if (!(a = vector_make(state, in.a)))
            return 0;
        return insn_append(state, vb, in.op, vt, mode, a, 0, 0);
    }
    case vir::Op::Trunc:
        return lanes_narrow(state, in.a);
    case vir::Op::S2f:
        if (f->insns[in.a].type !=
            state->ity) { /* (an exact i32 index into 64-bit lanes) */
            int64_t cc = info_get(state, in.a)->step;

            if (!(a = scalar_make(state, in.a, Mode::Body)))
                return 0;
            a = insn_append(state, vb, vir::Op::Ext, vir::Type::I64,
                            2 | vir::VirInsnFlagMs, a, 0, 0);
            a = insn_append(state, vb, vir::Op::Vsplat, vir::Type::I64x2, 0, a,
                            0, 0);
            a = insn_append(state, vb, vir::Op::Add, vir::Type::I64x2, 0, a,
                            step_vector(state, cc), 0);
        } else if (!(a = vector_make(state, in.a))) {
            return 0;
        }
        return insn_append(state, vb, vir::Op::Vs2f, vt, 0, a, 0, 0);
    case vir::Op::F2s:
        if (!(a = vector_make(state, in.a)))
            return 0;
        return insn_append(state, vb, vir::Op::Vf2s, vt, 0, a, 0, 0);
    case vir::Op::Select: {
        uint32_t m = 0, bound = 0;

        if (clamped_sub_match(state, v, &m, &bound))
            return clamped_sub_lanes(state, m, bound, vt);
        if (Extremum extremum; extremum_match(state, v, 8, &extremum))
            return extremum_lanes(state, extremum, vt);
        if (!(a = mask_make(state, in.a)) || !(b = vector_make(state, in.b)) ||
            !(c = vector_make(state, in.c)))
            return 0;
        return insn_append(state, vb, vir::Op::Vbitsel, vt, 0, a, b, c);
    }
    case vir::Op::Load:
        if ((a = carry_lanes(state, v, vt)) || state->why)
            return a;
        return recurrence_load_lanes(state, v, in, vt);
    default: /* (a load: made where the scalar loop has it) */
        return vectorize_reject_value(state, "a lane used before it is made");
    }
}

/* v's lanes */
uint32_t vector_make(State *state, uint32_t v)
{
    Info *x = info_get(state, v);
    uint32_t r = 0, a = 0;

    if (v < state->value_count && x->lanes)
        return x->lanes;
    vir::Type ty = state->insn(v).type, vt = vector_type(state, ty);
    if (vt == vir::Type::Void || v >= state->value_count)
        return vectorize_reject_value(
            state, "a value of another width than the loop's lanes");
    switch (x->kind) {
    case Kind::Inv:
        if (!(a = scalar_make(state, v, Mode::Body)))
            return 0;
        if (state->halves && ty == vir::Type::I64) /* (vsplat takes an i32) */
            a = insn_append(state, state->vector_header_block, vir::Op::Trunc,
                            vir::Type::I32, 0, a, 0, 0);
        r = insn_append(state, state->vector_header_block, vir::Op::Vsplat, vt,
                        0, a, 0, 0);
        break;
    case Kind::Lin:
        if (ty != state->ity)
            return vectorize_reject_value(
                state, "a linear value of another width than the lanes");
        r = series_make(state, v);
        if (r || state->why)
            break;
        a = scalar_make(state, v, Mode::Body);
        if (!a)
            return 0;
        a = insn_append(state, state->vector_body_block, vir::Op::Vsplat, vt, 0,
                        a, 0, 0);
        r = insn_append(state, state->vector_body_block, vir::Op::Add, vt, 0, a,
                        step_vector(state, x->step), 0);
        break;
    case Kind::Carry:
        r = carry_lanes(state, v, vt);
        break;
    case Kind::Vec:
        r = vec_lanes(state, v, vt);
        break;
    case Kind::Red:
    case Kind::Redupd:
        return vectorize_reject_value(state, "a sum used inside the loop");
    default:
        return vectorize_reject_value(state,
                                      "a value that cannot be vectorized");
    }
    if (!r)
        return 0;
    state->infos[v].lanes = r;
    return r;
}

/* the address of the four elements load or store q touches in one go, and whether they are
 * reversed: a pointer of the vector body that steps vf * stride (contiguous reversed accesses use
 * the lowest address) */
uint32_t address_make(State *state, uint32_t q, bool *rev)
{
    uint32_t a = state->insn(q).a, s = 0;

    *rev = info_get(state, a)->step == -static_cast<int64_t>(state->esz);
    for (const auto &entry : common::vspan(state->pin.data(), state->npin))
        if (entry.a == a)
            return entry.par;
    if (state->npin == 32)
        return vectorize_reject_value(state, "too many addresses");
    if (!(s = scalar_make(state, a, Mode::T0)))
        return 0;
    if (*rev)
        s = address_advance(
            state, state->vector_header_block, state->vector_header_block, a, s,
            constant_integer(
                state, state->vector_header_block, vir::Type::I64,
                -static_cast<int64_t>((state->vf - 1) * state->esz)));
    state->pin[state->npin].a = a, state->pin[state->npin].rev = *rev;
    state->pin[state->npin].offset = false;
    if (info_get(state, a)->step == static_cast<int64_t>(state->esz)) {
        /* one byte offset serves every access that steps by its size, a vector each iteration:
           an addressing mode with an index, one increment and the loop's test on it */
        uint32_t vb = state->vector_body_block;

        if (!state->offset_par)
            state->offset_par = parameter_new(
                state, vb, vir::Type::I64,
                constant_integer(state, state->vector_header_block,
                                 vir::Type::I64, 0),
                0, 0);
        state->pin[state->npin].offset = true;
        state->pin[state->npin].par = address_advance(
            state, vb, state->vector_header_block, a, s, state->offset_par);
    } else {
        state->pin[state->npin].par = parameter_new(
            state, state->vector_body_block, vir::Type::Ptr, s, 0, 0);
    }
    return state->pin[state->npin++].par;
}

/*
 * Whether the u32 index v, which goes up by step, passes 2^32 - 1 within the vector
 * iterations (nv of them, from v's value at the first); 0 when v cannot be made there.
 */
uint32_t index_wraps(State *state, uint32_t v, int64_t step, uint32_t nv)
{
    uint32_t first = scalar_make(state, v, Mode::T0);

    if (!first)
        return 0;
    uint32_t block = state->vector_header_block;
    uint32_t base =
        insn_append(state, block, vir::Op::Ext, vir::Type::I64, 2, first, 0, 0);
    uint32_t reach =
        insn_append(state, block, vir::Op::Mul, vir::Type::I64, 0, nv,
                    constant_integer(state, block, vir::Type::I64, step), 0);
    uint32_t last = insn_append(state, block, vir::Op::Add, vir::Type::I64, 0,
                                base, reach, 0);
    /* (more iterations than indexes: the product itself could wrap) */
    uint32_t many = insn_append(
        state, block, vir::Op::Icmp, vir::Type::I32, 8, nv,
        constant_integer(state, block, vir::Type::I64, 0xffffffffll), 0);
    uint32_t past = insn_append(
        state, block, vir::Op::Icmp, vir::Type::I32, 8, last,
        constant_integer(state, block, vir::Type::I64, 0x100000000ll), 0);

    return insn_append(state, block, vir::Op::Or, vir::Type::I32, 0, many, past,
                       0);
}

/* [lo, hi): the bytes the accesses of `side` touch in the vector iterations; span = 4 * nv */
bool range_compute(State *state, const State::Side &side, uint32_t span,
                   uint32_t *lo, uint32_t *hi)
{
    const uint32_t x = side.access;
    uint32_t q = 0, vph = state->vector_header_block;
    if (x >= 64) {
        q = state->invariant_loads[x - 64];
    } else {
        q = state->accesses[x].insn;
    }
    uint32_t a = state->insn(q).a, s = scalar_make(state, a, Mode::T0);

    if (!s)
        return false;
    int64_t stride = info_get(state, a)->step, mag = stride;
    if (stride < 0)
        mag = -stride;
    if (x < 64 && mag != state->esz) {
        /* Cover the first through last touched element, including gaps. */
        span = insn_append(
            state, vph, vir::Op::Lshr, vir::Type::I64, 0, span,
            constant_integer(state, vph, vir::Type::I64, state->lg), 0);
        span = insn_append(state, vph, vir::Op::Sub, vir::Type::I64, 0, span,
                           constant_integer(state, vph, vir::Type::I64, 1), 0);
        span =
            insn_append(state, vph, vir::Op::Mul, vir::Type::I64, 0, span,
                        constant_integer(state, vph, vir::Type::I64, mag), 0);
        span = insn_append(
            state, vph, vir::Op::Add, vir::Type::I64, 0, span,
            constant_integer(state, vph, vir::Type::I64, state->esz), 0);
    }
    if (x >= 64) {
        *lo = s,
        *hi = insn_append(
            state, vph, vir::Op::Ptradd, vir::Type::Ptr, 0, s,
            constant_integer(state, vph, vir::Type::I64,
                             1 << vir::insn_width_log2(state->insn(q).flags)),
            0);
    } else if (info_get(state, a)->step > 0) {
        if (side.from != side.to) { /* (the lowest field to the highest) */
            s = insn_append(
                state, vph, vir::Op::Ptradd, vir::Type::Ptr, 0, s,
                constant_integer(state, vph, vir::Type::I64, side.from), 0);
            span =
                insn_append(state, vph, vir::Op::Add, vir::Type::I64, 0, span,
                            constant_integer(state, vph, vir::Type::I64,
                                             side.to - side.from),
                            0);
        }
        *lo = s, *hi = insn_append(state, vph, vir::Op::Ptradd, vir::Type::Ptr,
                                   0, s, span, 0);
    } else {
        *hi = insn_append(
            state, vph, vir::Op::Ptradd, vir::Type::Ptr, 0, s,
            constant_integer(state, vph, vir::Type::I64, state->esz), 0);
        uint32_t back = insn_append(state, vph, vir::Op::Neg, vir::Type::I64, 0,
                                    span, 0, 0);
        *lo = insn_append(state, vph, vir::Op::Ptradd, vir::Type::Ptr, 0, *hi,
                          back, 0);
    }
    return true;
}

/* nx = p + *K: adds and subtracts of constants on the way from parameter p to its next value.
 * A step that is a value from outside the loop counts as 1 and is noted in S->one */
bool step_chain_find(State *state, uint32_t p, uint32_t nx, int64_t *k_value,
                     bool *nsw)
{
    const vir::Function *f = state->f;
    uint32_t v = nx, none0 = state->none;
    uint64_t sum =
        0; /* (modulo 2^64, as the updates step: no signed overflow here) */

    *k_value = 0, *nsw = true;
    for (int n = 0; v != p; n++) {
        int64_t k = 0;

        if (n == 8 || v >= state->value_count ||
            state->block_of[v] == vir::BLOCK_NONE ||
            !state->in_loop[state->block_of[v]]) {
            state->none = none0;
            return false;
        }
        vir::Insn insn = f->insns[v];
        if (insn.op != vir::Op::Add && insn.op != vir::Op::Sub &&
            insn.op != vir::Op::Ptradd) {
            state->none = none0;
            return false;
        }
        uint32_t a = insn.a, b = insn.b;
        if (vir::alias::signed_constant(f, b, &k)) {
            if (insn.op == vir::Op::Sub) {
                sum -= static_cast<uint64_t>(k);
            } else {
                sum += static_cast<uint64_t>(k);
            }
        } else if (insn.op == vir::Op::Add && b < state->value_count &&
                   f->insns[b].op != vir::Op::Iconst &&
                   (state->block_of[b] == vir::BLOCK_NONE ||
                    !state->in_loop[state->block_of[b]]) &&
                   state->none < 8 && !value_counts_rounds(state, b)) {
            state->one[state->none++] = b;
            sum += 1;
        } else {
            state->none = none0;
            return false;
        }
        if (insn.type == vir::Type::I32 && !(insn.flags & vir::VirInsnFlagNsw))
            *nsw = false;
        v = a;
    }
    *k_value = static_cast<int64_t>(sum);
    if (*k_value)
        return true;
    state->none = none0;
    return false;
}

/* the inverse of an integer condition (the branch goes on when it fails) */
constexpr std::array<uint32_t, 10> inverse_condition = {1, 0, 5, 4, 3,
                                                        2, 9, 8, 7, 6};

/* the loop goes on while parameter p is below an invariant, unsigned, or not equal to it: the
 * header's test (stepping 1 from below, p reaches the bound before it could wrap; the vector loop
 * is entered only when it starts below: the span's test) */
bool loop_test_is_unsigned_less(const State *state, uint32_t p)
{
    const vir::Function *f = state->f;
    uint32_t t = vir::block_terminator(f, state->header), c = f->insns[t].a,
             cc = 0;

    if (state->bottom_tested || c >= state->value_count ||
        f->insns[c].op != vir::Op::Icmp || state->block_of[c] != state->header)
        return false;
    cc = f->insns[c].flags & 15;
    if (f->insns[t].b == state->exit)
        cc = inverse_condition[cc];
    return ((cc == 6 || cc == 1) && f->insns[c].a == p) ||
           ((cc == 8 || cc == 1) && f->insns[c].b == p);
}

/* Does the update depend on this carried parameter, without following another parameter? */
bool update_depends_on_parameter(const State *state, uint32_t v, uint32_t p,
                                 uint32_t *budget)
{
    if (v == p)
        return true;
    if (!*budget)
        return true;
    --*budget;
    vir::Insn in = state->insn(v);
    if (state->block_of[v] == vir::BLOCK_NONE || in.op == vir::Op::Bparam)
        return false;
    OperandValues w = {in.a, in.b, in.c};
    for (size_t k = 0; k < 3; k++)
        if (vir::operand_kind_is_value(
                vir::opcode_info(in.op).operand_kinds[k]) &&
            update_depends_on_parameter(state, w[k], p, budget))
            return true;
    return false;
}

/*
 * Whether the low 16 bits of v are made of the low 16 bits of loads and invariants alone, by
 * operations a 16-bit lane has.
 */
bool half_value(State *state, uint32_t v, uint32_t *budget)
{
    const Info *x = info_get(state, v);
    vir::Insn in = state->insn(v);

    if (!*budget || !is_integer_lane(state, in.type))
        return false;
    (*budget)--;
    if (x->kind == Kind::Inv)
        return true;
    if (x->kind != Kind::Vec)
        return false;
    switch (in.op) {
    case vir::Op::Load:
        return vir::insn_width_log2(in.flags) == state->lg;
    case vir::Op::Ext:
    case vir::Op::Trunc:
    case vir::Op::Ashr:
    case vir::Op::Lshr: /* (classify_shift: by a constant, all bits there) */
        return half_value(state, in.a, budget);
    case vir::Op::Mul:
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
        return half_value(state, in.a, budget) &&
               half_value(state, in.b, budget);
    case vir::Op::Select: {
        uint32_t m = 0, bound = 0;

        if (clamped_sub_match(state, v, &m, &bound))
            return half_value(state, m, budget);
        Extremum extremum;
        return extremum_match(state, v, 8, &extremum) &&
               half_value(state, extremum.a, budget) &&
               half_value(state, extremum.b, budget);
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
bool halves_check(State *state)
{
    int64_t direction = 0;

    if ((state->reduction_count && !state->narrow_sums && !state->half_sums) ||
        state->nfold || state->ncarry || state->gather_count)
        return vectorize_reject(
            state, "16-bit lanes: a sum, a recurrence or an indexed read");
    if (state->half_sums)
        for (const Reduction &reduction :
             common::vspan(state->reductions.data(), state->reduction_count)) {
            uint32_t budget = 64;
            bool fits = reduction.join == Join::Sum &&
                        half_value(state, reduction.operand, &budget);
            for (const Term &term :
                 common::vspan(reduction.terms.data(), reduction.term_count))
                fits = fits && half_value(state, term.operand, &budget);
            if (!fits)
                return vectorize_reject(state,
                                        "16-bit lanes: a sum of what needs "
                                        "more than their arithmetic");
        }
    for (uint32_t i = 0; i < state->access_count; i++) {
        vir::Insn in = state->insn(state->accesses[i].insn);
        uint32_t budget = 64;
        int64_t step = info_get(state, in.a)->step;

        if (!direction)
            direction = step;
        const auto size = static_cast<int64_t>(state->esz);
        if (vir::insn_width_log2(in.flags) != state->lg || step != direction ||
            (step != size && step != -size))
            return vectorize_reject(
                state, "16-bit lanes: an access that is not the next element");
        if (state->accesses[i].store && !half_value(state, in.b, &budget))
            return vectorize_reject(
                state, "16-bit lanes: a stored value needs more than their "
                       "arithmetic");
    }
    return true;
}

/* 32-bit lanes of 2-byte elements: each access of the next element; or, where nothing is stored,
   of the next pair.  (A pair is read as one lane, so both of its halves have to be the loop's.) */
bool words_check(State *state)
{
    const auto size = static_cast<int64_t>(state->esz);
    bool stores = false, pairs = false;

    if (state->nfold || state->ncarry || state->gather_count)
        return vectorize_reject(state,
                                "words: a recurrence or an indexed read");
    for (const Access &access :
         common::vspan(state->accesses.data(), state->access_count)) {
        const int64_t step = info_get(state, state->insn(access.insn).a)->step;

        stores = stores || access.store;
        if (step == size || step == -size)
            continue;
        pairs = true;
        if (step != 2 * size || access.store ||
            !pair_is_whole(state, access.insn))
            return vectorize_reject(
                state, "words: an access that is not the next element");
    }
    if (stores && pairs)
        return vectorize_reject(state, "words: a store beside pairs");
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

/* v is another value in another iteration: made in the loop, of H's parameters */
bool value_varies(const State *state, uint32_t v, uint32_t *budget)
{
    const vir::Function *f = state->f;

    if (!defined_in_loop(state, v))
        return false;
    const vir::Insn &in = f->insns[v];
    if (in.op == vir::Op::Bparam || !*budget)
        return true;
    (*budget)--;
    const vir::OpcodeInfo &info = vir::opcode_info(in.op);
    const OperandValues operands = {in.a, in.b, in.c};
    for (size_t k = 0; k < operands.size(); k++)
        if (vir::operand_kind_is_value(info.operand_kinds[k]) &&
            value_varies(state, operands[k], budget))
            return true;
    return false;
}

/* v is `d < 0 ? -d : d` of d = x - y, or `x < y ? y - x : x - y`, x and y bytes read
   zero-extended: how far they are apart */
bool byte_distance_match(const State *state, uint32_t v, uint32_t *x,
                         uint32_t *y)
{
    const vir::Function *f = state->f;
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Select || in.type != vir::Type::I32)
        return false;
    const vir::Insn &test = f->insns[in.a];
    const uint32_t cc = test.flags & 15;
    if (test.op != vir::Op::Icmp || cc < 2 || f->insns[test.a].type != in.type)
        return false;
    const bool is_less = cc == 2 || cc == 3 || cc == 6 || cc == 7;
    uint32_t when_less = in.c, otherwise = in.b;
    if (is_less)
        std::swap(when_less, otherwise);
    const vir::Insn &d = f->insns[otherwise], &negated = f->insns[when_less];
    int64_t k = 0;
    if (d.op != vir::Op::Sub)
        return false;
    *x = d.a, *y = d.b;
    if (test.a == otherwise)
        return cc < 6 && vir::alias::signed_constant(f, test.b, &k) &&
               (!k || (k == -1 && cc == 4 /* sgt */)) &&
               ((negated.op == vir::Op::Neg && negated.a == otherwise) ||
                (negated.op == vir::Op::Sub && negated.b == otherwise &&
                 vir::alias::signed_constant(f, negated.a, &k) && !k));
    return test.a == *x && test.b == *y && negated.op == vir::Op::Sub &&
           negated.a == *y && negated.b == *x;
}

/* v is an element of 1 or 2 bytes that the loop reads */
bool is_narrow_read(const State *state, uint32_t v)
{
    const vir::Insn &in = state->insn(v);

    return in.op == vir::Op::Load && defined_in_loop(state, v) &&
           vir::insn_width_log2(in.flags) < 2 &&
           !(in.flags & vir::VirInsnFlagVol) && in.type == vir::Type::I32;
}

bool is_byte_read(const State *state, uint32_t v)
{
    const vir::Insn &in = state->insn(v);

    return in.op == vir::Op::Load && defined_in_loop(state, v) &&
           !vir::insn_width_log2(in.flags) &&
           !(in.flags & (vir::VirInsnFlagMs | vir::VirInsnFlagVol));
}

/* v is the product of two elements of 1 byte, or of 2 where no pmaddwd makes the 32-bit lanes of `words` better */
bool narrow_product_match(const State *state, uint32_t v, uint32_t *x,
                          uint32_t *y)
{
    const vir::Insn &in = state->insn(v);

    if (in.op != vir::Op::Mul || in.type != vir::Type::I32 ||
        !is_narrow_read(state, in.a) || !is_narrow_read(state, in.b))
        return false;
    const uint32_t width = vir::insn_width_log2(state->insn(in.a).flags);
    *x = in.a, *y = in.b;
    return width == vir::insn_width_log2(state->insn(in.b).flags) &&
           (!width || !state->ctx->x86_operator_code);
}

/* nx is p and an element of 1 or 2 bytes, p and a product of two, or p and how far two bytes are apart */
bool narrow_sum_match(const State *state, uint32_t p, uint32_t nx,
                      Reduction *reduction)
{
    const vir::Function *f = state->f;
    const vir::Insn &in = f->insns[nx];

    if (nx >= state->value_count || in.op != vir::Op::Add ||
        (in.a != p && in.b != p) || in.a == in.b)
        return false;
    uint32_t x = in.a, y = 0;
    if (x == p)
        x = in.b;
    if (f->insns[x].op == vir::Op::Ext &&
        vir::insn_width_log2(f->insns[x].flags) == 2)
        x = f->insns[x].a;
    /* (psadbw's sums, of bytes, are of 64 bits; the others of 32) */
    if (in.type == vir::Type::I64 &&
        (!state->ctx->x86_operator_code ||
         (is_narrow_read(state, x) && !is_byte_read(state, x))))
        return false;
    const bool is_product =
        in.type == vir::Type::I32 && narrow_product_match(state, x, &x, &y);
    if (!is_product && !is_byte_read(state, x) && !is_narrow_read(state, x) &&
        !(byte_distance_match(state, x, &x, &y) && is_byte_read(state, x) &&
          is_byte_read(state, y)))
        return false;
    *reduction = Reduction{.parameter = p,
                           .update = nx,
                           .operand = x,
                           .join = Join::NarrowSum,
                           .other = y,
                           .is_product = is_product};
    return true;
}

/* the loop, which stores nothing and reads nothing wider that varies, only adds up elements of 1 or 2
   bytes, or products of them, all as wide */
bool narrow_sums_match(State *state)
{
    const vir::Function *f = state->f;
    const vir::Block &h = f->blocks[state->header];
    bool found = false, wide_sum = false;

    state->byte_sums = true;
    for (uint32_t p = h.first; p < h.first + h.parameter_count; p++) {
        const uint32_t nx = incoming(state, p, state->latch);
        Reduction reduction = {};
        int64_t k = 0;
        bool nsw = false;

        if (step_chain_find(state, p, nx, &k, &nsw))
            continue;
        if (!narrow_sum_match(state, p, nx, &reduction))
            return false;
        uint32_t width = 0;
        if (!reduction.other || reduction.is_product) {
            width = vir::insn_width_log2(f->insns[reduction.operand].flags);
            state->byte_sums = state->byte_sums && !reduction.is_product &&
                               is_byte_read(state, reduction.operand);
        }
        if (found && width != state->lg)
            return false;
        state->lg = width;
        wide_sum = wide_sum || f->insns[nx].type == vir::Type::I64;
        found = true;
    }
    state->none = 0;
    return found && (state->byte_sums || !wide_sum);
}

/* nothing reads more of p, a value the loop carries, than its low 16 bits.  (What is read of the values
   made from it, in a few sweeps over the function: the sum goes through a parameter or two.) */
bool low_half_read(const State *state, uint32_t p)
{
    vir::Function *f = state->f;
    std::array<uint32_t, 12> made = {p};
    uint32_t count = 1;
    const auto is_made = [&](uint32_t v) {
        return std::ranges::contains(made.begin(), made.begin() + count, v);
    };
    const auto make = [&](uint32_t v) {
        if (is_made(v))
            return true;
        if (count == made.size())
            return false;
        made[count++] = v;
        return true;
    };

    for (uint32_t before = 0; before != count;) {
        before = count;
        for (uint32_t i = f->constant_count; i < state->value_count; i++) {
            vir::Insn &in = f->insns[i];
            bool reads = false;
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (const uint32_t *v = vir::operand_iterator_next(&it))
                reads = reads || is_made(*v);
            if (!reads)
                continue;
            switch (in.op) {
            case vir::Op::Add:
            case vir::Op::Sub:
            case vir::Op::Mul:
            case vir::Op::Neg:
            case vir::Op::Trunc:
                if (!make(i))
                    return false;
                break;
            case vir::Op::Ext:
                if (vir::insn_width_log2(in.flags) >= 2 && !make(i))
                    return false;
                break;
            case vir::Op::Store:
                if (is_made(in.a) || vir::insn_width_log2(in.flags) >= 2)
                    return false;
                break;
            case vir::Op::Ret:
                if (!(in.flags & 3))
                    return false;
                break;
            case vir::Op::Br:
                for (uint32_t k = 0; k < f->blocks[in.a].parameter_count; k++)
                    if (is_made(f->extra[in.c + k]) &&
                        !make(f->blocks[in.a].first + k))
                        return false;
                break;
            default:
                return false;
            }
        }
    }
    return true;
}

/* the loop, which stores nothing, adds up values made of elements of 1 or 2 bytes, all as wide, and of
   the sums no more than 16 bits are read: lanes of 16 bits do */
bool half_sums_match(State *state)
{
    const vir::Function *f = state->f;
    const vir::Block &h = f->blocks[state->header];
    uint32_t width = 2;
    bool found = false;

    for (uint32_t i = 0; i < state->loop_block_count; i++) {
        const BodyRange r = block_body(f, state->loop_blocks[i]);

        for (uint32_t q = r.first; q < r.end; q++) {
            if (f->insns[q].op != vir::Op::Load)
                continue;
            const uint32_t w = vir::insn_width_log2(f->insns[q].flags);
            uint32_t budget = 64;
            if (!value_varies(state, f->insns[q].a, &budget))
                continue;
            if (w > 1 || (width != 2 && w != width))
                return false;
            width = w;
        }
    }
    if (width == 2)
        return false;
    for (uint32_t p = h.first; p < h.first + h.parameter_count; p++) {
        int64_t k = 0;
        bool nsw = false;

        if (step_chain_find(state, p, incoming(state, p, state->latch), &k,
                            &nsw))
            continue;
        if (f->insns[p].type != vir::Type::I32 || !low_half_read(state, p))
            return false;
        found = true;
    }
    if (found)
        state->lg = width;
    return found;
}

/* the lanes: the width of the loop's first store (of its first load when it stores nothing; one
   that reads the same address each time, as of a bound that is a member, says nothing) */
bool lanes_choose(State *state)
{
    const vir::Function *f = state->f;
    bool reads_words = false;

    bool found = false;
    state->lg = 2;
    for (int st = 1; st >= 0 && !found; st--) {
        vir::Op op = vir::Op::Load;
        if (st)
            op = vir::Op::Store;
        for (uint32_t i = 0; i < state->loop_block_count && !found; i++) {
            BodyRange r = block_body(f, state->loop_blocks[i]);

            for (uint32_t q = r.first; q < r.end && !found; q++) {
                const uint32_t w = vir::insn_width_log2(f->insns[q].flags);
                uint32_t budget = 64;
                reads_words =
                    reads_words || (f->insns[q].op == vir::Op::Load && w == 1);
                if (f->insns[q].op != op ||
                    (!st &&
                     (w < 2 || !value_varies(state, f->insns[q].a, &budget))))
                    continue;
                state->lg = w;
                found = true;
            }
        }
    }
    if (state->words) {
        if (!(found ? state->lg == 1 : reads_words))
            return false;
        state->lg = 1, state->esz = 2, state->vf = 4;
        state->halves = state->narrow_sums = state->half_sums = false;
        state->ity = vir::Type::I32, state->fty = vir::Type::F32;
        return true;
    }
    if (state->narrow_stores) { /* (the lanes are of what it loads) */
        if (!found || state->lg != 1)
            return false;
        found = false;
        state->lg = 2;
    }
    state->narrow_sums = !found && !state->narrow_stores && !state->rest &&
                         narrow_sums_match(state);
    if (!found && !state->narrow_sums)
        state->lg = 2;
    state->half_sums = !found && !state->narrow_stores && !state->rest &&
                       !state->narrow_sums && half_sums_match(state);
    state->halves = state->lg < 2;
    state->esz = 1u << state->lg, state->vf = 16 / state->esz;
    if (state->lg < 2) /* (bytes and 16-bit lanes are done 128 bits a time) */
        state->vector_bytes = 16;
    else
        state->vf = state->vector_bytes / state->esz;
    if (state->rest && !state->lg)
        state->vf = 4;
    else if (state->narrow_sums && state->byte_sums &&
             state->ctx->x86_operator_code)
        state->vf = 16;
    else if (state->halves)
        state->vf = 8;
    state->ity = vir::Type::I32;
    if (state->lg == 3)
        state->ity = vir::Type::I64;
    switch (state->lg) {
    case 3:
        state->fty = vir::Type::F64;
        break;
    case 2:
        state->fty = vir::Type::F32;
        break;
    default:
        state->fty = vir::Type::Void;
        break;
    }
    return true;
}

/* the uses of v by the loop's instructions */
uint32_t uses_in_loop(const State *state, uint32_t v)
{
    vir::Function *f = state->f;
    uint32_t uses = 0;

    for (uint32_t i = 0; i < state->loop_block_count; i++) {
        const vir::Block &block = f->blocks[state->loop_blocks[i]];
        for (uint32_t q = block.first; q < block.first + block.insn_count;
             q++) {
            vir::Insn in = f->insns[q];

            if (in.op == vir::Op::Bparam)
                continue;
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (const uint32_t *word = vir::operand_iterator_next(&it))
                uses += *word == v;
        }
    }
    return uses;
}

/* nx is the smaller or the larger of p and another value, and nothing else reads p or the
   comparison */
bool extremum_reduction_match(const State *state, uint32_t p, uint32_t nx,
                              Reduction *reduction)
{
    const vir::Function *f = state->f;
    const vir::Insn &in = f->insns[nx];

    if (in.op != vir::Op::Select || in.type != state->ity || state->halves ||
        !compares_lanes(state))
        return false;
    const vir::Insn &test = f->insns[in.a];
    const uint32_t cc = test.flags & 15;
    if (test.op != vir::Op::Icmp || cc < 2 || test.a == test.b)
        return false;
    bool is_maximum = cc == 4 || cc == 5 || cc == 8 || cc == 9;
    if (in.b == test.b && in.c == test.a)
        is_maximum = !is_maximum;
    else if (in.b != test.a || in.c != test.b)
        return false;
    uint32_t x = test.a;
    if (x == p)
        x = test.b;
    else if (test.b != p)
        return false;
    if (uses_in_loop(state, p) != 2 || uses_in_loop(state, in.a) != 1)
        return false;
    uint32_t picks = 2; /* slt */
    if (is_maximum)
        picks = 4; /* sgt */
    if (cc >= 6)
        picks += 4; /* ult, ugt */
    *reduction = Reduction{.parameter = p,
                           .update = nx,
                           .operand = x,
                           .join = Join::Extremum,
                           .picks = picks};
    return true;
}

/* the operation whose terms go in any order and to any lane: a sum's are Add and Sub */
vir::Op joining_operation(vir::Op op)
{
    if (op == vir::Op::Sub)
        return vir::Op::Add;
    if (op == vir::Op::Add || op == vir::Op::And || op == vir::Op::Or ||
        op == vir::Op::Xor)
        return op;
    return vir::Op::Nop;
}

/* nx is p and two to four values on integer lanes, joined by one operation */
bool terms_match(const State *state, uint32_t p, uint32_t nx,
                 Reduction *reduction)
{
    const vir::Function *f = state->f;
    const vir::Op operation = joining_operation(f->insns[nx].op);
    std::array<Term, 4> found = {}; /* the last first */
    uint32_t count = 0;

    if (operation == vir::Op::Nop || f->insns[nx].type != state->ity)
        return false;
    for (uint32_t v = nx; v != p;) {
        if (count == found.size() || v >= state->value_count ||
            !defined_in_loop(state, v))
            return false;
        const vir::Insn &in = f->insns[v];
        if (joining_operation(in.op) != operation)
            return false;
        uint32_t before = in.a, operand = in.b, budget = 64;
        if (!update_depends_on_parameter(state, before, p, &budget)) {
            if (in.op == vir::Op::Sub)
                return false;
            std::swap(before, operand);
        }
        found[count++] = {.update = v, .operand = operand};
        v = before;
    }
    *reduction = Reduction{.parameter = p,
                           .update = nx,
                           .operand = found[0].operand,
                           .term_count = count - 1};
    for (uint32_t i = 1; i < count; i++)
        reduction->terms[count - 1 - i] = found[i];
    if (operation != vir::Op::Add)
        reduction->join = Join::Bits, reduction->bits = operation;
    return true;
}

/* nx is p and a value on integer lanes added, or their bits joined */
bool integer_reduction_match(const State *state, uint32_t p, uint32_t nx,
                             Reduction *reduction)
{
    const vir::Function *f = state->f;
    const vir::Insn &in = f->insns[nx];

    if (state->narrow_sums)
        return narrow_sum_match(state, p, nx, reduction);
    if (extremum_reduction_match(state, p, nx, reduction))
        return true;
    const bool adds = in.op == vir::Op::Add || in.op == vir::Op::Sub,
               joins = in.op == vir::Op::And || in.op == vir::Op::Or ||
                       in.op == vir::Op::Xor;
    if (!adds && !joins)
        return false;
    if (in.a != p && (in.b != p || in.op == vir::Op::Sub))
        return terms_match(state, p, nx, reduction);
    uint32_t x = in.a;
    if (x == p)
        x = in.b;
    *reduction = Reduction{.parameter = p, .update = nx, .operand = x};
    if (joins)
        reduction->join = Join::Bits, reduction->bits = in.op;
    if (in.type == state->ity)
        return true;
    if (!adds || in.type != vir::Type::I64 || state->ity != vir::Type::I32 ||
        state->halves)
        return false;
    /* (a lane widened by an ext or by its load) */
    const vir::Insn &wide = f->insns[x];
    if ((wide.op != vir::Op::Ext && wide.op != vir::Op::Load) ||
        vir::insn_width_log2(wide.flags) != 2)
        return false;
    reduction->join = Join::WideSum;
    reduction->is_signed = (wide.flags & vir::VirInsnFlagMs) != 0;
    return true;
}

/* H's parameter p: an induction, a sum, an ordered reduction or a carried value */
bool header_parameter_classify(State *state, uint32_t p)
{
    const vir::Function *f = state->f;
    uint32_t init = incoming(state, p, state->predecessor),
             nx = incoming(state, p, state->latch), budget = 256;
    vir::Type ty = f->insns[p].type;
    Info r = {.kind = Kind::None};
    int64_t k = 0;
    bool kb = false;

    if (init >= state->value_count || nx >= state->value_count ||
        state->block_of[nx] == vir::BLOCK_NONE ||
        !state->in_loop[state->block_of[nx]])
        return vectorize_reject(state,
                                "a value carried around the loop that is "
                                "neither an induction nor a sum");
    if (state->block_of[init] != vir::BLOCK_NONE &&
        state->in_loop[state->block_of[init]])
        return vectorize_reject(state, "an initial value from inside the loop");
    vir::Insn insn = f->insns[nx];
    bool float_sum = ty == state->fty &&
                     (((insn.op == vir::Op::Fadd || insn.op == vir::Op::Fmul) &&
                       (insn.a == p || insn.b == p)) ||
                      ((insn.op == vir::Op::Fsub || insn.op == vir::Op::Fdiv) &&
                       insn.a == p));
    Reduction integer = {};
    if (step_chain_find(state, p, nx, &k, &kb)) {
        r.kind = Kind::Lin;
    } else if (float_sum || integer_reduction_match(state, p, nx, &integer)) {
        if (state->reduction_count == 8)
            return vectorize_reject(state, "too many sums");
        if (float_sum) {
            uint32_t operand = insn.a;
            if (insn.a == p)
                operand = insn.b;
            integer =
                Reduction{.parameter = p, .update = nx, .operand = operand};
        }
        state->reductions[state->reduction_count++] = integer;
        r.kind = Kind::Red;
    } else if ((ty == state->fty ||
                (ty == state->ity && insn.op == vir::Op::Select)) &&
               state->nfold < 8 &&
               update_depends_on_parameter(state, nx, p, &budget) &&
               (insn.op == vir::Op::Select || insn.op == vir::Op::Fadd ||
                insn.op == vir::Op::Fsub || insn.op == vir::Op::Fmul ||
                insn.op == vir::Op::Fdiv || insn.op == vir::Op::Fma)) {
        state->fold[state->nfold].p = p;
        state->fold[state->nfold++].next = nx;
        r.kind = Kind::Fold;
    } else if ((ty == state->fty || ty == state->ity) && state->ncarry < 8 &&
               (insn.op == vir::Op::Load || insn.op == vir::Op::Fmul ||
                insn.op == vir::Op::Fadd || insn.op == vir::Op::Fsub ||
                insn.op == vir::Op::Bparam)) {
        state->carry[state->ncarry++] = {.p = p, .next = nx};
        r.kind = Kind::Carry;
    } else if (ty == vir::Type::F32 || ty == vir::Type::F64) {
        return vectorize_reject(state,
                                "a float carried around the loop (a "
                                "reduction or a recurrence: order matters)");
    } else {
        return vectorize_reject(state,
                                "a value carried around the loop that is "
                                "neither an induction nor a sum");
    }
    if (r.kind == Kind::Lin) {
        Info *ii = info_get(state, init),
             kk = {.kind = Kind::Inv, .is_exact = 1, .step = k};
        bool rep = info_combine(&r, ii, &kk, 1);

        if (state->nind == 32)
            return vectorize_reject(state, "too many inductions");
        r.is_exact = rep && ii->is_exact && (ty != vir::Type::I32 || kb);
        if (!r.is_exact && rep && ii->is_exact && k == 1 &&
            loop_test_is_unsigned_less(state, p) &&
            (!info_is_constant(ii) || ii->constant >= 0))
            r.is_exact = r.is_unsigned =
                1; /* (below an unsigned bound, stepping 1: it cannot wrap) */
        if (!r.is_exact && ty != vir::Type::I32)
            return vectorize_reject(state,
                                    "an induction without a linear form");
        state->indk[state->nind] = k;
        state->ind[state->nind++] = p;
    }
    *info_touch(state, p) = r;
    return true;
}

/* the exit test: the loop goes on while u cc n; what the span needs of it */
struct ExitTest {
    uint32_t u, n, cc;
    bool counts_to_zero, incl;
    int64_t c, ac;
    Info *ui;
};

bool exit_test_read(State *state, ExitTest *test)
{
    const vir::Function *f = state->f;
    uint32_t t = vir::block_terminator(f, state->test_block),
             cond = f->insns[t].a;
    Info zero{}; /* (the 0 of a count to zero is newer than the records) */

    /* A loop tested at its end holds the test one time fewer than the body runs, so the
       span below leaves the scalar loop the iteration it always does */
    test->counts_to_zero = state->bottom_tested && cond < state->value_count &&
                           f->insns[cond].op != vir::Op::Icmp;
    if (test->counts_to_zero) {
        test->u = cond, test->n = 0, test->cc = 1;
    } else if (cond >= state->value_count ||
               f->insns[cond].op != vir::Op::Icmp ||
               state->block_of[cond] != state->test_block) {
        return vectorize_reject(
            state, "an exit test that is not a comparison in the header");
    } else {
        test->u = f->insns[cond].a, test->n = f->insns[cond].b,
        test->cc = f->insns[cond].flags & 15;
    }
    static constexpr std::array<uint8_t, 10> swapped = {0, 1, 4, 5, 2,
                                                        3, 8, 9, 6, 7};

    if (f->insns[t].b == state->exit)
        test->cc = inverse_condition
            [test->cc]; /* (the loop goes on when the test fails) */
    if (info_get(state, test->u)->kind == Kind::Inv) {
        if (test->counts_to_zero)
            return vectorize_reject(
                state, "an exit test that is not linear against invariant");
        std::swap(test->u, test->n);
        test->cc = swapped[test->cc];
    }
    test->ui = info_get(state, test->u);
    const Info *ni = nullptr;
    zero = Info{.kind = Kind::Inv, .is_exact = 1};
    if (test->counts_to_zero) {
        ni = &zero;
        /* stepping down by 1 until 0: it cannot wrap, and its value is unsigned */
        if (test->ui->kind == Kind::Lin && test->ui->step == -1)
            test->ui->is_exact = test->ui->is_unsigned = 1;
    } else {
        ni = info_get(state, test->n);
    }
    vir::Type ut = f->insns[test->u].type;
    if (test->ui->kind != Kind::Lin || !test->ui->is_exact ||
        ni->kind != Kind::Inv ||
        (ut != vir::Type::I32 && ut != vir::Type::I64 && ut != vir::Type::Ptr))
        return vectorize_reject(
            state, "an exit test that is not linear against invariant");
    int64_t c = test->ui->step, ac = c;
    uint32_t cc = test->cc;
    if (c ==
        0) /* (i - j for two inductions of one step: power_of_two holds for 0) */
        return vectorize_reject(state, "an exit test of step zero");
    if (c == INT64_MIN) /* (no magnitude to take) */
        return vectorize_reject(state, "a step too large");
    if (c < 0)
        ac = -c;
    bool power_of_two = std::has_single_bit(static_cast<uint64_t>(ac));
    if (c > 0 && (cc == 2 || cc == 3) && !test->ui->is_unsigned)
        test->incl = cc == 3;
    else if (c < 0 && (cc == 4 || cc == 5) && !test->ui->is_unsigned)
        test->incl = cc == 5;
    else if (c > 0 && cc == 6 &&
             (test->ui->is_unsigned || ut != vir::Type::I32))
        test->incl = false;
    else if (c < 0 && cc == 8 && ut != vir::Type::I32)
        test->incl = false;
    else if (cc == 1 && power_of_two &&
             (c > 0 || !test->ui->is_unsigned || test->counts_to_zero))
        test->incl =
            false; /* != : the span must also be a multiple of the step */
    else
        return vectorize_reject(state,
                                "an exit test that is not <, <=, >, >=, != "
                                "in the direction of the step");
    if (ut == vir::Type::Ptr && cc >= 2 && cc <= 5)
        return vectorize_reject(state,
                                "an exit test that is not <, <=, >, >=, != "
                                "in the direction of the step");
    if (ac > (1 << 20))
        return vectorize_reject(state, "a step too large");
    test->c = c, test->ac = ac;
    return true;
}

/* a condition anded onto *more (0: none yet) */
void condition_and(State *state, uint32_t b, uint32_t *more, uint32_t m)
{
    if (*more) {
        *more =
            insn_append(state, b, vir::Op::And, vir::Type::I32, 0, *more, m, 0);
    } else {
        *more = m;
    }
}

/* A count that is known here: no more rounds of the vector a trip than there are, and
   narrower registers where not even one of the wide is full */
bool rounds_fit(State *state, const ExitTest &test, uint32_t from, uint32_t to)
{
    int64_t first = 0, last = 0;

    if (!vir::alias::signed_constant(state->f, from, &first) ||
        !vir::alias::signed_constant(state->f, to, &last))
        return true;
    uint64_t span = static_cast<uint64_t>(last) - static_cast<uint64_t>(first);
    if (test.c < 0)
        span = 0 - span;
    const uint64_t rounds = (span + test.incl) / static_cast<uint64_t>(test.ac);
    while (state->unroll > 1 && rounds < state->chunk) {
        state->unroll /= 2;
        state->chunk /= 2;
    }
    if (rounds >= state->chunk || state->vector_bytes == 16)
        return true;
    wide_refuse(state);
    return false;
}

/* VPRE: the span, and the test that enters the vector loop; d gets the span */
bool preheader_build(State *state, const ExitTest &test, uint32_t *d,
                     NewTerminator *terminator)
{
    const vir::Function *f = state->f;
    uint32_t pre = state->preheader_block,
             u0 = scalar_make(state, test.u, Mode::Entry), n0 = 0, more = 0,
             guard = 0;

    if (test.counts_to_zero) {
        n0 = constant_integer(state, pre, f->insns[test.u].type, 0);
    } else {
        n0 = scalar_make(state, test.n, Mode::Entry);
    }
    if (!u0 || !n0)
        return false;
    if (!rounds_fit(state, test, u0, n0))
        return false;
    vir::Type ut = f->insns[test.u].type;
    bool ptr = ut == vir::Type::Ptr;

    if (ut == vir::Type::I32) {
        uint32_t fl = 2;
        if (!test.ui->is_unsigned)
            fl |= vir::VirInsnFlagMs;
        u0 =
            insn_append(state, pre, vir::Op::Ext, vir::Type::I64, fl, u0, 0, 0);
        n0 =
            insn_append(state, pre, vir::Op::Ext, vir::Type::I64, fl, n0, 0, 0);
    } else if (
        test.cc ==
        6) { /* (64 bits, unsigned: the span is the difference only when it is not negative) */
        more = insn_append(state, pre, vir::Op::Icmp, vir::Type::I32, 7, u0, n0,
                           0);
    } else if (test.cc == 8) {
        more = insn_append(state, pre, vir::Op::Icmp, vir::Type::I32, 7, n0, u0,
                           0);
    } else if (test.cc >= 2 && test.cc <= 5) {
        /* (64 bits, signed: n - u can wrap to a span the loop never runs, as from
           INT64_MAX - 7 to INT64_MIN + 8; it goes on at all only while u cc n) */
        more = insn_append(state, pre, vir::Op::Icmp, vir::Type::I32, test.cc,
                           u0, n0, 0);
    }
    for (uint32_t i = 0; i < state->none; i++) { /* a step that is a value: 1 */
        uint32_t o = state->one[i];
        vir::Type ot = addend_type(f->insns[o].type);
        uint32_t m = insn_append(state, pre, vir::Op::Icmp, vir::Type::I32, 0,
                                 o, constant_integer(state, pre, ot, 1), 0);

        condition_and(state, pre, &more, m);
    }
    vir::Op difference = vir::Op::Sub;
    if (ptr)
        difference = vir::Op::Psub;
    if (test.c > 0) {
        *d = insn_append(state, pre, difference, vir::Type::I64, 0, n0, u0, 0);
    } else {
        *d = insn_append(state, pre, difference, vir::Type::I64, 0, u0, n0, 0);
    }
    if (test.cc == 1 && test.ac > 1) {
        uint32_t low = insn_append(
            state, pre, vir::Op::And, vir::Type::I64, 0, *d,
            constant_integer(state, pre, vir::Type::I64, test.ac - 1), 0);
        uint32_t m =
            insn_append(state, pre, vir::Op::Icmp, vir::Type::I32, 0, low,
                        constant_integer(state, pre, vir::Type::I64, 0), 0);

        condition_and(state, pre, &more, m);
    }
    if (test.incl)
        *d = insn_append(state, pre, vir::Op::Add, vir::Type::I64, 0, *d,
                         constant_integer(state, pre, vir::Type::I64, 1), 0);
    guard = insn_append(
        state, pre, vir::Op::Icmp, vir::Type::I32, 5, *d,
        constant_integer(state, pre, vir::Type::I64,
                         static_cast<int64_t>(state->chunk) * test.ac),
        0);
    if (more)
        guard = insn_append(state, pre, vir::Op::And, vir::Type::I32, 0, guard,
                            more, 0);
    if (!*d || !guard)
        return false;
    *terminator = NewTerminator{.op = vir::Op::Brif,
                                .x = guard,
                                .y = state->vector_header_block,
                                .z = state->join_block};
    return true;
}

/* VPH: the iterations done on lanes, nv */
uint32_t vector_count_make(State *state, uint32_t d, int64_t ac)
{
    uint32_t vph = state->vector_header_block, nv = d;

    if (ac != 1) {
        nv = insn_append(state, vph, vir::Op::Add, vir::Type::I64, 0, nv,
                         constant_integer(state, vph, vir::Type::I64, ac - 1),
                         0);
        if (std::has_single_bit(static_cast<uint64_t>(ac))) {
            uint32_t shift = 0;
            for (int64_t v = ac; v > 1; v >>= 1)
                shift++;
            nv = insn_append(
                state, vph, vir::Op::Lshr, vir::Type::I64, 0, nv,
                constant_integer(state, vph, vir::Type::I64, shift), 0);
        } else {
            nv = insn_append(state, vph, vir::Op::Udiv, vir::Type::I64, 0, nv,
                             constant_integer(state, vph, vir::Type::I64, ac),
                             0);
        }
    }
    return insn_append(state, vph, vir::Op::And, vir::Type::I64, 0, nv,
                       constant_integer(state, vph, vir::Type::I64,
                                        -static_cast<int64_t>(state->chunk)),
                       0);
}

/* the vector an integer reduction's accumulators are */
vir::Type reduction_lanes(const State *state, const Reduction &reduction)
{
    if (reduction.join == Join::WideSum)
        return vir::Type::I64x2;
    if (reduction.join != Join::NarrowSum)
        return vector_type(state, state->ity);
    if (state->vf == 16)
        return vir::Type::I64x2;
    return vir::Type::I32x4;
}

/* k in every lane, made in front of the vector loop */
uint32_t constant_lanes(State *state, vir::Type lanes, int64_t k)
{
    const uint32_t vph = state->vector_header_block;

    return insn_append(
        state, vph, vir::Op::Vsplat, lanes, 0,
        constant_integer(state, vph, vir::type_element(lanes), k), 0, 0);
}

/* what an accumulator starts from: what changes nothing, or for the smallest and the largest the
   value in front of the loop */
uint32_t reduction_start(State *state, const Reduction &reduction)
{
    if (reduction.join == Join::Extremum)
        return insn_append(
            state, state->vector_header_block, vir::Op::Vsplat, reduction.lanes,
            0, incoming(state, reduction.parameter, state->predecessor), 0, 0);
    if (reduction.join == Join::Bits && reduction.bits == vir::Op::And)
        return constant_lanes(state, reduction.lanes, -1);
    return constant_lanes(state, reduction.lanes, 0);
}

/* VB's parameters but the addresses' (address_make makes those): operand 0 from VPH, 1 from VB
   (set at the end) */
uint32_t body_parameters_make(State *state, uint32_t nv)
{
    const vir::Function *f = state->f;
    uint32_t vb = state->vector_body_block,
             cnt = parameter_new(state, vb, vir::Type::I64, nv, 0, 0);

    for (uint32_t i = 0; i < state->nind; i++) {
        uint32_t p = state->ind[i];

        state->indb[i] =
            parameter_new(state, vb, f->insns[p].type,
                          incoming(state, p, state->predecessor), 0, 0);
    }
    for (uint32_t i = 0; i < state->reduction_count; i++) {
        uint32_t p = state->reductions[i].parameter;

        if (f->insns[p].type == state->fty) {
            state->reductions[i].accumulator =
                parameter_new(state, vb, state->fty,
                              incoming(state, p, state->predecessor), 0, 0);
            continue;
        }
        Reduction &reduction = state->reductions[i];
        reduction.lanes = reduction_lanes(state, reduction);
        reduction.start = reduction_start(state, reduction);
        reduction.accumulator =
            parameter_new(state, vb, reduction.lanes, reduction.start, 0, 0);
    }
    for (uint32_t i = 0; i < state->nfold; i++) {
        uint32_t p = state->fold[i].p;

        state->fold[i].acc =
            parameter_new(state, vb, f->insns[p].type,
                          incoming(state, p, state->predecessor), 0, 0);
    }
    for (auto &carry : common::vspan(state->carry.data(), state->ncarry)) {
        const uint32_t vph = state->vector_header_block;
        const vir::Insn &in = f->insns[carry.p];
        const vir::Type lanes = vector_type(state, in.type);
        uint32_t first = 0;

        if (in.op == vir::Op::Load) { /* (the first round reads it) */
            const uint32_t address = scalar_make(state, in.a, Mode::T0);
            if (!address)
                return 0;
            first = insn_append(state, vph, vir::Op::Load, in.type, in.flags,
                                address, in.b, 0);
        } else {
            first = incoming(state, carry.p, state->predecessor);
        }
        first = insn_append(state, vph, vir::Op::Vsplat, lanes, 0, first, 0, 0);
        carry.par = parameter_new(state, vb, lanes, first, 0, 0);
    }
    return cnt;
}

/* The operand of an ordered float sum is a load, and the loop stores nothing: each lane is then
 * a scalar load that the add reads from memory (addss x, [mem]), in place of a vector load and an
 * extract and a move per lane.  The sum's rounding order is the scalar loop's either way. */
bool ordered_load_direct(State *state, uint32_t operand)
{
    const vir::Insn &load = state->insn(operand);

    if (load.op != vir::Op::Load || (load.flags & vir::VirInsnFlagVol) ||
        info_get(state, load.a)->step != static_cast<int64_t>(state->esz))
        return false;
    uint32_t stores = 0;

    for (const auto &entry :
         common::vspan(state->accesses.data(), state->access_count))
        stores += entry.store;
    return !stores;
}

/* x and y joined, in block b: two vectors of accumulators, or two scalars */
uint32_t reduction_join(State *state, uint32_t b, const Reduction &reduction,
                        uint32_t x, uint32_t y)
{
    vir::Type ty = state->insn(x).type;
    vir::Op op = vir::Op::Add;

    if (is_wide(ty)) {
        const LaneRequest request = {.op = vir::Op::Select,
                                     .lanes = reduction.lanes,
                                     .bytes = state->vector_bytes,
                                     .detail = reduction.picks};
        vir::WideOperation chosen;
        ty = reduction.lanes;
        if (reduction.join == Join::Extremum &&
            state->ctx->wide_operation(request, &chosen))
            return wide_operation(state, b, request, x, y, 0);
    }

    if (reduction.join == Join::Extremum) {
        if (vir::type_is_vector(ty)) {
            const uint32_t mask =
                lanes_compare(state, b, ty, reduction.picks, x, y);
            return insn_append(state, b, vir::Op::Vbitsel, ty, 0, mask, x, y);
        }
        const uint32_t test = insn_append(
            state, b, vir::Op::Icmp, vir::Type::I32, reduction.picks, x, y, 0);
        return insn_append(state, b, vir::Op::Select, ty, 0, test, x, y);
    }
    if (reduction.join == Join::Bits)
        op = reduction.bits;
    return insn_append(state, b, op, ty, 0, x, y, 0);
}

/* the sums of a pair of i32 lanes of x each, in i64 lanes.  Signed ones are 2^31 more, so that they are
   unsigned; reduction_final takes that away */
uint32_t wide_pairs(State *state, uint32_t x, bool is_signed)
{
    const uint32_t vb = state->vector_body_block;
    constexpr vir::Type wide = vir::Type::I64x2, narrow = vir::Type::I32x4;

    if (is_signed)
        x = insn_append(state, vb, vir::Op::Xor, narrow, 0, x,
                        constant_lanes(state, narrow, INT32_MIN), 0);
    const uint32_t low_half = constant_lanes(state, wide, UINT32_MAX);
    uint32_t odd = 0;
    if (state->vector_bytes > 16)
        odd = insn_append(state, vb, vir::Op::Lshr, wide, 0, x,
                          constant_integer(state, vb, vir::Type::I32, 32), 0);
    else
        odd = insn_append(state, vb, vir::Op::Vrev, narrow, 0, x, 0, 0);
    uint32_t even = insn_append(state, vb, vir::Op::Bitcast, wide, 0, x, 0, 0);
    odd = insn_append(state, vb, vir::Op::Bitcast, wide, 0, odd, 0, 0);
    even = insn_append(state, vb, vir::Op::And, wide, 0, even, low_half, 0);
    odd = insn_append(state, vb, vir::Op::And, wide, 0, odd, low_half, 0);
    return insn_append(state, vb, vir::Op::Add, wide, 0, even, odd, 0);
}

/* the bytes that load v reads in the rounds of a vector; those of 16 rounds are in bytes, and one
   that is the same in each round is spread over them so */
uint32_t byte_lanes(State *state, uint32_t v)
{
    const Info *x = info_get(state, v);
    const uint32_t header = state->vector_header_block;

    if (state->vf != 16 || x->kind != Kind::Inv || x->lanes)
        return vector_make(state, v);
    const uint32_t byte = scalar_make(state, v, Mode::Body);
    if (!byte)
        return 0;
    const uint32_t twice =
        insn_append(state, header, vir::Op::Mul, vir::Type::I32, 0, byte,
                    constant_integer(state, header, vir::Type::I32, 0x101), 0);
    const uint32_t lanes = insn_append(state, header, vir::Op::Vsplat,
                                       vir::Type::I16x8, 0, twice, 0, 0);
    state->infos[v].lanes = lanes;
    return lanes;
}

/* the even and the odd ones of x's eight lanes of 16 bits, in lanes of 32 */
struct HalfPairs {
    uint32_t even, odd;
};
HalfPairs half_pairs(State *state, uint32_t x, bool is_signed)
{
    constexpr vir::Type words = vir::Type::I32x4;
    const uint32_t vb = state->vector_body_block;
    const uint32_t half = constant_integer(state, vb, vir::Type::I32, 16);
    uint32_t even = 0;
    vir::Op shift = vir::Op::Lshr;

    x = insn_append(state, vb, vir::Op::Bitcast, words, 0, x, 0, 0);
    if (is_signed) {
        shift = vir::Op::Ashr;
        even = insn_append(state, vb, vir::Op::Shl, words, 0, x, half, 0);
        even = insn_append(state, vb, shift, words, 0, even, half, 0);
    } else {
        even = insn_append(state, vb, vir::Op::And, words, 0, x,
                           constant_lanes(state, words, 0xffff), 0);
    }
    return HalfPairs{.even = even,
                     .odd =
                         insn_append(state, vb, shift, words, 0, x, half, 0)};
}

/* what a vector of bytes, or of elements of 2, adds to its accumulator */
uint32_t narrow_sum_lanes(State *state, const Reduction &reduction)
{
    const uint32_t vb = state->vector_body_block;
    uint32_t x = byte_lanes(state, reduction.operand), y = 0;

    if (reduction.other && !(y = byte_lanes(state, reduction.other)))
        return 0;
    if (!x)
        return 0;
    if (state->vf == 16) {
        if (!y)
            y = constant_lanes(state, reduction.lanes, 0);
        return insn_append(state, vb, vir::Op::X86, reduction.lanes, 0, x, y,
                           state->ctx->x86_operator_code("psadbw"));
    }
    constexpr vir::Type halves = vir::Type::I16x8, words = vir::Type::I32x4;
    const auto reads_signed = [&](uint32_t v) {
        return (state->insn(v).flags & vir::VirInsnFlagMs) != 0;
    };
    bool is_signed = !reduction.other && reads_signed(reduction.operand);
    if (reduction.is_product) {
        if (state
                ->lg) { /* (a product of 2-byte elements takes a lane of 32 bits) */
            const HalfPairs a = half_pairs(state, x,
                                           reads_signed(reduction.operand)),
                            b = half_pairs(state, y,
                                           reads_signed(reduction.other));
            const uint32_t even = insn_append(state, vb, vir::Op::Mul, words, 0,
                                              a.even, b.even, 0),
                           odd = insn_append(state, vb, vir::Op::Mul, words, 0,
                                             a.odd, b.odd, 0);
            return insn_append(state, vb, vir::Op::Add, words, 0, even, odd, 0);
        }
        /* (bytes in lanes of 16 bits are numbers with a sign, and so is their product but of two
           without one) */
        if (state->ctx->x86_operator_code)
            return insn_append(state, vb, vir::Op::X86, words, 0, x, y,
                               state->ctx->x86_operator_code("pmaddwd"));
        x = insn_append(state, vb, vir::Op::Mul, halves, 0, x, y, 0);
        is_signed =
            reads_signed(reduction.operand) || reads_signed(reduction.other);
    } else if (y) { /* (x - y, turned over where it is below 0) */
        const uint32_t below = insn_append(state, vb, vir::Op::Vicmp, halves,
                                           6 /* ult */, x, y, 0);
        x = insn_append(state, vb, vir::Op::Sub, halves, 0, x, y, 0);
        x = insn_append(state, vb, vir::Op::Xor, halves, 0, x, below, 0);
        x = insn_append(state, vb, vir::Op::Sub, halves, 0, x, below, 0);
    }
    const HalfPairs pairs = half_pairs(state, x, is_signed);
    return insn_append(state, vb, vir::Op::Add, words, 0, pairs.even, pairs.odd,
                       0);
}

/* the accumulators' halves joined until they are 128 bits (vector_bytes is 16 then) */
uint32_t reduction_narrow(State *state, const Reduction &reduction, uint32_t v)
{
    const uint32_t vx = state->vector_exit_block;

    while (state->vector_bytes > 16) {
        vir::Type half = reduction.lanes;
        state->vector_bytes /= 2;
        if (state->vector_bytes > 16)
            half = wide_type(state);
        const uint32_t low = insn_make(state, vx, vir::Op::Vhalf, half, 0, v, 0,
                                       0),
                       high = insn_make(state, vx, vir::Op::Vhalf, half, 0, v,
                                        1, 0);
        v = reduction_join(state, vx, reduction, low, high);
    }
    return v;
}

/* the scalar an integer reduction is: init, its value in front of the vector loop, and what the 128
   bits of accumulators fin hold */
uint32_t reduction_scalar(State *state, const Reduction &reduction,
                          uint32_t init, uint32_t fin)
{
    const uint32_t vx = state->vector_exit_block;
    const vir::Type ty = state->insn(reduction.parameter).type;
    const vir::Type lane = vir::type_element(reduction.lanes);

    if (reduction.join == Join::Bits || reduction.join == Join::Extremum) {
        const uint32_t reversed = insn_append(state, vx, vir::Op::Vrev,
                                              reduction.lanes, 0, fin, 0, 0);

        fin = reduction_join(state, vx, reduction, fin, reversed);
        uint32_t one =
            insn_append(state, vx, vir::Op::Vextract, lane, 0, fin, 0, 0);
        if (vir::type_lane_size(reduction.lanes) == 4) {
            const uint32_t two =
                insn_append(state, vx, vir::Op::Vextract, lane, 0, fin, 1, 0);
            one = reduction_join(state, vx, reduction, one, two);
        }
        if (reduction.join == Join::Extremum) /* (it started from init) */
            return one;
        return reduction_join(state, vx, reduction, init, one);
    }
    if (state
            ->half_sums) { /* (lanes of 32 bits, of which the low halves count) */
        constexpr vir::Type words = vir::Type::I32x4;
        fin = insn_append(state, vx, vir::Op::Bitcast, words, 0, fin, 0, 0);
        const uint32_t high =
            insn_append(state, vx, vir::Op::Lshr, words, 0, fin,
                        constant_integer(state, vx, vir::Type::I32, 16), 0);
        fin = insn_append(state, vx, vir::Op::Add, words, 0, fin, high, 0);
        fin = insn_append(state, vx, vir::Op::Vreduce, ty, 0, fin, 0, 0);
        return insn_append(state, vx, vir::Op::Add, ty, 0, init, fin, 0);
    }
    fin = insn_append(state, vx, vir::Op::Vreduce, lane, 0, fin, 0, 0);
    if (reduction.join == Join::WideSum && reduction.is_signed) {
        const uint32_t extra =
            insn_append(state, vx, vir::Op::Mul, lane, 0, state->nv_count,
                        constant_integer(state, vx, lane, int64_t{1} << 31), 0);
        vir::Op op = vir::Op::Sub;
        if (state->insn(reduction.update).op == vir::Op::Sub)
            op = vir::Op::Add;
        fin = insn_append(state, vx, op, lane, 0, fin, extra, 0);
    }
    if (lane != ty)
        fin = insn_append(state, vx, vir::Op::Trunc, ty, 0, fin, 0, 0);
    return insn_append(state, vx, vir::Op::Add, ty, 0, init, fin, 0);
}

/* the accumulator and the terms in front of the last; 0: one has no lanes */
uint32_t terms_build(State *state, const Reduction &reduction)
{
    uint32_t joined = reduction.accumulator;

    for (const Term &term :
         common::vspan(reduction.terms.data(), reduction.term_count)) {
        const uint32_t x = vector_make(state, term.operand);
        if (!x)
            return 0;
        joined = insn_append(state, state->vector_body_block,
                             state->insn(term.update).op, reduction.lanes, 0,
                             joined, x, 0);
    }
    return joined;
}

/* the scalar an integer reduction is behind the vector loop (in VX), init in front of it */
uint32_t reduction_final(State *state, const Reduction &reduction,
                         uint32_t init)
{
    const uint32_t vx = state->vector_exit_block;
    uint32_t fin = reduction.accumulator_next;

    for (uint32_t next : reduction.more_next)
        if (next)
            fin = reduction_join(state, vx, reduction, fin, next);
    const uint32_t vector_bytes = state->vector_bytes;
    fin = reduction_narrow(state, reduction, fin);
    fin = reduction_scalar(state, reduction, init, fin);
    state->vector_bytes = vector_bytes;
    return fin;
}

/* a reduction's update on lanes: a float's lanes consumed in order, an integer's joined */
bool reduction_update_build(State *state, uint32_t q, const vir::Insn &in)
{
    uint32_t vb = state->vector_body_block, x = 0;

    for (uint32_t k = 0; k < state->reduction_count; k++) {
        Reduction *reduction = &state->reductions[k];

        if (reduction->update != q)
            continue;
        bool real = state->insn(reduction->parameter).type == state->fty;
        bool direct = real && ordered_load_direct(state, reduction->operand);

        /* a comparison counted: its mask is -1 where the scalar loop adds 1 */
        bool counted = info_get(state, reduction->operand)->kind == Kind::Mask;

        if (reduction->join == Join::NarrowSum)
            x = narrow_sum_lanes(state, *reduction);
        else if (reduction->join == Join::WideSum)
            x = lanes_narrow(state, reduction->operand);
        else if (counted)
            x = mask_make(state, reduction->operand);
        else if (!direct)
            x = vector_make(state, reduction->operand);
        if (!direct && !x)
            return false;
        if (real) {
            /* Preserve the scalar recurrence, including rounding at every step. */
            uint32_t acc = reduction->accumulator;
            bool left = in.a == reduction->parameter;

            for (uint32_t lane = 0; lane < state->vf; lane++) {
                uint32_t val = 0;
                if (direct) {
                    const vir::Insn &load = state->insn(reduction->operand);
                    bool rev = false;
                    uint32_t address =
                        address_make(state, reduction->operand, &rev);

                    if (!address)
                        return false;
                    if (lane)
                        address = address_advance(
                            state, vb, vb, load.a, address,
                            constant_integer(state, vb, vir::Type::I64,
                                             static_cast<int64_t>(lane) *
                                                 state->esz));
                    val = insn_append(state, vb, vir::Op::Load, load.type,
                                      load.flags, address, load.b, 0);
                } else {
                    val = insn_append(state, vb, vir::Op::Vextract, state->fty,
                                      0, x, lane, 0);
                }
                if (left) {
                    acc = insn_append(state, vb, in.op, state->fty, in.flags,
                                      acc, val, 0);
                } else {
                    acc = insn_append(state, vb, in.op, state->fty, in.flags,
                                      val, acc, 0);
                }
            }
            reduction->accumulator_next = acc;
        } else if (reduction->join == Join::Bits ||
                   reduction->join == Join::Extremum) {
            const uint32_t before = terms_build(state, *reduction);
            if (!before)
                return false;
            reduction->accumulator_next =
                reduction_join(state, vb, *reduction, x, before);
        } else {
            vir::Op op = in.op;

            if (reduction->join == Join::WideSum)
                x = wide_pairs(state, x, reduction->is_signed);

            if (counted && op == vir::Op::Add)
                op = vir::Op::Sub;
            else if (counted)
                op = vir::Op::Add;
            const uint32_t before = terms_build(state, *reduction);
            if (!before)
                return false;
            reduction->accumulator_next =
                insn_append(state, vb, op, reduction->lanes, 0, before, x, 0);
        }
    }
    return true;
}

/* lanes of 16 bits that hold a byte each, as signed ones: (x ^ 0x80) - 0x80 */
uint32_t lanes_sign_extend(State *state, uint32_t x)
{
    constexpr vir::Type halves = vir::Type::I16x8;
    const uint32_t vb = state->vector_body_block,
                   sign = constant_lanes(state, halves, 0x80);

    x = insn_append(state, vb, vir::Op::Xor, halves, 0, x, sign, 0);
    return insn_append(state, vb, vir::Op::Sub, halves, 0, x, sign, 0);
}

/* load q on lanes, where the scalar loop has it */
bool load_build(State *state, uint32_t q, const vir::Insn &in)
{
    uint32_t vb = state->vector_body_block, a = 0, x = 0;
    bool rev = false;

    if (state->infos[q].kind == Kind::W32) {
        if (!(a = address_make(state, q, &rev)))
            return false;
        x = insn_append(state, vb, vir::Op::Load, vir::Type::I32x4,
                        in.flags & ~static_cast<uint32_t>(vir::VirInsnFlagMs),
                        a, in.b, 0);
        if (rev)
            x = insn_append(state, vb, vir::Op::Vrev, vir::Type::I32x4, 0, x, 0,
                            0);
        state->infos[q].lanes = x;
        return x != 0;
    }
    if (state->infos[q].kind != Kind::Vec)
        return true;
    if (state->words) {
        state->infos[q].lanes = words_load(state, q, in);
        return state->infos[q].lanes != 0;
    }
    if (info_get(state, in.a)->kind == Kind::Scalar) {
        std::array<uint32_t, 8> val = {};
        for (uint32_t lane = 0; lane < state->vf; lane++) {
            uint32_t budget = 256;
            if (!(a = lane_expression_rebuild(state, in.a, lane, &budget)))
                return false;
            val[lane] = insn_append(state, vb, vir::Op::Load, in.type, in.flags,
                                    a, in.b, 0);
        }
        x = lanes_join(state, val.data(), in.type);
        state->infos[q].lanes = x;
        return x != 0;
    }
    if ((x = carry_lanes(state, q, vector_type(state, in.type))) ||
        state->why) {
        state->infos[q].lanes = x;
        return x != 0;
    }
    if (const Record *record = record_of(state, q))
        return record_load(state, *record);
    if (!(a = address_make(state, q, &rev)))
        return false;
    int64_t stride = info_get(state, in.a)->step;
    if (stride != static_cast<int64_t>(state->esz) &&
        stride != -static_cast<int64_t>(state->esz))
        x = lanes_gather(state, in, a, stride);
    else if (state->narrow_sums && state->vf == 16)
        x = insn_append(state, vb, vir::Op::Load, vir::Type::I64x2,
                        BYTES_ACCESS, a, 0, 0);
    else if (state->lg == 0) {
        x = insn_append(state, vb, vir::Op::Vwiden, vir::Type::I16x8, 0,
                        bytes_load(state, a), 0, 0);
        if (in.flags & vir::VirInsnFlagMs)
            x = lanes_sign_extend(state, x);
    } else
        x = insn_append(state, vb, vir::Op::Load, vector_type(state, in.type),
                        in.flags & ~static_cast<uint32_t>(vir::VirInsnFlagMs),
                        a, in.b, 0);
    if (rev && !state->halves)
        x = insn_append(state, vb, vir::Op::Vrev, vector_type(state, in.type),
                        0, x, 0, 0);
    state->infos[q].lanes = x;
    return x != 0;
}

/* what is stored for v: x for the byte min(x, 255), as vnarrow clamps a lane that is no more than
   32767, else v */
uint32_t clamped_by_narrowing(const State *state, uint32_t v)
{
    Extremum extremum;

    if (state->lg || !extremum_match(state, v, 8, &extremum) ||
        extremum.is_maximum)
        return v;
    int64_t k = 0;
    if (vir::alias::signed_constant(state->f, extremum.a, &k))
        std::swap(extremum.a, extremum.b);
    if (vir::alias::signed_constant(state->f, extremum.b, &k) && k == 0xff &&
        lane_maximum(state, extremum.a) <= 0x7fff)
        return extremum.a;
    return v;
}

/* store q of lanes */
bool store_build(State *state, uint32_t q, const vir::Insn &in)
{
    uint32_t vb = state->vector_body_block, a = 0, x = 0;
    bool rev = false;

    if (state->words)
        return (a = address_make(state, q, &rev)) &&
               words_store(state, in.b, a, rev);
    if (const Record *record = record_of(state, q))
        return record->made_at != q || record_store(state, *record);
    const uint32_t stored = clamped_by_narrowing(state, in.b);
    if (!(x = vector_make(state, stored)) ||
        !(a = address_make(state, q, &rev)))
        return false;
    if (rev && !state->halves)
        x = insn_append(state, vb, vir::Op::Vrev,
                        vector_type(state, state->insn(in.b).type), 0, x, 0, 0);
    int64_t stride = info_get(state, in.a)->step;
    if (stride != static_cast<int64_t>(state->esz) &&
        stride != -static_cast<int64_t>(state->esz)) {
        for (uint32_t lane = 0; lane < state->vf; lane++) {
            uint32_t addr = a;
            if (lane)
                addr = address_advance(
                    state, vb, vb, in.a, a,
                    constant_integer(state, vb, vir::Type::I64, lane * stride));
            uint32_t val = insn_append(state, vb, vir::Op::Vextract,
                                       state->insn(in.b).type, 0, x, lane, 0);
            insn_append(state, vb, vir::Op::Store, vir::Type::Void, in.flags,
                        addr, val, in.c);
        }
    } else if (state->lg == 0) {
        /* (a lane keeps its low byte: vnarrow clamps, so no other may be there) */
        if (stored == in.b && lane_maximum(state, in.b) > 0xff)
            x = insn_append(state, vb, vir::Op::And, vir::Type::I16x8, 0, x,
                            byte_mask(state), 0);
        x = insn_append(state, vb, vir::Op::Vnarrow, vir::Type::F64, 0, x, 0,
                        0);
        bytes_store(state, a, x);
    } else {
        insn_append(state, vb, vir::Op::Store, vir::Type::Void, in.flags, a, x,
                    in.c);
    }
    return !state->why;
}

/* the body on lanes, in the scalar loop's order */
bool body_build(State *state)
{
    const vir::Function *f = state->f;

    for (uint32_t i = 0; i < state->loop_block_count && !state->why; i++) {
        BodyRange r = block_body(f, state->loop_blocks[i]);

        for (uint32_t q = r.first; q < r.end && !state->why; q++) {
            vir::Insn in = f->insns[q];
            bool ok = true;

            if (in.op == vir::Op::Load && state->infos[q].lanes)
                continue;
            if (in.op == vir::Op::Load)
                ok = load_build(state, q, in);
            else if (in.op == vir::Op::Store)
                ok = store_build(state, q, in);
            else if (state->infos[q].kind == Kind::Redupd)
                ok = reduction_update_build(state, q, in);
            if (!ok)
                return false;
        }
    }
    return !state->why;
}

/* the ordered reductions: each lane's recurrence in turn */
bool folds_build(State *state)
{
    for (auto &entry : state->fold_range())
        entry.cur = entry.acc;
    for (uint32_t lane = 0; lane < state->vf; lane++) {
        std::array<uint32_t, 8> nx;
        for (uint32_t i = 0; i < state->nfold; i++) {
            uint32_t budget = 256;
            nx[i] = lane_recurrence_rebuild(state, state->fold[i].next, lane,
                                            &budget);
            if (!nx[i])
                return false;
        }
        for (uint32_t i = 0; i < state->nfold; i++)
            state->fold[i].cur = nx[i];
    }
    for (auto &entry : state->fold_range()) {
        entry.last = entry.cur;
        parameter_operand_set(state, entry.acc, 1, entry.last);
    }
    return true;
}

/* what the parameters of VB are in round `round` of the trip (from 1): from[k] is read as to[k];
 * returns how many.  The offset and the inductions are advanced by that many vector iterations
 * from the parameter, the pointers likewise; a sum in lanes is the round's own accumulator when
 * the sums are split, else, as every float sum, what the round before made */
uint32_t round_parameters_make(State *state, uint32_t round, uint32_t *from,
                               uint32_t *to)
{
    const vir::Function *f = state->f;
    const uint32_t vb = state->vector_body_block;
    const int64_t elements = int64_t{state->vf} * round;
    uint32_t n = 0;

    if (state->offset_par) {
        from[n] = state->offset_par;
        to[n++] = insn_append(
            state, vb, vir::Op::Add, vir::Type::I64, 0, state->offset_par,
            constant_integer(state, vb, vir::Type::I64, elements * state->esz),
            0);
    }
    for (uint32_t i = 0; i < state->nind; i++) {
        vir::Type ty = f->insns[state->ind[i]].type;

        if (!state->ind_read[i] &&
            (ty == vir::Type::I32 || ty == vir::Type::I64))
            continue;
        from[n] = state->indb[i];
        to[n++] = insn_append(
            state, vb, add_op(ty), ty, 0, state->indb[i],
            constant_integer(
                state, vb, addend_type(ty),
                static_cast<int64_t>(static_cast<uint64_t>(state->indk[i]) *
                                     static_cast<uint64_t>(elements))),
            0);
    }
    for (uint32_t i = 0; i < state->npin; i++)
        if (!state->pin[i].offset) {
            from[n] = state->pin[i].par;
            to[n++] = address_advance(
                state, vb, vb, state->pin[i].a, state->pin[i].par,
                constant_integer(state, vb, vir::Type::I64,
                                 info_get(state, state->pin[i].a)->step *
                                     elements));
        }
    for (const auto &series :
         common::vspan(state->series.data(), state->series_count)) {
        from[n] = series.lanes;
        to[n++] = series_advance(state, vb, series.lanes, series.step,
                                 state->vf * round);
    }
    for (Reduction &reduction :
         common::vspan(state->reductions.data(), state->reduction_count)) {
        from[n] = reduction.accumulator;
        if (state->sums_split &&
            f->insns[reduction.parameter].type != state->fty)
            to[n++] = reduction.more[round - 1] = parameter_new(
                state, vb, reduction.lanes, reduction.start, 0, 0);
        else
            to[n++] = reduction.accumulator_next;
    }
    for (const auto &carry :
         common::vspan(state->carry.data(), state->ncarry)) {
        from[n] = carry.par;
        to[n++] = carry.lanes;
    }
    return n;
}

/* The vector body again, in the same block, until it is there `unroll` times: the loop then runs
 * as many vector iterations a trip (the scalar loop takes up to unroll * vf - 1 elements instead
 * of vf - 1; the count is made a multiple of unroll * vf).  Copies in the order of the originals,
 * so no access passes another.  A body with a call or an asm (a list of extra words), or too long,
 * is left as it is (unrolled stays false); the count is still a multiple of unroll * vf then. */
void body_unroll(State *state)
{
    vir::Function *f = state->f;
    uint32_t vb = state->vector_body_block;
    constexpr uint32_t LIMIT = 192;
    std::array<uint32_t, LIMIT + 96> from = {}, to = {};
    std::array<uint32_t, LIMIT> body = {};
    std::array<uint32_t, 8> first_next = {};
    uint32_t nb = 0;

    if (state->unroll == 1)
        return;
    for (uint32_t v = state->first_staged; v < f->insn_count; v++) {
        if (state->block_of[v] != vb || f->insns[v].op == vir::Op::Bparam)
            continue;
        vir::Op op = f->insns[v].op;
        if (nb == LIMIT || op == vir::Op::Call || op == vir::Op::Asm ||
            op == vir::Op::Asmgoto || op == vir::Op::Invoke ||
            op == vir::Op::Switch || op == vir::Op::Ibr)
            return;
        body[nb++] = v;
    }
    std::array<uint32_t, 8> first_lanes = {};
    for (uint32_t r = 0; r < state->reduction_count; r++)
        first_next[r] = state->reductions[r].accumulator_next;
    for (uint32_t k = 0; k < state->ncarry; k++)
        first_lanes[k] = state->carry[k].lanes;
    for (uint32_t round = 1; round < state->unroll; round++) {
        uint32_t n =
            round_parameters_make(state, round, from.data(), to.data());

        const uint32_t params = n;
        for (uint32_t k = 0; k < nb; k++) {
            vir::Insn in = f->insns[body[k]];

            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (uint32_t *word = vir::operand_iterator_next(&it))
                for (uint32_t m = n; m-- > 0;)
                    if (from[m] == *word) {
                        *word = to[m];
                        break;
                    }
            uint32_t c = insn_append(state, vb, in.op, in.type, in.flags, in.a,
                                     in.b, in.c);
            if (!c)
                return;
            from[n] = body[k];
            to[n++] = c;
        }
        for (uint32_t r = 0; r < state->reduction_count; r++)
            for (uint32_t m = params; m < n; m++)
                if (from[m] == first_next[r]) {
                    Reduction &reduction = state->reductions[r];

                    if (reduction.more[round - 1])
                        reduction.more_next[round - 1] = to[m];
                    else
                        reduction.accumulator_next = to[m];
                    break;
                }
        /* (what is carried may be a parameter itself: the lanes of a counter) */
        for (uint32_t k = 0; k < state->ncarry; k++)
            for (uint32_t m = 0; m < n; m++)
                if (from[m] == first_lanes[k])
                    state->carry[k].lanes = to[m];
    }
    state->unrolled = true;
}

/* the inductions step four iterations; the counter; VB's terminator */
bool latch_build(State *state, uint32_t cnt, NewTerminator *terminator)
{
    const vir::Function *f = state->f;
    uint32_t vb = state->vector_body_block;

    body_unroll(state);
    state->trip = state->vf;
    if (state->unrolled)
        state->trip = state->unroll * state->vf;

    for (uint32_t i = 0; i < state->nind; i++) {
        uint32_t p = state->ind[i];
        vir::Type ty = f->insns[p].type;

        if (ty != vir::Type::I32 && ty != vir::Type::I64)
            state->ind_read[i] = true;
        if (!state->ind_read[i]) { /* only the join reads it: induction_final */
            parameter_operand_set(state, state->indb[i], 1, state->indb[i]);
            state->indn[i] = 0;
            continue;
        }
        state->indn[i] = insn_append(
            state, vb, add_op(ty), ty, 0, state->indb[i],
            constant_integer(
                state, vb, addend_type(ty),
                static_cast<int64_t>(static_cast<uint64_t>(state->indk[i]) *
                                     state->trip)),
            0);
        parameter_operand_set(state, state->indb[i], 1, state->indn[i]);
    }
    for (const auto &series :
         common::vspan(state->series.data(), state->series_count))
        parameter_operand_set(
            state, series.lanes, 1,
            series_advance(state, vb, series.lanes, series.step, state->trip));
    for (const auto &reduction :
         common::vspan(state->reductions.data(), state->reduction_count)) {
        parameter_operand_set(state, reduction.accumulator, 1,
                              reduction.accumulator_next);
        for (uint32_t k = 0; k < reduction.more.size(); k++)
            if (reduction.more[k])
                parameter_operand_set(state, reduction.more[k], 1,
                                      reduction.more_next[k]);
    }
    for (uint32_t i = 0; i < state->npin; i++)
        if (!state->pin[i].offset)
            parameter_operand_set(
                state, state->pin[i].par, 1,
                address_advance(
                    state, vb, vb, state->pin[i].a, state->pin[i].par,
                    constant_integer(state, vb, vir::Type::I64,
                                     info_get(state, state->pin[i].a)->step *
                                         state->trip)));
    uint32_t guard = 0;
    if (state
            ->offset_par) { /* the offset runs to the bytes the vector iterations cover */
        uint32_t end =
            insn_append(state, state->vector_header_block, vir::Op::Shl,
                        vir::Type::I64, 0, state->nv_count,
                        constant_integer(state, state->vector_header_block,
                                         vir::Type::I64, state->lg),
                        0);
        uint32_t next = insn_append(
            state, vb, vir::Op::Add, vir::Type::I64, 0, state->offset_par,
            constant_integer(state, vb, vir::Type::I64,
                             int64_t{state->esz} * state->trip),
            0);
        parameter_operand_set(state, state->offset_par, 1, next);
        parameter_operand_set(state, cnt, 1,
                              cnt); /* (nothing reads it any more) */
        guard = insn_append(state, vb, vir::Op::Icmp, vir::Type::I32, 1, next,
                            end, 0);
    } else {
        uint32_t cntn =
            insn_append(state, vb, vir::Op::Add, vir::Type::I64, 0, cnt,
                        constant_integer(state, vb, vir::Type::I64,
                                         -static_cast<int64_t>(state->trip)),
                        0);
        parameter_operand_set(state, cnt, 1, cntn);
        guard = insn_append(state, vb, vir::Op::Icmp, vir::Type::I32, 1, cntn,
                            constant_integer(state, vb, vir::Type::I64, 0), 0);
    }
    if (!guard)
        return false;
    *terminator = NewTerminator{.op = vir::Op::Brif,
                                .x = guard,
                                .y = vb,
                                .z = state->vector_exit_block};
    return true;
}

/* induction i after the vector iterations: when the body reads it, the loop's value; else its
 * start plus the elements the iterations cover times its step, made after the loop, so that
 * the induction is not carried through it */
uint32_t induction_final(State *state, uint32_t i, uint32_t init)
{
    vir::Type ty = state->f->insns[state->ind[i]].type;
    uint32_t vx = state->vector_exit_block, n = state->nv_count;

    if (state->ind_read[i])
        return state->indn[i];
    if (ty == vir::Type::I32)
        n = insn_append(state, vx, vir::Op::Trunc, ty, 0, n, 0, 0);
    uint32_t m =
        insn_append(state, vx, vir::Op::Mul, ty, 0, n,
                    constant_integer(state, vx, ty, state->indk[i]), 0);
    return insn_append(state, vx, add_op(ty), ty, 0, init, m, 0);
}

/* VX and J: H's parameters after the vector iterations (operand 0: none were run); jp gets
   J's parameter per parameter of H */
bool join_build(State *state, uint32_t *jp)
{
    const vir::Function *f = state->f;
    const vir::Block *h = &f->blocks[state->header];

    for (uint32_t k = 0; k < h->parameter_count; k++) {
        uint32_t p = h->first + k,
                 init = incoming(state, p, state->predecessor), fin = 0;

        for (uint32_t i = 0; i < state->nind; i++)
            if (state->ind[i] == p)
                fin = induction_final(state, i, init);
        for (uint32_t i = 0; i < state->reduction_count; i++)
            if (state->reductions[i].parameter == p) {
                if (f->insns[p].type == state->fty) {
                    fin = state->reductions[i].accumulator_next;
                    break;
                }
                fin = reduction_final(state, state->reductions[i], init);
            }
        for (const auto &entry :
             common::vspan(state->carry.data(), state->ncarry))
            if (entry.p == p)
                fin = insn_append(state, state->vector_exit_block,
                                  vir::Op::Vextract, f->insns[p].type, 0,
                                  entry.lanes, state->vf - 1, 0);
        for (const auto &entry : state->fold_range())
            if (entry.p == p)
                fin = entry.last;
        if (!fin || k == 40)
            return vectorize_reject(state, "a parameter without a final value");
        jp[k] = parameter_new(state, state->join_block, f->insns[p].type, init,
                              fin, init);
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
 * The distance in elements: 0 is the same element (decided statically; not where a load passes the
 * store, `strict`), |d| >= vf is far enough (dependences_check's rule). */
bool distance_check_build(State *state, const State::Check &check,
                          uint32_t *hit)
{
    const uint32_t x = check.a.access, y = check.b.access;
    uint32_t vph = state->vector_header_block;

    *hit = 0;
    if (x >= 64 || y >= 64)
        return true;
    uint32_t ax = state->insn(state->accesses[x].insn).a,
             ay = state->insn(state->accesses[y].insn).a;
    int64_t step = info_get(state, ax)->step;

    if (step != info_get(state, ay)->step ||
        (step != static_cast<int64_t>(state->esz) &&
         step != -static_cast<int64_t>(state->esz)))
        return true;
    uint32_t sx = scalar_make(state, ax, Mode::T0),
             sy = scalar_make(state, ay, Mode::T0);

    if (!sx || !sy)
        return false;
    uint32_t bytes = state->vf * state->esz;
    uint32_t d =
        insn_append(state, vph, vir::Op::Psub, vir::Type::I64, 0, sx, sy, 0);
    uint32_t shifted =
        insn_append(state, vph, vir::Op::Add, vir::Type::I64, 0, d,
                    constant_integer(state, vph, vir::Type::I64, bytes - 1), 0);
    uint32_t close = insn_append(
        state, vph, vir::Op::Icmp, vir::Type::I32, 6, shifted,
        constant_integer(state, vph, vir::Type::I64, 2 * bytes - 1), 0);
    if (check.strict) {
        *hit = close;
        return close != 0;
    }
    uint32_t apart =
        insn_append(state, vph, vir::Op::Icmp, vir::Type::I32, 1, d,
                    constant_integer(state, vph, vir::Type::I64, 0), 0);

    *hit = insn_append(state, vph, vir::Op::And, vir::Type::I32, 0, close,
                       apart, 0);
    return *hit != 0;
}

/* VPH's terminator: an index that would wrap, or a pair of ranges that meet: the loop stays
   scalar */
bool header_checks_build(State *state, uint32_t nv, NewTerminator *terminator)
{
    uint32_t vph = state->vector_header_block, span = 0, any = 0;

    if (!state->nchk && !state->nwrap) {
        *terminator = NewTerminator{
            .op = vir::Op::Br, .x = state->vector_body_block, .y = 0, .z = 0};
        return true;
    }
    for (uint32_t i = 0; i < state->nwrap; i++) {
        uint32_t m =
            index_wraps(state, state->wrap[i].value, state->wrap[i].step, nv);

        if (!m)
            return false;
        if (any) {
            any = insn_append(state, vph, vir::Op::Or, vir::Type::I32, 0, any,
                              m, 0);
        } else {
            any = m;
        }
    }
    if (state->nchk)
        span = insn_append(
            state, vph, vir::Op::Shl, vir::Type::I64, 0, nv,
            constant_integer(state, vph, vir::Type::I64, state->lg), 0);
    for (uint32_t i = 0; i < state->nchk; i++) {
        uint32_t l0 = 0, h0 = 0, l1 = 0, h1 = 0;
        uint32_t hit = 0;

        if (!distance_check_build(state, state->chk[i], &hit))
            return false;
        if (hit) { /* one stride and one element size: the starts' distance decides */
            if (any) {
                any = insn_append(state, vph, vir::Op::Or, vir::Type::I32, 0,
                                  any, hit, 0);
            } else {
                any = hit;
            }
            continue;
        }
        if (!range_compute(state, state->chk[i].a, span, &l0, &h0) ||
            !range_compute(state, state->chk[i].b, span, &l1, &h1))
            return false;
        uint32_t below = insn_append(state, vph, vir::Op::Icmp, vir::Type::I32,
                                     6, l0, h1, 0);
        uint32_t above = insn_append(state, vph, vir::Op::Icmp, vir::Type::I32,
                                     6, l1, h0, 0);
        uint32_t m = insn_append(state, vph, vir::Op::And, vir::Type::I32, 0,
                                 below, above, 0);
        if (any) {
            any = insn_append(state, vph, vir::Op::Or, vir::Type::I32, 0, any,
                              m, 0);
        } else {
            any = m;
        }
    }
    if (!any)
        return false;
    *terminator = NewTerminator{.op = vir::Op::Brif,
                                .x = any,
                                .y = state->join_block,
                                .z = state->vector_body_block};
    return true;
}

/* block b's terminator with every branch to old replaced by one to to, staged as b's new
   terminator; false when b ends in another kind of branch */
bool terminator_redirect(State *state, uint32_t b, uint32_t old, uint32_t to,
                         uint32_t arguments)
{
    const vir::Function *f = state->f;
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
    uint32_t v = insn_append(state, vir::BLOCK_NONE, t.op, t.type, t.flags, t.a,
                             t.b, t.c);
    if (!v)
        return false;
    state->terminator_override[b] = v;
    return true;
}

/* How many vector iterations a trip holds, and whether each has integer sums of its own
 * (sums_split), as many as the target asks for: an addition waits for the last one to the same
 * register.  Four only for a short loop that sums and stores nothing, since what the vector loop
 * leaves is up to four vectors of elements; and only while all the sums' registers leave half of
 * the sixteen to the rest of the loop. */
uint32_t rounds_choose(State *state)
{
    constexpr uint32_t SUM_REGISTERS = 8, SHORT_LOOP = 16;
    const vir::Function *f = state->f;
    uint32_t sums = 0, size = 0, stores = 0;

    state->sums_split = false;
    if (state->nfold || state->rest)
        return 1;
    for (const auto &reduction :
         common::vspan(state->reductions.data(), state->reduction_count))
        sums += f->insns[reduction.parameter].type != state->fty;
    if (!sums || state->sum_accumulators < 2 || 2 * sums > SUM_REGISTERS)
        return 2;
    state->sums_split = true;
    if (state->vf == 16) /* (a round is 16 bytes already) */
        return 2;
    for (uint32_t b : state->loop_blocks_range())
        size += f->blocks[b].insn_count;
    for (const auto &entry :
         common::vspan(state->accesses.data(), state->access_count))
        stores += entry.store;
    if (state->sum_accumulators < MAX_ROUNDS || stores ||
        state->vector_bytes == 64 || sums != state->reduction_count ||
        size > SHORT_LOOP || MAX_ROUNDS * sums > SUM_REGISTERS)
        return 2;
    return MAX_ROUNDS;
}

/* Whether a loop with accesses that are not side by side still does less on lanes.  Such an access
   is one of each lane: a load each and what joins them, a store each and what takes it out.  Work
   on lanes saves all but one of `vf` rounds of itself.  (Skia's memset stores four numbers a round:
   on lanes eight extractions more for the same eight stores.)  Not so where every field of a record
   is taken: records_find. */
bool strided_lanes_pay(State *state)
{
    const vir::Function *f = state->f;
    const auto lane = static_cast<int64_t>(state->esz);
    uint32_t taken_apart = 0, saved = 0;

    for (const Access &access :
         common::vspan(state->accesses.data(), state->access_count)) {
        const int64_t step = info_get(state, f->insns[access.insn].a)->step;

        const Record *record = record_of(state, access.insn);

        if (step == lane || step == -lane || state->words)
            saved += state->vf - 1;
        else if (record) /* (a vector each, and one or two shuffles) */
            saved += state->vf - 1, taken_apart += record->count / 2;
        else
            taken_apart += state->vf;
    }
    if (!taken_apart)
        return true;
    /* (a float sum, a largest: made lane after lane, in order) */
    taken_apart += state->nfold * state->vf;
    for (const Reduction &reduction :
         common::vspan(state->reductions.data(), state->reduction_count))
        if (state->insn(reduction.parameter).type == state->fty)
            taken_apart += 2 * state->vf - 1; /* (counted as saved below) */
    for (uint32_t i = 0; i < state->loop_block_count; i++) {
        BodyRange r = block_body(f, state->loop_blocks[i]);

        for (uint32_t q = r.first; q < r.end; q++) {
            const Kind kind = info_get(state, q)->kind;
            const vir::Op op = f->insns[q].op;

            if (op != vir::Op::Load && op != vir::Op::Trunc &&
                op != vir::Op::Ext &&
                (kind == Kind::Vec || kind == Kind::Mask ||
                 kind == Kind::Redupd))
                saved += state->vf - 1;
        }
    }
    return saved >= taken_apart;
}

/* whether the loop can be done on registers of more than 128 bits, as far as its shape says: each
   vector is one load or store, and nothing takes its lanes apart */
bool wide_loop_check(State *state)
{
    const vir::Function *f = state->f;
    const auto element = static_cast<int64_t>(state->esz);
    bool fits = !state->ncarry && !state->nfold && !state->gather_count;

    for (const Access &access :
         common::vspan(state->accesses.data(), state->access_count)) {
        const Info *address = info_get(state, f->insns[access.insn].a);
        fits = fits && address->kind != Kind::Scalar &&
               (address->step == element || address->step == -element);
    }
    for (const Reduction &reduction :
         common::vspan(state->reductions.data(), state->reduction_count))
        fits = fits && f->insns[reduction.parameter].type != state->fty;
    if (!fits)
        wide_refuse(state);
    return fits;
}

/* the loop headed by S->header (its blocks, P, the latch and the exit set): analysed and, when
   it can be, vectorized */
bool loop_vectorize(State *state)
{
    const vir::Function *f = state->f;
    uint32_t h_value = state->header, nv = 0, cnt = 0;
    std::array<uint32_t, 40> jp;
    std::array<NewTerminator, 5> term;

    state->record_count = 0;
    state->nfold = state->ncarry = state->gather_count = state->access_count =
        state->invariant_load_count = state->series_count =
            state->reduction_count = state->nind = state->nstep = state->nchk =
                state->nwrap = state->npin = state->none = state->offset_par =
                    0,
    state->pos = 0;
    state->ind_read.fill(false);
    state->unrolled = false;
    state->first_staged = f->insn_count;
    if (!lanes_choose(state))
        return vectorize_reject(state, "words: accesses of another width");
    if (state->lg == 0 && state->ctx->aligned_accesses)
        return vectorize_reject(state, "bytes at an address of any alignment");
    if (state->rest && state->lg && !state->wide_rest)
        return vectorize_reject(state, "the rest of a loop, and not of bytes");
    /* H's parameters */
    const vir::Block *h = &f->blocks[h_value];
    if (h->parameter_count > 40)
        return vectorize_reject(state, "a parameter without a final value");
    for (uint32_t k = 0; k < h->parameter_count; k++)
        if (!header_parameter_classify(state, h->first + k))
            return false;
    /* the instructions, in the order they run */
    for (uint32_t i = 0; i < state->loop_block_count; i++) {
        uint32_t b = state->loop_blocks[i], tt = vir::block_terminator(f, b);
        BodyRange r = block_body(f, b);

        for (uint32_t q = r.first; q < r.end; q++)
            if (!insn_classify(state, q))
                return false;
        if (tt && f->insns[tt].op == vir::Op::Brif) {
            Info *x = info_get(state, f->insns[tt].a);

            if (x->use_count < 0xffff)
                x->use_count++;
        }
    }
    if (!state->access_count && !state->reduction_count && !state->nfold)
        return vectorize_reject(state,
                                "nothing to vectorize: no store and no sum");
    bool st = state->reduction_count != 0, fold = state->nfold != 0;

    for (const auto &entry :
         common::vspan(state->accesses.data(), state->access_count))
        st = st || entry.store;
    if (!st && !fold)
        return vectorize_reject(state,
                                "nothing to vectorize: no store and no sum");
    /* An ordered reduction takes its lanes out one by one, in order: by itself it is the scalar
     * loop with a vector load in front.  Measured on arm64 (TSVC s314, s316: a maximum by
     * compare and select, nine times slower than the scalar loop); On x86-64 so is
     * one of 8-byte integers (a maximum on Zen 5: 3.4 cycles an element, the scalar loop 2.0). */
    bool ordered_pays = state->traits->ordered_lanes_pay;
    for (uint32_t i = 0; i < state->nfold; i++)
        if (f->insns[state->fold[i].p].type == vir::Type::I64)
            ordered_pays = false;
    if (!st && !ordered_pays)
        return vectorize_reject(state,
                                "only an ordered reduction: nothing to pack");
    for (const Reduction &reduction :
         common::vspan(state->reductions.data(), state->reduction_count)) {
        uint32_t uses = 1;
        if (reduction.join == Join::Extremum)
            uses = 2; /* the comparison and the choice */
        if (info_get(state, reduction.parameter)->use_count != uses ||
            info_get(state, reduction.update)->use_count != 0)
            return vectorize_reject(state, "a sum used inside the loop");
        for (const Term &earlier :
             common::vspan(reduction.terms.data(), reduction.term_count))
            if (info_get(state, earlier.update)->use_count != 1)
                return vectorize_reject(state, "a sum used inside the loop");
    }
    if (state->halves && !halves_check(state))
        return false;
    if (state->words && !words_check(state))
        return false;
    if (state->vector_bytes > 16 && !wide_loop_check(state))
        return false;
    if (!dependences_check(state)) {
        state->too_wide = true; /* (fewer rounds at once may be apart) */
        return false;
    }
    if (!forwards_check(state))
        return false;
    records_find(state);
    if (!strided_lanes_pay(state))
        return vectorize_reject(
            state, "more work to take the lanes apart than they save");
    if (state->rest && !state->wide_rest && state->nchk)
        return vectorize_reject(state,
                                "the rest of a loop whose accesses may meet");
    ExitTest test{};
    if (!exit_test_read(state, &test))
        return false;
    /* P must be redirected: a br or a brif to H */
    uint32_t pt = vir::block_terminator(f, state->predecessor);
    if (!pt ||
        (f->insns[pt].op != vir::Op::Br && f->insns[pt].op != vir::Op::Brif))
        return vectorize_reject(state, "an entry that is not a branch");

    /* (the five blocks and every edge block a brif to a block with parameters makes, all
       indices of the per-block scratch: room for them before any is made) */
    if (state->next_block + 32 > vir::MAX_BLK)
        return vectorize_reject(state, "too many blocks");

    /* ---- build ---- */
    vir::location_add(
        state->f, location_of(f, vir::block_terminator(f, state->test_block)));
    state->preheader_block = block_new(state);
    state->vector_header_block = block_new(state);
    state->vector_body_block = block_new(state);
    state->vector_exit_block = block_new(state);
    state->join_block = block_new(state);
    uint32_t d = 0;
    state->unroll = rounds_choose(state);
    state->chunk = state->vf * state->unroll;
    if (!preheader_build(state, test, &d, &term[0]))
        return false;
    if (!(nv = vector_count_make(state, d, test.ac)))
        return false;
    state->nv_count = nv;
    if (!(cnt = body_parameters_make(state, nv)) || state->why)
        return false;
    if (!body_build(state))
        return false;
    for (uint32_t i = 0; i < state->ncarry; i++)
        if (!state->carry[i].lanes && !vector_make(state, state->carry[i].p))
            return false;
    if (!folds_build(state) || !latch_build(state, cnt, &term[2]) ||
        !join_build(state, jp.data()))
        return false;
    for (const auto &carry : common::vspan(state->carry.data(), state->ncarry))
        parameter_operand_set(state, carry.par, 1, carry.lanes);
    term[3] = NewTerminator{
        .op = vir::Op::Br, .x = state->join_block, .y = 0, .z = 0};
    if (!header_checks_build(state, nv, &term[1]))
        return false;
    /* the terminators, with the edges' blocks; J goes to H with jp */
    const std::array<uint32_t, 4> blocks = {
        state->preheader_block, state->vector_header_block,
        state->vector_body_block, state->vector_exit_block};
    for (uint32_t i = 0; i < 4; i++)
        if (!block_terminate(state, blocks[i], term[i]))
            return false;
    uint32_t args = vir::extra_add(state->f, jp.data(), h->parameter_count);
    if (!insn_append(state, state->join_block, vir::Op::Br, vir::Type::Void, 0,
                     h_value, 0, args))
        return false;
    /* commit: P enters at VPRE; H's entry is J */
    if (!terminator_redirect(state, state->predecessor, h_value,
                             state->preheader_block, 0))
        return false;
    state->loop_first[h_value] = state->preheader_block,
    state->loop_end[h_value] = state->next_block;
    return true;
}

/* ---- the packed byte OR ---- */

/* Pack the complete 16-byte chunks of a short, fixed-trip unsigned byte OR.  The scalar loop
   handles the remaining bytes and carries the original seed. */
bool byte_or_reduce(State *state)
{
    const vir::Function *f = state->f;
    uint32_t h = state->header, pre = state->predecessor,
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
    if (f->insns[index].op != vir::Op::Bparam || state->block_of[index] != h ||
        !vir::alias::signed_constant(f, cmp.b, &limit))
        return false;
    /* Normalize the common i < count and i <= last forms. */
    uint32_t cc = cmp.flags & 15;
    if (branch.b == state->exit)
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
    if (!vir::alias::signed_constant(
            f, incoming(state, index, state->predecessor), &initial) ||
        initial)
        return false;
    uint32_t step = incoming(state, index, state->latch);
    uint32_t update = incoming(state, acc, state->latch);
    vir::Insn add = f->insns[step], merge = f->insns[update];
    if (add.op != vir::Op::Add || add.a != index ||
        !vir::alias::signed_constant(f, add.b, &initial) || initial != 1 ||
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
    if (base >= state->value_count ||
        (state->block_of[base] != vir::BLOCK_NONE &&
         state->in_loop[state->block_of[base]]))
        return false;
    /* Only the header test may execute on the final (empty) iteration.
       All loop-body operations must belong to the matched expression. */
    for (auto b : state->loop_blocks_range()) {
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
    if (state->block_of[load] == vir::BLOCK_NONE ||
        !state->in_loop[state->block_of[load]])
        return false;
    /* (what replaces the loop takes its test's location) */
    vir::location_add(state->f, location_of(f, vir::block_terminator(f, h)));
    uint32_t packed = 0;
    for (uint32_t off = 0; off + 16 <= count; off += 16) {
        uint32_t p = base;
        if (off)
            p = insn_append(
                state, pre, vir::Op::Ptradd, vir::Type::Ptr, 0, base,
                constant_integer(state, pre, vir::Type::I64, off), 0);
        uint32_t pair = insn_append(state, pre, vir::Op::Load, vir::Type::I64x2,
                                    3, p, 0, 0);
        if (packed) {
            packed = insn_append(state, pre, vir::Op::Or, vir::Type::I64x2, 0,
                                 packed, pair, 0);
        } else {
            packed = pair;
        }
    }
    uint32_t lo = insn_append(state, pre, vir::Op::Vextract, vir::Type::I64, 0,
                              packed, 0, 0);
    uint32_t hi = insn_append(state, pre, vir::Op::Vextract, vir::Type::I64, 0,
                              packed, 1, 0);
    uint32_t bits =
        insn_append(state, pre, vir::Op::Or, vir::Type::I64, 0, lo, hi, 0);
    for (uint32_t shift = 32; shift >= 8; shift /= 2) {
        uint32_t hi2 =
            insn_append(state, pre, vir::Op::Lshr, vir::Type::I64, 0, bits,
                        constant_integer(state, pre, vir::Type::I64, shift), 0);
        bits = insn_append(state, pre, vir::Op::Or, vir::Type::I64, 0, bits,
                           hi2, 0);
    }
    uint32_t byte = /* (the low byte, zero-extended) */
        insn_append(state, pre, vir::Op::Ext, vir::Type::I32, 0, bits, 0, 0);
    uint32_t seed = incoming(state, acc, pre);
    std::array<uint32_t, 2> changed = {
        insn_append(state, pre, vir::Op::Or, vir::Type::I32, 0, seed, byte, 0),
        constant_integer(state, pre, f->insns[index].type, count & ~15u)};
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
            args[k] = incoming(state, p, pre);
        }
    }
    return terminator_redirect(
        state, pre, h, h,
        vir::extra_add(state->f, args.data(), hk->parameter_count));
}

/* ---- loop constants ---- */

/* The loop's constants that cost instructions each time round, made once in front of it (block
 * pre, which only the loop follows): a symbol's address, a float constant, a compare's bound
 * that is no immediate.  Only in a loop without calls (they would need callee-saved registers),
 * at most 6, and only as the operands named here: a call's callee and a block copy's size stay
 * constants.  This is the one place VIR hoists anything (there is no general loop-invariant code motion);
 * -fhoist-loop-constants, on at -O2 */

/* the value in block pre that stands for constant v */
/* (insn_make: the sum with 0 is what keeps the constant in a register here) */
uint32_t constant_pin_make(State *state, uint32_t pre, uint32_t v)
{
    vir::Insn c = state->insn(v);

    if (c.op == vir::Op::Symaddr)
        return insn_make(state, pre, vir::Op::Ptradd, vir::Type::Ptr, 0, v,
                         constant_integer(state, pre, vir::Type::I64, 0), 0);
    if (c.op == vir::Op::Iconst)
        return insn_make(state, pre, vir::Op::Add, c.type, 0, v,
                         constant_integer(state, pre, c.type, 0), 0);
    if (c.type == vir::Type::F32)
        return insn_append(state, pre, vir::Op::Bitcast, vir::Type::F32, 0,
                           constant_integer(state, pre, vir::Type::I32,
                                            static_cast<int32_t>(c.b)),
                           0, 0);
    return insn_append(state, pre, vir::Op::Bitcast, vir::Type::F64, 0,
                       constant_integer(state, pre, vir::Type::I64,
                                        static_cast<int64_t>(
                                            static_cast<uint64_t>(c.b) |
                                            static_cast<uint64_t>(c.c) << 32)),
                       0, 0);
}

void loop_constants_pin(State *state, uint32_t pre)
{
    vir::Function *f = state->f;
    std::array<uint32_t, 6> from, to;
    uint32_t n = 0;

    for (auto b : state->loop_blocks_range()) {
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

    for (auto b : state->loop_blocks_range()) {
        BodyRange r = block_body(f, b);

        for (uint32_t q = r.first; q < r.end; q++) {
            vir::Insn in = f->insns[q];

            if (in.op == vir::Op::Vsplat &&
                state->block_of[in.a] == vir::BLOCK_NONE) {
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
                    splat_to[j] =
                        insn_append(state, pre, vir::Op::Vsplat, in.type,
                                    in.flags, operand, in.b, in.c);
                    if (!splat_to[j])
                        return;
                    splats++;
                }
                if (state->replacement_count == MAX_REPLACEMENTS)
                    continue;
                state->replacement[2 * state->replacement_count] = q;
                state->replacement[2 * state->replacement_count + 1] =
                    splat_to[j];
                state->replacement_count++;
                f->insns[q] =
                    vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
                continue;
            }
            uint32_t m = vir::pinnable_operands(in);
            for (size_t k = 0; k < 3; k++) {
                if (!(m >> k & 1))
                    continue;
                uint32_t *w = &(&f->insns[q].a)[k], v = *w, j = 0;

                if (state->block_of[v] != vir::BLOCK_NONE ||
                    !vir::constant_is_pinned(state->f, in, f->insns[v]))
                    continue;
                for (j = 0; j < n && from[j] != v; j++)
                    ;
                if (j == n) {
                    if (n == 6)
                        continue;
                    vir::location_add(f, location_of(f, q));
                    uint32_t x = constant_pin_make(state, pre, v);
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
bool bottom_tested_find(State *state, uint32_t h)
{
    const vir::Function *f = state->f;
    uint32_t cur = h, n = 0;

    while (n < 63) {
        uint32_t tt = vir::block_terminator(f, cur);
        if (!tt)
            return false;
        vir::Insn t = f->insns[tt];

        state->loop_blocks[n++] = cur;
        if (t.op == vir::Op::Brif) {
            bool back_b = vectorize_back(f, t.b, h),
                 back_c = vectorize_back(f, t.c, h);
            if (back_b == back_c)
                return false;
            uint32_t back = t.c;
            state->exit = t.b;
            if (back_b)
                back = t.b, state->exit = t.c;
            state->test_block = cur, state->bottom_tested = true;
            state->latch = cur;
            if (back != h) { /* (an edge's block: the latch, in the loop) */
                state->loop_blocks[n++] = back;
                state->latch = back;
            }
            state->loop_block_count = n;
            return true;
        }
        if (t.op != vir::Op::Br || t.a == h ||
            f->blocks[t.a].predecessor_count != 1 ||
            predecessor(f, t.a, 0) != cur || f->blocks[t.a].parameter_count)
            return false;
        cur = t.a;
    }
    return false;
}

/* a loop tested in its header H: a chain of blocks from one of its brif's targets back to H */
bool top_tested_find(State *state, uint32_t h)
{
    const vir::Function *f = state->f;
    vir::Insn t = f->insns[vir::block_terminator(f, h)];

    for (int arm = 0; arm < 2; arm++) {
        uint32_t cur = t.b, other = t.c, prev = h, n = 1;
        if (arm)
            cur = t.c, other = t.b;

        /* (H's brif straight back to H, through an edge's block, is no chain: as on the pre-IR) */
        if (edge_block_target(f, cur) == h)
            continue;
        state->loop_blocks[0] = h;
        while (cur != h && n < 64 && f->blocks[cur].predecessor_count == 1 &&
               predecessor(f, cur, 0) == prev &&
               !f->blocks[cur].parameter_count) {
            uint32_t tt = vir::block_terminator(f, cur);
            if (!tt || f->insns[tt].op != vir::Op::Br)
                break;
            state->loop_blocks[n++] = cur;
            prev = cur, cur = f->insns[tt].a;
        }
        if (cur == h && n > 1) {
            state->loop_block_count = n, state->latch = prev,
            state->exit = other;
            return true;
        }
    }
    return false;
}

/* the report line of -fvir-vectorize-report */
void loop_report(const State *state, uint32_t h, const char *what)
{
    const char *name = state->ctx->vectorize_report;

    if (name)
        fprintf(stderr, "vec: %s: loop b%u: %s\n", name, h, what);
}

/*
 * The new blocks in front of their loop's header, as on the pre-IR (its vectorizer put them
 * there in the layout, and `split` each edge's block right after the block it leaves): VPRE, its
 * edges, VPH, its edges, VB, its edge, VX, J.  canon keeps that order when every block comes
 * after its immediate dominator.  The blocks are renumbered and the branches' targets with them.
 */
void blocks_place(State *state)
{
    vir::Function *f = state->f;
    uint32_t n = f->block_count, m = 0, *order = vectorize_arrays.block_order;

    if (n == state->old_block_count)
        return;
    for (uint32_t b = 0; b < state->old_block_count; b++) {
        uint32_t first = state->loop_first[b];

        if (first != vir::BLOCK_NONE)
            for (uint32_t main = first; main < first + 5; main++) {
                order[m++] = main;
                for (uint32_t e = first + 5; e < state->loop_end[b]; e++)
                    if (state->edge_source[e] == main)
                        order[m++] = e;
            }
        order[m++] = b;
    }
    if (m != n) /* (every new block is a loop's) */
        VBUG("vectorize: a new block that no loop placed");
    vir::blocks_reorder(f, order);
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
void debug_values_cleared(State *state, uint32_t first_insn,
                          uint32_t first_block)
{
    vir::Function *f = state->f;
    uint32_t n = 0, end = f->insn_count;

    if (!f->debug_value_count)
        return;
    /* the variables the loop assigns, once each */
    uint32_t *variables = vectorize_arrays.variables;
    for (const auto &d : common::vspan(f->debug_values, f->debug_value_count))
        if (d.before < first_insn &&
            state->block_of[d.before] != vir::BLOCK_NONE &&
            state->in_loop[state->block_of[d.before]])
            variables[n++] = d.variable;
    std::sort(variables, variables + n,
              [](uint32_t x, uint32_t y) { return x < y; });
    n = static_cast<uint32_t>(std::unique(variables, variables + n) -
                              variables);
    for (uint32_t b = first_block; n && b < state->next_block; b++) {
        uint32_t first = 0;

        for (uint32_t v = first_insn; v < end && !first; v++)
            if (state->block_of[v] == b && staged_phase(f->insns[v].op) != 0)
                first = v;
        for (uint32_t i = 0; first && i < n; i++)
            vir::debug_value_push(f, vir::DebugValue{.before = first,
                                                     .variable = variables[i],
                                                     .value = 0,
                                                     .sequence = 0,
                                                     .constant = {}});
    }
}

/* the staged instructions given their blocks, the predecessors rebuilt; whether f changed */
bool staging_commit(State *state, uint32_t staged_first)
{
    vir::Function *f = state->f;
    uint32_t staged_end = f->insn_count, *order = vectorize_arrays.order,
             *count = vir::context_get()->bs[10];
    uint32_t nb = state->next_block;

    if (staged_end == staged_first && !state->replacement_count)
        return false;
    /* the staged values by block (a counting sort), parameters before the rest */
    for (uint32_t b = 0; b <= nb; b++)
        count[b] = 0;
    for (uint32_t v = staged_first; v < staged_end; v++)
        if (state->block_of[v] != vir::BLOCK_NONE)
            count[state->block_of[v] + 1]++;
    for (uint32_t b = 1; b <= nb; b++)
        count[b] += count[b - 1];
    for (int phase = 0; phase < 3;
         phase++) /* parameters, the rest, the terminator */
        for (uint32_t v = staged_first; v < staged_end; v++)
            if (state->block_of[v] != vir::BLOCK_NONE &&
                staged_phase(f->insns[v].op) == phase)
                order[count[state->block_of[v]]++] = v;
    /* (count[b] is now where block b's run ends) */
    vir::Editor ed(f);
    auto staged_copy = [&](uint32_t b) {
        uint32_t start = 0;
        if (b)
            start = count[b - 1];
        for (uint32_t i = start; i < count[b]; i++)
            ed.copy(order[i]);
    };
    for (uint32_t b = 0; b < state->old_block_count; b++) {
        uint32_t start = 0;
        if (b)
            start = count[b - 1];
        if (count[b] == start && !state->terminator_override[b])
            continue;
        uint32_t first = f->blocks[b].first, last = vir::block_terminator(f, b);
        ed.block_restart(b);
        for (uint32_t i = first; i < last; i++)
            ed.copy(i);
        staged_copy(b);
        if (state->terminator_override[b]) {
            ed.copy(state->terminator_override[b]);
        } else {
            ed.copy(last);
        }
    }
    for (uint32_t b = state->old_block_count; b < nb; b++) {
        if (ed.block_add(0) != b) {
            vir::context_get()->fail = true; /* (blocks already restarted) */
            return false;
        }
        staged_copy(b);
    }
    for (uint32_t i = 0; i < state->replacement_count; i++)
        ed.replace(state->replacement[2 * i], state->replacement[2 * i + 1]);
    if (ed.failed) { /* (blocks already restarted: the function is not as it was) */
        vir::context_get()->fail = true;
        return false;
    }
    blocks_place(state);
    state->ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

namespace
{

void infos_clear(State *state)
{
    for (const uint32_t v : common::vspan(state->touched, state->touched_count))
        state->infos[v] = Info{};
    state->touched_count = 0;
}

/* how much was staged before a loop: what a refused one staged goes, its location run too */
struct StagingMark {
    uint32_t insns, blocks, parameters, extra, locations;

    explicit StagingMark(const State &state)
        : insns(state.f->insn_count), blocks(state.next_block),
          parameters(state.parameter_count), extra(state.f->extra_count),
          locations(state.f->location_count)
    {
    }
    void restore(State *state) const
    {
        state->f->insn_count = insns, state->next_block = blocks,
        state->parameter_count = parameters, state->f->extra_count = extra;
        state->f->location_count = locations;
        state->terminator_override[state->predecessor] = 0;
        infos_clear(state);
    }
};

/* the bytes of the registers that a loop is tried on first.  A wide loop's rest is up to two of its
   registers less a lane: half the width does it in fewer trips than 128 bits */
uint32_t vector_bytes_first(const State &state)
{
    uint32_t bytes = state.ctx->loop_vector_bytes;

    if (!state.ctx->wide_operation || (state.rest && !state.wide_rest))
        return 16;
    if (state.rest)
        bytes /= 2;
    return std::max<uint32_t>(bytes, 16);
}

/* the loop on the widest registers that have what it needs */
bool loop_vectorize_widest(State *state, const StagingMark &mark)
{
    state->vector_bytes = vector_bytes_first(*state);
    for (;;) {
        state->too_wide = false, state->why = nullptr;
        if (loop_vectorize(state))
            return true;
        if (!state->too_wide || state->vector_bytes == 16 ||
            state->out_of_memory)
            return false;
        mark.restore(state);
        state->vector_bytes /= 2;
    }
}

bool loops_vectorize(vir::Function *f, vir::PassContext *ctx, bool rest)
{
    const bool hoists = !ctx->no_hoist_loop_constants;

    if (ctx->no_vectorize && (rest || !hoists))
        return false;
    if (!vir::cfg_build(f))
        return false;
    vectorize_arrays_init();
    static thread_local State state;
    state = State{.f = f,
                  .ctx = ctx,
                  .pointers = vir::alias::pointers_describe(f),
                  .infos = vectorize_arrays.infos,
                  .value_count = f->insn_count,
                  .block_of = f->scratch,
                  .touched = vectorize_arrays.touched,
                  .in_loop = vectorize_arrays.in_loop,
                  .traits = &vir::target_traits(f),
                  .sum_accumulators = ctx->sum_accumulators,
                  .rest = rest,
                  .old_block_count = f->block_count,
                  .next_block = f->block_count,
                  .replacement = vectorize_arrays.replacement,
                  .terminator_override = vir::context_get()->bs[11],
                  .loop_first = vir::context_get()->bs[8],
                  .loop_end = vir::context_get()->bs[9],
                  .edge_source = vir::context_get()->bs[6]};
    uint32_t *candidates = vectorize_arrays.candidates, nh = 0;

    for (uint32_t v = 0; v < f->insn_count; v++)
        state.block_of[v] = vir::BLOCK_NONE;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        state.terminator_override[b] = 0;
        state.loop_first[b] = vir::BLOCK_NONE;
        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            state.block_of[i] = b;
        uint32_t t = vir::block_terminator(f, b);
        if (k->predecessor_count == 2 && t &&
            !(k->flags & vir::VirBlockFlagCold) &&
            (!rest || (k->flags & vir::VirBlockFlagShort)) &&
            (f->insns[t].op == vir::Op::Brif || f->insns[t].op == vir::Op::Br))
            candidates[nh++] = b;
    }
    uint32_t staged_first = f->insn_count;

    for (uint32_t c = 0; c < nh && !state.out_of_memory; c++) {
        uint32_t h = candidates[c], t = vir::block_terminator(f, h);
        bool found = false, done = false;

        state.bottom_tested = false, state.test_block = h, state.why = nullptr;
        state.parameter_count =
            0; /* (a loop's new parameters are its own: its br lists are made) */
        /* (a header that is its own latch ends in the test: the block that the inliner left of a
           `do` loop) */
        if (f->insns[t].op == vir::Op::Br ||
            vectorize_back(f, f->insns[t].b, h) ||
            vectorize_back(f, f->insns[t].c, h)) {
            found = bottom_tested_find(&state, h);
        } else {
            found = top_tested_find(&state, h);
        }
        if (!found || vectorize_back(f, state.exit, h))
            continue;
        state.header = h;
        state.latch_index = 2;
        for (uint32_t i = 0; i < 2; i++)
            if (predecessor(f, h, i) == state.latch)
                state.latch_index = i;
        if (state.latch_index > 1)
            continue;
        state.predecessor_index = 1 - state.latch_index;
        state.predecessor = predecessor(f, h, state.predecessor_index);
        if (state.predecessor == state.latch)
            continue;
        for (auto b : state.loop_blocks_range())
            state.in_loop[b] = 1;
        if (!ctx->no_vectorize && !rest && !state.bottom_tested &&
            byte_or_reduce(&state)) {
            loop_report(&state, h, "vectorized byte OR");
        } else {
            const StagingMark mark(state);
            state.wide_rest =
                rest && (f->blocks[h].flags & vir::VirBlockFlagWideRest);
            done = !ctx->no_vectorize && loop_vectorize_widest(&state, mark);
            /* (what the 16-bit lanes refused: once more on 32-bit ones) */
            if (!done && !ctx->no_vectorize && !rest &&
                ctx->x86_operator_code) {
                const char *refused = state.why;
                mark.restore(&state);
                state.why = nullptr, state.words = true;
                state.vector_bytes = 16;
                done = loop_vectorize(&state);
                state.words = false;
                if (!done)
                    state.why = refused;
            }
            /* (stores of 2 bytes that are apart take the lanes out of any vector) */
            if (!done && !ctx->no_vectorize && !rest &&
                state.traits->integer_lanes) {
                const char *refused = state.why;
                mark.restore(&state);
                state.why = nullptr, state.narrow_stores = true;
                state.vector_bytes = 16;
                done = loop_vectorize(&state);
                state.narrow_stores = false;
                if (!done)
                    state.why = refused;
            }
            if (!done)
                mark.restore(&state);
            /* (a loop it left is the constants pass's) */
            if (hoists && done)
                loop_constants_pin(&state, state.join_block);
            if (done) {
                debug_values_cleared(&state, mark.insns, mark.blocks);
                f->blocks[h].flags |= vir::VirBlockFlagShort;
                f->blocks[h].flags &=
                    static_cast<uint16_t>(~uint32_t{vir::VirBlockFlagWideRest});
                if (state.vector_bytes > 16)
                    f->blocks[h].flags |= vir::VirBlockFlagWideRest;
            }
            if (!ctx->no_vectorize) {
                if (done) {
                    loop_report(&state, h, "vectorized");
                } else if (state.ctx->vectorize_report) {
                    std::array<char, 200> why;
                    const char *reason = state.why;
                    if (!reason)
                        reason = "?";
                    snprintf(why.data(), why.size(), "no: %s", reason);
                    loop_report(&state, h, why.data());
                }
            }
        }
        for (auto b : state.loop_blocks_range())
            state.in_loop[b] = 0;
        infos_clear(&state);
    }
    if (state
            .out_of_memory) { /* (the function is at VIR's limits: it fails as the editing layer's would) */
        vir::context_get()->fail = true;
        return false;
    }
    return staging_commit(&state, staged_first);
}

} // namespace

bool vectorize_run(vir::Function *f, vir::PassContext *ctx)
{
    return loops_vectorize(f, ctx, false);
}

bool vectorize_rest_run(vir::Function *f, vir::PassContext *ctx)
{
    return loops_vectorize(f, ctx, true);
}

} // namespace vir
