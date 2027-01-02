/*
 * Inlining on VIR (include/vir/inline.h).  One round replaces every call
 * chosen in the function: the blocks that hold one are rebuilt (edit.h), the
 * callee's blocks appended, the rest of the calling block becomes a
 * continuation block whose parameters are the returned values.  The next
 * round sees the calls of the copies.  A round only renames the operands
 * (Editor::rename): the function is not canonical until the last round, when
 * canon puts it in order once, so that a chain of small callees does not
 * pay for the whole caller again at each level.
 *
 * Exceptions (SPEC-vir.md 8.8).  At an invoke the callee's calls become
 * invokes of the same landing pad, so a callee that has landing pads of its
 * own stays a call there (its `resume` would have to reach the caller's
 * pad).  At a call nothing in the caller catches what leaves the callee, so
 * the callee's pads are copied as they are.
 */
#include "vir-internal.h"
#include "vir/alias.h"
#include "vir/block-frequency.h"
#include "vir/edit.h"
#include "vir/inline.h"
#include "vir/pass.h"
#include "vir/integer-fold.h"
#include "pass/kept-addresses.h"

#include <algorithm>
#include "common/keep-extremum.h"
#include "common/hash-table.h"
#include "common/scoped-cleanup.h"
#include "common/vector.h"
#include "common/span.h"
#include <array>
#include <optional>
#include <stdlib.h>

namespace vir
{
namespace
{

/* a callee's shape: whether it can be copied at all */
struct Shape {
    bool usable = false;
    bool pads = false;    /* invokes, landing pads or resumes of its own */
    bool resumes = false; /* a resume that has no selector */
    bool tails = false;   /* musttail calls of its own */
    bool filters = false; /* a landing pad with a filter */
};

/* whether a clause of the landing pad's list at extra offset `at` is a
   filter */
bool has_filter(const vir::Function *g, uint32_t at)
{
    for (uint32_t i = 0; i < g->extra[at + 1]; i++)
        if (g->extra[at + 2 + i] & vir::LANDINGPAD_FILTER)
            return true;
    return false;
}

/* `always`: g is always_inline.  Its frame and those above it are then the caller's, and so is the
   return address, as clang's; of another function only its own frame is */
Shape shape_of(const vir::Function *g, bool always)
{
    Shape s;
    if (g->flags &
        (vir::VirFunctionFlagVariadic | vir::VirFunctionFlagNoreturn))
        return s;
    for (uint32_t k = 0; k < g->slot_count; k++)
        if (g->slot[k].flags & vir::VirSlotFlagParam)
            return s;
    for (uint32_t i = 1; i < g->insn_count; i++) {
        const vir::Insn &in = g->insns[i];
        switch (in.op) {
        case vir::Op::Labeladdr:
        case vir::Op::Ibr:
        case vir::Op::VaStart:
        case vir::Op::VaArg:
        case vir::Op::
            Alloca: /* (a stacksave alone is a read of the stack pointer) */
        case vir::Op::Stackrestore:
        case vir::Op::Setjmp:
        case vir::Op::Longjmp:
            return s;
        case vir::Op::Retaddr:
            if (!always)
                return s;
            break;
        case vir::Op::Frameaddr:
            /* its own frame is the caller's then, as in clang and GCC; a level above it is another one */
            if (in.a && !always)
                return s;
            break;
        case vir::Op::Landingpad:
            s.filters = s.filters || has_filter(g, in.a);
            s.pads = true;
            break;
        case vir::Op::Resume:
            s.resumes = true;
            [[fallthrough]];
        case vir::Op::Invoke:
        case vir::Op::Unwind:
            s.pads = true;
            break;
        case vir::Op::Call:
            if (in.flags & vir::VirInsnFlagCallMusttail)
                s.tails = true;
            break;
        default:
            if (in.op >= vir::Op::TargetFirst)
                return s;
        }
        if (in.op == vir::Op::Call || in.op == vir::Op::Invoke ||
            in.op == vir::Op::Asm || in.op == vir::Op::Asmgoto ||
            in.op == vir::Op::Ret || in.op == vir::Op::Br ||
            in.op == vir::Op::Switch || in.op == vir::Op::Landingpad ||
            in.op == vir::Op::Data)
            continue;
        /* any other list of extra words is not copied */
        for (uint8_t kind : vir::opcode_info(in.op).operand_kinds)
            if (kind == vir::VirOperandKindExt ||
                kind == vir::VirOperandKindSig ||
                kind == vir::VirOperandKindGrp ||
                kind == vir::VirOperandKindTpl)
                return s;
    }
    s.usable = true;
    return s;
}

/* the words of the signature at extra offset at */
uint32_t signature_length(const uint32_t *extra, uint32_t at)
{
    return 3 + 2 * vir::signature_group_count(extra[at]);
}

/* the most pieces a result has (SPEC-vir.md 9.1) */
constexpr uint32_t RESULT_PIECE_MAX = 8;

struct Site {
    uint32_t insn{};
    const vir::Function *callee{};
    /* filled while splicing */
    uint32_t *values = nullptr; /* callee value -> caller value */
    uint32_t result_count = 0;
    std::array<vir::Type, RESULT_PIECE_MAX> result_types = {};
    /* ... and those the call gives: Void where nothing asks for the piece */
    std::array<vir::Type, RESULT_PIECE_MAX> wanted_types = {};
    std::array<uint32_t, RESULT_PIECE_MAX> results = {};
};

/* the `proj`s of each call of f with several results: a list is found once for all the calls */
class CallResults
{
  public:
    explicit CallResults(const vir::Function *of) : f(of)
    {
    }
    ~CallResults()
    {
        free(links);
    }
    CallResults(const CallResults &) = delete;
    CallResults &operator=(const CallResults &) = delete;
    /* the first `proj` of call, and the one after `proj`; 0: none */
    uint32_t first(uint32_t call)
    {
        if (!links)
            find();
        return links[call];
    }
    uint32_t after(uint32_t proj) const
    {
        return links[f->insn_count + proj];
    }

  private:
    void find()
    {
        links = static_cast<uint32_t *>(
            calloc(2 * size_t{f->insn_count}, sizeof(uint32_t)));
        if (!links)
            common::out_of_memory();
        for (const vir::Block &block : f->blocks_range())
            for (uint32_t i = block.first; i < block.first + block.insn_count;
                 i++) {
                const vir::Insn &in = f->insns[i];
                if (in.op != vir::Op::Proj)
                    continue;
                links[f->insn_count + i] = links[in.a];
                links[in.a] = i;
            }
    }

    const vir::Function *f;
    uint32_t *links = nullptr;
};

/* a value of one type can be had as the other's by a conversion of no bits: a front end may pass pointers as integers */
bool is_same_word(vir::Type x, vir::Type y)
{
    return x == y || (x == vir::Type::I64 && y == vir::Type::Ptr) ||
           (x == vir::Type::Ptr && y == vir::Type::I64);
}

/* the call's signature passes what the callee's expects: the same, but for a value in one integer register, whose
   alignment says nothing (front ends write different ones) and which as an argument may be a larger
   one, as C's calls through a declaration without parameters have it (an `int` for a `char`, which the callee
   narrows) */
bool signature_fits(const uint32_t *call, const uint32_t *callee,
                    uint32_t words)
{
    for (uint32_t k = 0; k < words; k++) {
        if (call[k] == callee[k])
            continue;
        /* (the header, then two words of each group, the result's first) */
        const bool is_size = k >= 2 && k % 2 == 0;
        if (!is_size || call[k - 1] != callee[k - 1] ||
            vir::group_kind(call[k - 1]) != vir::VirGroupReg ||
            vir::group_piece_count(call[k - 1]) != 1 ||
            vir::group_class(call[k - 1], 0) != vir::VirClassInt)
            return false;
        const uint32_t given = vir::group_size(call[k]);
        const uint32_t expected = vir::group_size(callee[k]);
        const bool is_result = k == 2;
        if (given < expected || (is_result && given != expected))
            return false;
    }
    return true;
}

/* whether the call at s.insn matches s.callee: the same signature, and
   values of the types its parameters and returns have (is_same_word); sets the results */
bool site_matches(const vir::Function *f, CallResults &projections, Site &s)
{
    const vir::Function *g = s.callee;
    uint32_t i = s.insn;
    const vir::Insn &call = f->insns[i];
    uint32_t words = signature_length(f->extra, call.b);
    if (words != signature_length(g->extra, g->signature) ||
        !signature_fits(&f->extra[call.b], &g->extra[g->signature], words))
        return false;
    std::array<vir::Type, RESULT_PIECE_MAX> returned = {};
    uint32_t returned_count = 0;
    bool returns = false;
    for (uint32_t k = 1; k < g->insn_count; k++) {
        const vir::Insn &in = g->insns[k];
        if (in.op == vir::Op::Param) {
            uint32_t value = call_argument(f, call, in.a, in.b);
            const uint32_t *sig = &f->extra[call.b];
            bool memory =
                in.a == vir::GROUP_RESULT ||
                vir::group_kind(sig[3 + 2 * in.a]) == vir::VirGroupMem;
            if (!memory && !is_same_word(f->insns[value].type, in.type))
                return false;
        }
        if (in.op != vir::Op::Ret)
            continue;
        uint32_t n = g->extra[in.c];
        if (n > RESULT_PIECE_MAX || (returns && n != returned_count))
            return false;
        for (uint32_t p = 0; p < n; p++) {
            vir::Type t = g->insns[g->extra[in.c + 1 + p]].type;
            if (returns && !is_same_word(returned[p], t))
                return false;
            if (!returns)
                returned[p] = t;
        }
        returns = true;
        returned_count = n;
    }
    if (!returns)
        return false;
    if (call.type == vir::Type::Void)
        return true;
    if (call.type != vir::Type::Multi) {
        s.result_count = 1;
        s.result_types[0] = returned[0];
        s.wanted_types[0] = call.type;
        return returned_count == 1 && is_same_word(returned[0], call.type);
    }
    for (uint32_t k = projections.first(i); k; k = projections.after(k)) {
        const vir::Insn &in = f->insns[k];
        if (in.b >= returned_count || !is_same_word(returned[in.b], in.type) ||
            (s.wanted_types[in.b] != vir::Type::Void &&
             s.wanted_types[in.b] != in.type))
            return false;
        s.wanted_types[in.b] = in.type;
    }
    s.result_count = returned_count;
    for (uint32_t p = 0; p < returned_count; p++)
        s.result_types[p] = returned[p];
    return true;
}

/* whether argument group `group` of the call is passed as bytes in memory */
bool group_in_memory(const vir::Function *f, const vir::Insn &call,
                     uint32_t group)
{
    return group != vir::GROUP_RESULT &&
           vir::group_kind(f->extra[call.b + 3 + 2 * group]) ==
               vir::VirGroupMem;
}

/* ... and has to be copied: the callee may write its parameter, which the
   caller still has, but for an object it gave away */
bool group_is_copied(const vir::Function *f, const vir::Insn &call,
                     uint32_t group)
{
    return group_in_memory(f, call, group) &&
           !(vir::group_flags(f->extra[call.b + 3 + 2 * group]) &
             vir::GROUP_SCALABLE);
}

/* the end of the places f's slots propose (SPEC-vir.md 6.8) */
int64_t slot_places_end(const vir::Function *f)
{
    int64_t end = 0;
    for (uint32_t k = 0; k < f->slot_count; k++)
        if (f->slot[k].hint != INT64_MIN)
            common::keep_max(end, f->slot[k].hint +
                                      static_cast<int64_t>(f->slot[k].size));
    return end;
}

/* The places in f of a copy's slots, behind those of f's own: another copy's
   may be the same, as no call is made while another is, and a slot is dead
   where its function returns.  At their distances in the callee, those that
   have no place there one after the other. */
class CopiedSlots
{
  public:
    CopiedSlots(const vir::Function *g, int64_t base)
        : base(static_cast<int64_t>(
              valign_up(static_cast<uint64_t>(base), place_align))),
          end(this->base + slot_places_end(g))
    {
    }
    int64_t place(const vir::Slot &slot)
    {
        /* (such a slot has storage of its own) */
        if (slot.align > place_align ||
            (slot.hint < 0 && slot.hint != INT64_MIN))
            return INT64_MIN;
        if (slot.hint != INT64_MIN)
            return base + slot.hint;
        return place(slot.size, slot.align);
    }
    int64_t place(uint64_t size, uint32_t align)
    {
        if (align > place_align || size > INT32_MAX)
            return INT64_MIN;
        const auto at = static_cast<int64_t>(
            valign_up(static_cast<uint64_t>(end), std::max(align, 1u)));
        end = at + static_cast<int64_t>(size);
        return at;
    }

  private:
    static constexpr uint32_t place_align = 64;
    int64_t base;
    int64_t end;
};

/* the callee's constants and slots made in f, and the callee's own copy of
   each argument passed in memory (before the editor: it maps every value
   there is when it starts) */
void site_prepare(vir::Function *f, Site &s, int64_t base)
{
    const vir::Function *g = s.callee;
    const vir::Insn call = f->insns[s.insn];
    uint32_t slot_base = f->slot_count;
    CopiedSlots places(g, base);
    for (uint32_t k = 0; k < g->slot_count; k++)
        vir::slot_add(f, g->slot[k].size, g->slot[k].align,
                      g->slot[k].flags &
                          ~static_cast<uint32_t>(vir::VirSlotFlagExposed),
                      places.place(g->slot[k]));
    for (uint32_t k = 1; k < g->constant_count; k++) {
        vir::Insn c = g->insns[k];
        if (c.op == vir::Op::Slotaddr)
            c.a += slot_base;
        s.values[k] = vir::constant_add(f, c.op, c.type, c.a, c.b, c.c);
    }
    for (uint32_t k = g->constant_count; k < g->insn_count; k++) {
        const vir::Insn &in = g->insns[k];
        if (in.op != vir::Op::Param)
            continue;
        if (!group_is_copied(f, call, in.a)) {
            s.values[k] = call_argument(f, call, in.a, in.b);
            continue;
        }
        uint32_t w1 = f->extra[call.b + 4 + 2 * in.a];
        const vir::Insn &passed = f->insns[call_argument(f, call, in.a, 0)];
        uint32_t holds = 0;
        if (passed.op == vir::Op::Slotaddr)
            holds = f->slot[passed.a].flags &
                    (vir::VirSlotFlagBuffer | vir::VirSlotFlagArray);
        uint32_t slot = vir::slot_add(
            f, vir::group_size(w1), 1u << vir::group_align_log2(w1), holds,
            places.place(vir::group_size(w1), 1u << vir::group_align_log2(w1)));
        s.values[k] =
            vir::constant_add(f, vir::Op::Slotaddr, vir::Type::Ptr, slot, 0, 0);
        s.values[g->insn_count + k] = vir::constant_add(
            f, vir::Op::Iconst, vir::Type::I64, 0, vir::group_size(w1), 0);
    }
}

uint32_t invoke_pad(const vir::Function *f, const vir::Insn &invoke)
{
    return f->extra[invoke.c + 2 + f->extra[invoke.c]];
}

/* An invoke's landing pad as a copy with pads of its own needs it, whose exceptions go on to it
 * by a jump:
 *
 *     b7 lpad:                                b8(v5:ptr, v6:i32):
 *       v1:multi = landingpad cleanup catch @T    ... (what the pad did)
 *       v2:ptr = proj v1, 0
 *       v3:i32 = proj v1, 1
 *       br b8(v2, v3)
 */
struct OuterPad {
    uint32_t clauses = 0; /* the landingpad's list */
    uint32_t goes_on =
        vir::BLOCK_NONE; /* the block behind it; none: not of this form */
};

OuterPad outer_pad_of(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const uint32_t first = k.first;
    if (k.insn_count != 4)
        return {};
    const vir::Insn &pad = f->insns[first], &exception = f->insns[first + 1],
                    &selector = f->insns[first + 2], &br = f->insns[first + 3];
    if (pad.op != vir::Op::Landingpad || exception.op != vir::Op::Proj ||
        exception.a != first || exception.b != 0 ||
        selector.op != vir::Op::Proj || selector.a != first ||
        selector.b != 1 || br.op != vir::Op::Br ||
        f->blocks[br.a].parameter_count != 2 || f->extra[br.c] != first + 1 ||
        f->extra[br.c + 1] != first + 2)
        return {};
    return {.clauses = pad.a, .goes_on = br.a};
}

/* the clauses of a pad at `inner` of g, then those of the pad around the copy: the exception is
   looked for in both when it is thrown.  Nothing passes a pad that catches everything */
uint32_t clauses_join(vir::Function *f, const vir::Function *g, uint32_t inner,
                      uint32_t outer)
{
    const uint32_t count = g->extra[inner + 1];
    bool catches_all = false;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t clause = g->extra[inner + 2 + i];
        catches_all = catches_all || !clause;
        if (clause & vir::LANDINGPAD_FILTER)
            i += clause & ~vir::LANDINGPAD_FILTER;
    }
    if (catches_all)
        return vir::extra_add(f, &g->extra[inner], 2 + count);
    const uint32_t outer_count = f->extra[outer + 1];
    const std::array<uint32_t, 2> head = {g->extra[inner] | f->extra[outer],
                                          count + outer_count};
    const uint32_t list = vir::extra_add(f, head.data(), 2);
    vir::extra_add(f, &g->extra[inner + 2], count);
    /* (by index: the words may move as they grow) */
    for (uint32_t i = 0; i < outer_count && !vir::is_failed(); i++) {
        const uint32_t clause = f->extra[outer + 2 + i];
        vir::extra_add(f, &clause, 1);
    }
    return list;
}

/* whether a call in a copy at an invoke has to become one */
bool may_unwind(const vir::Insn &in)
{
    return in.op == vir::Op::Call &&
           !(in.flags & (vir::VirInsnFlagCallPure | vir::VirInsnFlagCallConst));
}

/* which functions' copies a call is from, one inside the other: a call that is from a copy of g has none of g made for
   it, or two functions that call each other would be copied in turn until the caller is full (LLVM's inline history).
   A copied call is known by its signature's list, which it alone has and canon leaves where it is */
class Histories
{
  public:
    /* the calls copied for call `from` of symbol are from this */
    uint32_t add(const vir::Insn &from, uint32_t symbol)
    {
        copies.push_back({.symbol = symbol, .outer = of(from)});
        return copies.size();
    }
    void note(const vir::Insn &call, uint32_t history)
    {
        calls[call.b] = history;
    }
    /* the copies of symbol that call is in */
    uint32_t count(const vir::Insn &call, uint32_t symbol) const
    {
        uint32_t n = 0;
        for (uint32_t at = of(call); at; at = copies[at - 1].outer)
            n += uint32_t{copies[at - 1].symbol == symbol};
        return n;
    }

    Histories() = default;
    Histories(const Histories &) = delete;
    Histories &operator=(const Histories &) = delete;
    ~Histories()
    {
        copies.release();
        calls.release();
    }

  private:
    struct Copy {
        uint32_t symbol = 0;
        uint32_t outer = 0; /* the copy that it is in (+1), 0 none */
    };
    uint32_t of(const vir::Insn &call) const
    {
        const auto found = calls.find(call.b);
        if (found == calls.end())
            return 0;
        return found->second;
    }

    common::vector<Copy> copies;
    common::unordered_map<uint32_t, uint32_t> calls;
};

struct Splicer {
    vir::Function *f;
    vir::Editor &edit;
    CopyLocations *locations;
    Histories &histories;

    uint32_t extra(const uint32_t *w, uint32_t n)
    {
        return vir::extra_add(f, w, n);
    }

    void branch(uint32_t target, const uint32_t *values, uint32_t n,
                uint32_t at)
    {
        uint32_t list = 0;
        if (n)
            list = extra(values, n);
        edit.insert({.op = vir::Op::Br,
                     .type = vir::Type::Void,
                     .flags = 0,
                     .a = target,
                     .b = 0,
                     .c = list},
                    at);
    }

    /* value as type, which is the same word */
    uint32_t converted(uint32_t value, vir::Type from, vir::Type to,
                       uint32_t at)
    {
        if (from == to || to == vir::Type::Void)
            return value;
        vir::Op op = vir::Op::I2p;
        if (to == vir::Type::I64)
            op = vir::Op::P2i;
        return edit.insert({.op = op, .type = to, .a = value}, at);
    }

    /* the callee's blocks in place of the call at s.insn; the continuation
       block, which takes the results, is left open */
    void splice(Site &s, uint16_t block_flags, uint32_t *ids);
};

/* ids: scratch of the callee's block count */
void Splicer::splice(Site &s, uint16_t block_flags, uint32_t *ids)
{
    const vir::Function *g = s.callee;
    const vir::Insn call = f->insns[s.insn];
    const uint32_t history = histories.add(call, f->insns[call.a].a);
    bool invoke = call.op == vir::Op::Invoke;
    uint32_t normal = 0, unwind = 0;
    if (invoke) {
        uint32_t n = f->extra[call.c];
        normal = f->extra[call.c + 1 + n];
        unwind = f->extra[call.c + 2 + n];
    }
    OuterPad outer;
    if (invoke)
        outer = outer_pad_of(f, unwind);
    for (uint32_t k = g->constant_count; k < g->insn_count; k++) {
        const vir::Insn &in = g->insns[k];
        if (in.op != vir::Op::Param)
            continue;
        if (!group_is_copied(f, call, in.a)) {
            /* (the constants made for the copy may have moved the call's own words, not its operands) */
            const vir::Type given =
                f->insns[call_argument(f, call, in.a, in.b)].type;
            s.values[k] = converted(s.values[k], given, in.type, s.insn);
            continue;
        }
        uint32_t align = vir::group_align_log2(f->extra[call.b + 4 + 2 * in.a]);
        edit.insert({.op = vir::Op::Memcpy,
                     .type = vir::Type::Void,
                     .flags = static_cast<uint16_t>(align << 4 | align << 8),
                     .a = s.values[k],
                     .b = call_argument(f, call, in.a, 0),
                     .c = s.values[g->insn_count + k]},
                    s.insn);
    }

    /* the ids of the copies: a call made an invoke ends its block */
    uint32_t next_block = f->block_count;
    for (uint32_t b = 0; b < g->block_count; b++) {
        const vir::Block &k = g->blocks[b];
        ids[b] = next_block++;
        for (uint32_t q = k.first; invoke && q < k.first + k.insn_count; q++)
            if (may_unwind(g->insns[q]))
                next_block++;
    }
    uint32_t after = next_block;
    branch(ids[0], nullptr, 0, s.insn);
    /* ... and of their values, so that an operand may name a later one */
    uint32_t next = f->insn_count;
    for (uint32_t b = 0; b < g->block_count; b++) {
        const vir::Block &k = g->blocks[b];
        for (uint32_t q = k.first; q < k.first + k.insn_count; q++)
            if (g->insns[q].op != vir::Op::Param &&
                g->insns[q].op != vir::Op::Nop)
                s.values[q] = next++;
    }

    if (locations)
        locations->begin(f->insns[f->insns[s.insn].a].a,
                         edit.location_of(s.insn));
    uint32_t run = 0; /* the callee's location that q is behind */
    uint32_t location = edit.location_of(s.insn);
    for (uint32_t b = 0; b < g->block_count; b++) {
        const vir::Block &k = g->blocks[b];
        auto flags = static_cast<uint16_t>(
            k.flags | (block_flags & vir::VirBlockFlagCold));
        edit.block_add(flags);
        uint32_t open = ids[b];
        for (uint32_t q = k.first; q < k.first + k.insn_count; q++) {
            const vir::Insn &from = g->insns[q];
            while (run < g->location_count && g->locations[run].first <= q) {
                const uint32_t own = g->locations[run++].source_location;
                if (locations)
                    location = locations->location(own);
                else if (own)
                    location = own;
            }
            if (from.op == vir::Op::Param || from.op == vir::Op::Nop)
                continue;
            if (from.op == vir::Op::Ret) {
                std::array<uint32_t, RESULT_PIECE_MAX> values = {};
                for (uint32_t p = 0; p < s.result_count; p++) {
                    const uint32_t v = g->extra[from.c + 1 + p];
                    values[p] = converted(s.values[v], g->insns[v].type,
                                          s.result_types[p], s.insn);
                }
                branch(after, values.data(), s.result_count, s.insn);
                continue;
            }
            if (from.op == vir::Op::Unwind && invoke) {
                const std::array<uint32_t, 2> values = {s.values[from.a],
                                                        s.values[from.b]};
                branch(outer.goes_on, values.data(), 2, s.insn);
                continue;
            }
            vir::Insn in = from;
            uint8_t mask = vir::operand_field_masks[std::to_underlying(in.op)];
            std::array<uint32_t *, 3> fields = {&in.a, &in.b, &in.c};
            for (uint32_t i = 0; i < 3; i++) {
                if (mask & (1u << i))
                    *fields[i] = s.values[*fields[i]];
                if (mask & (8u << i))
                    *fields[i] = ids[*fields[i]];
            }
            switch (from.op) {
            case vir::Op::Br: {
                uint32_t n = g->blocks[from.a].parameter_count;
                uint32_t list = f->extra_count;
                for (uint32_t p = 0; p < n; p++) {
                    uint32_t v = s.values[g->extra[from.c + p]];
                    extra(&v, 1);
                }
                in.c = list;
                break;
            }
            case vir::Op::Switch: {
                uint32_t n = g->extra[from.c];
                uint32_t stride = vir::switch_stride(g->insns[from.a].type);
                uint32_t list = extra(&g->extra[from.c], 1 + n * stride);
                /* (extra_add failed: list is not the copy) */
                for (uint32_t c = 0; !vir::is_failed() && c < n; c++) {
                    uint32_t &target = f->extra[list + stride * (c + 1)];
                    target = ids[target];
                }
                in.c = list;
                break;
            }
            case vir::Op::Vshuffle:
                in.c = extra(&g->extra[from.c], 4);
                break;
            case vir::Op::Vconst:
                in.a = extra(&g->extra[from.a], vir::type_size(from.type) / 4);
                break;
            case vir::Op::Data:
                in.a = extra(&g->extra[from.a], 1 + g->extra[from.a]);
                break;
            case vir::Op::Landingpad:
                if (invoke)
                    in.a = clauses_join(f, g, from.a, outer.clauses);
                else
                    in.a = extra(&g->extra[from.a], 2 + g->extra[from.a + 1]);
                break;
            case vir::Op::Asm:
            case vir::Op::Asmgoto: {
                /* [outputs, inputs, output descriptors, (descriptor, value)
                   per input, two words of clobbered registers]: the values
                   are the callee's */
                uint32_t no = g->extra[from.b], ni = g->extra[from.b + 1];
                in.b = extra(&g->extra[from.b], 4 + no + 2 * ni);
                for (uint32_t p = 0; !vir::is_failed() && p < ni; p++) {
                    uint32_t &value = f->extra[in.b + 3 + no + 2 * p];
                    value = s.values[value];
                }
                if (in.op == vir::Op::Asm)
                    break;
                /* [labels, the block behind it, a block per label] */
                const uint32_t targets = 1 + g->extra[from.c];
                in.c = extra(&g->extra[from.c], 1 + targets);
                for (uint32_t t = 1; !vir::is_failed() && t <= targets; t++)
                    f->extra[in.c + t] = ids[f->extra[in.c + t]];
                break;
            }
            case vir::Op::Call:
            case vir::Op::Invoke: {
                /* (a musttail call copied into a caller that does not tail
                   call the callee: an ordinary call, the frame the caller's) */
                if (!(f->insns[s.insn].flags & vir::VirInsnFlagCallMusttail))
                    in.flags &=
                        static_cast<uint16_t>(~vir::VirInsnFlagCallMusttail);
                in.b = extra(&g->extra[from.b],
                             signature_length(g->extra, from.b));
                histories.note(in, history);
                uint32_t n = g->extra[from.c];
                in.c = extra(&g->extra[from.c], n + 1);
                for (uint32_t p = 0; !vir::is_failed() && p < n; p++)
                    f->extra[in.c + 1 + p] = s.values[f->extra[in.c + 1 + p]];
                if (from.op == vir::Op::Invoke) {
                    uint32_t to = ids[g->extra[from.c + 1 + n]];
                    uint32_t pad = ids[g->extra[from.c + 2 + n]];
                    extra(&to, 1);
                    extra(&pad, 1);
                } else if (invoke && may_unwind(from)) {
                    in.op = vir::Op::Invoke;
                    uint32_t to = ++open;
                    extra(&to, 1);
                    extra(&unwind, 1);
                    edit.append(in, location);
                    edit.block_add(
                        static_cast<uint16_t>(flags & vir::VirBlockFlagCold));
                    continue;
                }
                break;
            }
            default:
                break;
            }
            edit.append(in, location);
        }
    }

    edit.block_add(static_cast<uint16_t>(block_flags & vir::VirBlockFlagCold));
    for (uint32_t p = 0; p < s.result_count; p++)
        s.results[p] = edit.insert({.op = vir::Op::Bparam,
                                    .type = s.result_types[p],
                                    .flags = 0,
                                    .a = 0,
                                    .b = 0,
                                    .c = 0},
                                   s.insn);
    for (uint32_t p = 0; p < s.result_count; p++)
        s.results[p] = converted(s.results[p], s.result_types[p],
                                 s.wanted_types[p], s.insn);
    if (invoke)
        branch(normal, nullptr, 0, s.insn);
}

/* the calls of f to replace, in block order */
/* g calls symbol */
bool calls_symbol(const vir::Function *g, uint32_t symbol)
{
    for (uint32_t i = g->constant_count; i < g->insn_count; i++) {
        const vir::Insn &in = g->insns[i];
        if (vir::op_is_call(in.op) && g->insns[in.a].op == vir::Op::Symaddr &&
            g->insns[in.a].a == symbol)
            return true;
    }
    return false;
}

/* g's instructions with those of the callees it would inline in turn (a copy of g in a caller
   brings them all, as LLVM's bottom-up sizes), `budget` calls deep and wide at most.
   Past `most` it is not counted on: the caller has no room for it */
uint32_t expanded_size(const vir::Function *g, const vir::InlineHost &host,
                       uint32_t depth, uint32_t most, uint32_t *budget)
{
    uint32_t size = g->insn_count;

    if (!depth)
        return size;
    for (uint32_t i = g->constant_count;
         i < g->insn_count && *budget && size <= most; i++) {
        const vir::Insn &in = g->insns[i];

        if (!vir::op_is_call(in.op) || g->insns[in.a].op != vir::Op::Symaddr ||
            g->insns[in.a].b || g->insns[in.a].c)
            continue;
        const vir::Function *h =
            host.callee(host.context, g->insns[in.a].a, nullptr);

        if (!h || h == g)
            continue;
        --*budget;
        size += expanded_size(h, host, depth - 1, most - size, budget);
    }
    return size;
}

/* a caller that is full still takes a callee about the size of the call: none of it may be left
   (a class of one operation on constants, Adobe-C++/simple_types_constant_folding), or it saves the call most
   of the time (CPython's PyStackRef_CLOSE, which each operation of its interpreter ends with).  With what
   it brings, as for any */
constexpr uint32_t SMALL_CALLEE_MAX = 32, SMALL_CALLER_FACTOR = 4;

/* what expanded_size said of the callees asked for last: the calls of one caller, and its rounds,
   are of the same few */
class ExpandedSizes
{
  public:
    explicit ExpandedSizes(const vir::InlineHost &of) : host(of)
    {
    }
    bool fits(const vir::Function *g, uint32_t room)
    {
        constexpr uint32_t depth = 32, calls = 4096;
        Entry &e = entries[(std::bit_cast<uintptr_t>(g) >> 4) % entries.size()];
        /* (a size above its `room` was not counted to the end) */
        if (e.callee != g || (e.size > e.room && room > e.room)) {
            uint32_t budget = calls;
            e = {.callee = g,
                 .size = expanded_size(g, host, depth, room, &budget),
                 .room = room};
        }
        return e.size <= room;
    }

  private:
    struct Entry {
        const vir::Function *callee = nullptr;
        uint32_t size = 0, room = 0;
    };
    static constexpr size_t entry_count = 256;

    const vir::InlineHost &host;
    std::array<Entry, entry_count> entries{};
};

/* What inlining adds to the frame of a function that calls itself, which each level of the recursion
   pays for: a dispatcher with the locals of all it dispatches to runs out of stack (clang's
   StmtVisitor over a deep expression).  LLVM's limit (recursive-inline-max-stacksize), here for all
   the copies together */
class RecursiveFrame
{
  public:
    explicit RecursiveFrame(const vir::InlineHost &of) : host(of)
    {
    }
    void round_begin()
    {
        recursive.reset();
    }
    bool fits(const vir::Function *f, const vir::Function *g)
    {
        uint64_t size = objects_size(g);
        return !size || taken + size <= most || !is_recursive(f);
    }
    void add(const vir::Function *g)
    {
        taken += objects_size(g);
    }

  private:
    static constexpr uint64_t most = 1024;
    /* a slot of up to this size is taken for a value that promotion finds */
    static constexpr uint64_t value_size = 16;

    static uint64_t objects_size(const vir::Function *g)
    {
        uint64_t size = 0;
        for (uint32_t k = 0; k < g->slot_count; k++)
            if (g->slot[k].size > value_size)
                size += g->slot[k].size;
        return size;
    }
    /* f calls itself, or does when a function it calls is inlined */
    bool is_recursive(const vir::Function *f)
    {
        if (recursive)
            return *recursive;
        recursive = calls_symbol(f, host.symbol);
        for (uint32_t i = f->constant_count; i < f->insn_count && !*recursive;
             i++) {
            const vir::Insn &in = f->insns[i];
            if (!vir::op_is_call(in.op) ||
                f->insns[in.a].op != vir::Op::Symaddr)
                continue;
            const vir::Function *g =
                host.callee(host.context, f->insns[in.a].a, nullptr);
            recursive = g && calls_symbol(g, host.symbol);
        }
        return *recursive;
    }

    const vir::InlineHost &host;
    uint64_t taken = 0;
    std::optional<bool> recursive;
};

/* a call that runs on fewer than every so manyth call of its function is cold, as LLVM's
   cold-callsite-rel-freq of 2 percent.  V8's HeapVisitor::Visit is a switch over 200 kinds of object whose
   arms each call a loop over its slots */
constexpr uint64_t COLD_SITE_FACTOR = 50;
/* ... and one that runs this many times for each is hot, as its hot-callsite-rel-freq */
constexpr uint64_t HOT_SITE_FACTOR = 60;

uint32_t sites_find(vir::Function *f, const vir::InlineHost &host,
                    ExpandedSizes &sizes, RecursiveFrame &frame,
                    const Histories &histories, Site *sites, uint32_t max)
{
    CallResults projections(f);
    /* (the instructions the function has once canon has dropped the dead
       ranges and the nops of the rounds before) */
    uint32_t count = 0, size = f->constant_count;
    for (const vir::Block &block : f->blocks_range())
        for (uint32_t i = block.first; i < block.first + block.insn_count; i++)
            if (f->insns[i].op != vir::Op::Nop)
                size++;
    /* a function has one personality: the caller's, else the first
       accepted callee's */
    bool has_personality = f->flags & vir::VirFunctionFlagEh;
    uint32_t personality = f->personality;
    /* (estimated for the first call of a known function: most functions have none) */
    common::AutoFree<uint64_t> frequency = nullptr;
    uint64_t caller_time = 0;
    for (uint32_t b = 0; b < f->block_count && count < max; b++)
        for (uint32_t i = f->blocks[b].first;
             i < f->blocks[b].first + f->blocks[b].insn_count && count < max;
             i++) {
            const vir::Insn &in = f->insns[i];
            if (!vir::op_is_call(in.op) ||
                (in.flags & vir::VirInsnFlagCallNoreturn) ||
                f->insns[in.a].op != vir::Op::Symaddr || f->insns[in.a].b ||
                f->insns[in.a].c)
                continue;
            if (!frequency) {
                frequency = static_cast<uint64_t *>(
                    malloc(f->block_count * sizeof(uint64_t)));
                if (!frequency)
                    common::out_of_memory();
                if (!vir::block_frequencies(f, frequency))
                    return 0;
                caller_time = vir::expected_time(f, frequency);
            }
            const vir::CallSite asked = {
                .f = f,
                .insn = i,
                .cold = (f->blocks[b].flags & vir::VirBlockFlagCold) != 0 ||
                        frequency[b] <
                            vir::BLOCK_FREQUENCY_ENTRY / COLD_SITE_FACTOR,
                .hot = frequency[b] >=
                       vir::BLOCK_FREQUENCY_ENTRY * HOT_SITE_FACTOR,
                .frequency = frequency[b],
                .caller_time = caller_time};
            const vir::Function *g =
                host.callee(host.context, f->insns[in.a].a, &asked);
            if (!g)
                continue;
            /* (an always_inline call is left only where the function would grow
               without end: it is a wrapper that its caller's speed counts on) */
            const bool always =
                host.always && host.always(host.context, f->insns[in.a].a);
            if (!always && !frame.fits(f, g))
                continue;
            uint32_t most = host.caller_max;
            if (always || (host.only_call &&
                           host.only_call(host.context, f->insns[in.a].a)))
                most = host.caller_always_max;
            if ((size > most || !sizes.fits(g, most - size)) &&
                (size > SMALL_CALLER_FACTOR * host.caller_max ||
                 !sizes.fits(g, SMALL_CALLEE_MAX)))
                continue;
            /* (f's own calls of itself: the host says how deep) */
            const bool is_own = f->insns[in.a].a == host.symbol;
            if (is_own && size + g->insn_count > host.own_max)
                continue;
            uint32_t copies_most = 1;
            if (is_own)
                copies_most = host.own_depth;
            if (histories.count(in, f->insns[in.a].a) >= copies_most)
                continue;
            Shape shape = shape_of(g, always);
            /* (a filter is the last clause of its pad: none of the pad
               around the copy could follow it) */
            if (!shape.usable ||
                ((shape.resumes || shape.filters) &&
                 in.op == vir::Op::Invoke) ||
                (shape.pads && in.op == vir::Op::Invoke &&
                 outer_pad_of(f, invoke_pad(f, in)).goes_on == vir::BLOCK_NONE))
                continue;
            if ((shape.tails || (in.flags & vir::VirInsnFlagCallMusttail)) &&
                !always)
                continue;
            constexpr uint32_t environment = vir::VirFunctionFlagNofp |
                                             vir::VirFunctionFlagFenv |
                                             vir::VirFunctionFlagNullinvalid;
            if ((g->flags ^ f->flags) & environment)
                continue;
            if ((g->flags & vir::VirFunctionFlagEh) && has_personality &&
                g->personality != personality)
                continue;
            Site site = {.insn = i, .callee = g};
            if (!site_matches(f, projections, site))
                continue;
            if (g->flags & vir::VirFunctionFlagEh) {
                has_personality = true;
                personality = g->personality;
            }
            size += g->insn_count;
            frame.add(g);
            sites[count++] = site;
        }
    return count;
}

/* what the only store to each slot of f writes: 0 for a slot of another kind (none, several or
   narrower stores, an address that is used for more than whole loads and stores) */
void single_stores_find(vir::Function *f, uint32_t *stored)
{
    constexpr uint32_t several = UINT32_MAX;

    for (const vir::Block &block : f->blocks_range())
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            vir::Insn in = f->insns[i];
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (const uint32_t *p = vir::operand_iterator_next(&it)) {
                uint32_t slot = 0;
                int64_t offset = 0;
                if (!vir::alias::slot_address(f, *p, &slot, &offset))
                    continue;
                const bool whole =
                    !offset && vir::insn_width_log2(in.flags) == 3 &&
                    !(in.flags & vir::VirInsnFlagVol) && p == &in.a;
                if (whole && in.op == vir::Op::Load)
                    continue;
                if (whole && in.op == vir::Op::Store && !stored[slot])
                    stored[slot] = in.b;
                else
                    stored[slot] = several;
            }
        }
    /* (a parameter in memory is written by the caller) */
    for (uint32_t k = 0; k < f->slot_count; k++)
        if (stored[k] == several || (f->slot[k].flags & vir::VirSlotFlagParam))
            stored[k] = 0;
}

/* a call through a variable that is only ever one function's address is a call of the function:
   a callee passed as an argument, once the function it is passed to is a copy here (a row's
   blend function in Skia's A8 blitter), whose parameters are slots until `promote` */
void called_variables_resolve(vir::Function *f)
{
    bool through_variable = false;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        through_variable =
            through_variable || (vir::op_is_call(f->insns[i].op) &&
                                 f->insns[f->insns[i].a].op == vir::Op::Load);
    if (!through_variable || !f->slot_count)
        return;
    common::AutoFree stored =
        static_cast<uint32_t *>(calloc(f->slot_count, sizeof(uint32_t)));
    if (!stored)
        common::out_of_memory();
    single_stores_find(f, stored);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        if (!vir::op_is_call(f->insns[i].op))
            continue;
        uint32_t target = f->insns[i].a;
        /* (from one copy's parameter to the next one's) */
        for (uint32_t hop = 0; hop < 8; hop++) {
            uint32_t slot = 0;
            int64_t offset = 0;
            if (f->insns[target].op != vir::Op::Load ||
                !vir::alias::slot_address(f, f->insns[target].a, &slot,
                                          &offset) ||
                !stored[slot])
                break;
            target = stored[slot];
        }
        if (f->insns[target].op == vir::Op::Symaddr)
            f->insns[i].a = target;
    }
}

/* the pads of f's invokes of functions that have pads themselves take outer_pad_of's form */
void outer_pads_split(vir::Function *f, const vir::InlineHost &host)
{
    if (!(f->flags & vir::VirFunctionFlagEh))
        return;
    const uint32_t old_blocks = f->block_count;
    common::AutoFree asked = static_cast<uint8_t *>(calloc(old_blocks, 1));
    if (!asked)
        common::out_of_memory();
    bool any = false;
    for (const vir::Block &block : f->blocks_range())
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &in = f->insns[i];
            if (in.op != vir::Op::Invoke ||
                (in.flags & vir::VirInsnFlagCallNoreturn) ||
                f->insns[in.a].op != vir::Op::Symaddr)
                continue;
            const uint32_t pad = invoke_pad(f, in);
            if (asked[pad] || outer_pad_of(f, pad).goes_on != vir::BLOCK_NONE)
                continue;
            const vir::CallSite site = {.f = f, .insn = i};
            const vir::Function *g =
                host.callee(host.context, f->insns[in.a].a, &site);
            if (!g)
                continue;
            const Shape shape = shape_of(g, false);
            if (!shape.usable || !shape.pads || shape.resumes)
                continue;
            asked[pad] = 1;
            any = true;
        }
    if (!any)
        return;
    vir::Editor edit(f);
    for (uint32_t b = 0; b < old_blocks; b++) {
        if (!asked[b])
            continue;
        const vir::Block block = f->blocks[b];
        const uint32_t end = block.first + block.insn_count;
        uint32_t pad = block.first;
        while (f->insns[pad].op != vir::Op::Landingpad)
            pad++; /* (behind nops) */
        edit.block_restart(b);
        const uint32_t lands = edit.copy(pad);
        std::array<uint32_t, 2> values = {};
        std::array<vir::Type, 2> types = {vir::Type::Ptr, vir::Type::I32};
        for (uint32_t p = 0; p < 2; p++)
            values[p] = edit.insert(
                {.op = vir::Op::Proj, .type = types[p], .a = lands, .b = p},
                pad);
        const uint32_t list = vir::extra_add(f, values.data(), 2);
        edit.insert({.op = vir::Op::Br,
                     .type = vir::Type::Void,
                     .a = f->block_count,
                     .c = list},
                    pad);
        edit.block_add(static_cast<uint16_t>(
            block.flags & ~static_cast<uint32_t>(vir::VirBlockFlagLpad)));
        for (uint32_t p = 0; p < 2; p++)
            values[p] =
                edit.insert({.op = vir::Op::Bparam, .type = types[p]}, pad);
        for (uint32_t q = pad + 1; q < end; q++) {
            const vir::Insn in = f->insns[q];
            if (in.op == vir::Op::Proj && in.a == pad) {
                edit.replace(q, values[in.b]);
                f->insns[q].op = vir::Op::Nop;
            } else {
                edit.copy(q);
            }
        }
    }
    edit.rename();
}

/* the calls of functions that never return are noreturn ones: what is behind them goes, with the
   blocks only they lead to.  An UNREACHABLE() in a function of its own, V8's
   TypedElementsAccessor<...>::FromScalar for the types a kind of element cannot have.  How many */
uint32_t calls_end(vir::Function *f, const vir::InlineHost &host)
{
    uint32_t made = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        vir::Block &block = f->blocks[b];
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            vir::Insn &in = f->insns[i];
            if (in.op != vir::Op::Call ||
                (in.flags & (vir::VirInsnFlagCallNoreturn |
                             vir::VirInsnFlagCallMusttail)) ||
                f->insns[in.a].op != vir::Op::Symaddr || f->insns[in.a].b ||
                f->insns[in.a].c ||
                !host.never_returns(host.context, f->insns[in.a].a))
                continue;
            in.flags |= vir::VirInsnFlagCallNoreturn;
            for (uint32_t k = i + 1; k < block.first + block.insn_count; k++)
                f->insns[k] = {.op = vir::Op::Nop, .type = vir::Type::Void};
            block.insn_count = i + 2 - block.first;
            f->insns[i + 1] = {.op = vir::Op::Trap, .type = vir::Type::Void};
            made++;
            break;
        }
    }
    return made;
}

/* a call of f may be inlined still: before the function is put in order for another round */
bool has_site(const vir::Function *f, const vir::InlineHost &host)
{
    for (const vir::Block &block : f->blocks_range())
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &in = f->insns[i];
            if (!vir::op_is_call(in.op) ||
                f->insns[in.a].op != vir::Op::Symaddr)
                continue;
            const vir::CallSite site = {.f = f, .insn = i};
            if (host.callee(host.context, f->insns[in.a].a, &site))
                return true;
        }
    return false;
}

/* one round: the calls it inlined */
uint32_t round_run(vir::Function *f, const vir::InlineHost &host,
                   ExpandedSizes &sizes, RecursiveFrame &frame,
                   Histories &histories)
{
    constexpr uint32_t SITE_MAX = 512;
    auto *sites = static_cast<Site *>(malloc(SITE_MAX * sizeof(Site)));
    if (!sites)
        common::out_of_memory();
    called_variables_resolve(f);
    outer_pads_split(f, host);
    uint32_t count =
        sites_find(f, host, sizes, frame, histories, sites, SITE_MAX);
    if (!count) {
        free(sites);
        return 0;
    }
    size_t words = 0;
    uint32_t block_max = 0;
    for (uint32_t i = 0; i < count; i++) {
        words += 2ul * sites[i].callee->insn_count;
        common::keep_max(block_max, sites[i].callee->block_count);
    }
    auto *values = static_cast<uint32_t *>(calloc(words + block_max, 4));
    if (!values)
        common::out_of_memory();
    uint32_t *ids = values + words;
    const uint32_t old_blocks = f->block_count, old_insns = f->insn_count;
    /* by the call's number: its site's, from 1 */
    common::AutoFree site_at =
        static_cast<uint32_t *>(calloc(old_insns, sizeof(uint32_t)));
    if (!site_at)
        common::out_of_memory();
    for (uint32_t i = 0; i < count; i++)
        site_at[sites[i].insn] = i + 1;
    /* the constants go into a block nothing reaches, which canon drops */
    vir::block_add(f, 0);
    const int64_t places = slot_places_end(f);
    size_t at = 0;
    for (uint32_t i = 0; i < count; i++) {
        sites[i].values = values + at;
        at += 2ul * sites[i].callee->insn_count;
        site_prepare(f, sites[i], places);
        if (sites[i].callee->flags & vir::VirFunctionFlagEh) {
            f->flags |= vir::VirFunctionFlagEh;
            f->personality = sites[i].callee->personality;
        }
    }
    vir::insn_add(f, vir::Op::Trap, vir::Type::Void, 0, 0, 0, 0);
    f->flags &= ~static_cast<uint32_t>(vir::VirFunctionFlagExposure);
    {
        vir::Editor edit(f);
        Splicer splicer = {.f = f,
                           .edit = edit,
                           .locations = host.locations,
                           .histories = histories};
        uint32_t next = 0;
        for (uint32_t b = 0; b < old_blocks && next < count; b++) {
            vir::Block block = f->blocks[b];
            if (sites[next].insn < block.first ||
                sites[next].insn >= block.first + block.insn_count)
                continue;
            edit.block_restart(b);
            for (uint32_t q = block.first; q < block.first + block.insn_count;
                 q++) {
                if (next < count && sites[next].insn == q)
                    splicer.splice(sites[next++], block.flags, ids);
                else
                    edit.copy(q);
            }
        }
        /* a call's value is the continuation's parameter */
        for (uint32_t i = 0; i < count; i++)
            if (sites[i].result_count &&
                f->insns[sites[i].insn].type != vir::Type::Multi)
                edit.replace(sites[i].insn, sites[i].results[0]);
        for (const vir::Block &block : f->blocks_range())
            for (uint32_t i = block.first; i < block.first + block.insn_count;
                 i++) {
                vir::Insn &in = f->insns[i];
                if (in.op != vir::Op::Proj)
                    continue;
                if (in.a >= old_insns || !site_at[in.a])
                    continue;
                const Site &site = sites[site_at[in.a] - 1];
                if (in.b < site.result_count) {
                    edit.replace(i, site.results[in.b]);
                    in.op = vir::Op::Nop;
                }
            }
        edit.rename();
    }
    free(values);
    free(sites);
    return count;
}

} // namespace

/* whether address v is in a slot of g at a constant offset */
static bool slot_address(const vir::Function *g, uint32_t v)
{
    if (g->insns[v].op == vir::Op::Ptradd &&
        g->insns[g->insns[v].b].op == vir::Op::Iconst)
        v = g->insns[v].a;
    return g->insns[v].op == vir::Op::Slotaddr;
}

namespace
{

/* parameters, jumps, returns, the conversions of width and what reads and writes g's own slots:
   the lanes of an intrinsic's parameters and compound literals, which the passes remove */
bool leaves_nothing(const vir::Function *g, uint32_t i)
{
    const vir::Insn &in = g->insns[i];
    if (in.op == vir::Op::Param || in.op == vir::Op::Bparam ||
        in.op == vir::Op::Br || in.op == vir::Op::Ret ||
        in.op == vir::Op::Nop || in.op == vir::Op::Trunc ||
        in.op == vir::Op::Ext)
        return true;
    /* (the end of the block of a call that does not return) */
    if (in.op == vir::Op::Trap)
        return vir::op_is_call(g->insns[i - 1].op) &&
               (g->insns[i - 1].flags & vir::VirInsnFlagCallNoreturn);
    uint32_t address = in.a;
    if (in.op == vir::Op::Ptradd)
        address = i;
    return (in.op == vir::Op::Load || in.op == vir::Op::Store ||
            in.op == vir::Op::Ptradd) &&
           slot_address(g, address);
}

/* the select of a minimum or maximum: one instruction with its compare */
bool is_extremum(const vir::Function *g, const vir::Insn &in)
{
    const vir::Insn &test = g->insns[in.a];
    return test.op == vir::Op::Icmp && ((test.a == in.b && test.b == in.c) ||
                                        (test.a == in.c && test.b == in.b));
}

/* the constant added to an address's index: the access's displacement */
bool is_displacement(const vir::Function *g, const vir::Insn &address)
{
    if (address.op != vir::Op::Ptradd)
        return false;
    uint32_t index = address.b;
    while (g->insns[index].op == vir::Op::Ext ||
           g->insns[index].op == vir::Op::Mul)
        index = g->insns[index].a;
    return g->insns[index].op == vir::Op::Add &&
           g->insns[index].b < g->constant_count;
}

/* an address and its index's scale (the access's own operand), the same bits as another type (an address as a
   number too), a
   vector's low lane as a float, the select of a minimum */
bool is_free(const vir::Function *g, const vir::Insn &in)
{
    if (in.op == vir::Op::Ptradd)
        return true;
    int64_t scale = 0;
    if (in.op == vir::Op::Mul && in.type == vir::Type::I64 &&
        vir::alias::integer_constant(g, in.b, &scale))
        return scale == 2 || scale == 4 || scale == 8;
    if (in.op == vir::Op::Select)
        return is_extremum(g, in);
    if (in.op == vir::Op::Vextract)
        return !in.b &&
               (in.type == vir::Type::F32 || in.type == vir::Type::F64);
    return in.op == vir::Op::Bitcast || in.op == vir::Op::Symaddr ||
           in.op == vir::Op::P2i || in.op == vir::Op::I2p;
}

constexpr uint32_t CALL_COST = 5;

/* what a switch is besides one instruction: its table's entries and the jump through it, or the compares of a
   search (LLVM's CallAnalyzer::visitSwitchInst).  Neighbours that go to one block are one case */
uint32_t switch_cost(const vir::Function *g, const vir::Insn &in)
{
    constexpr uint32_t TABLE_JUMP_COST = 4, COMPARED_IN_ROW_MAX = 3;
    uint64_t low = 0, span = 0;
    if (vir::switch_is_dense(g, &in, &low, &span))
        return static_cast<uint32_t>(span) + TABLE_JUMP_COST;
    uint32_t groups = 0;
    vir::SwitchCase before = {};
    for (uint32_t k = 0; k < vir::switch_count(g, &in); k++) {
        const vir::SwitchCase one = vir::switch_case_get(g, &in, k);
        if (!k || one.block != before.block || one.lo != before.hi + 1)
            groups++;
        before = one;
    }
    if (groups <= COMPARED_IN_ROW_MAX)
        return 2 * groups - 1;
    return 2 * (groups + groups / 2 - 1);
}

/* the loads and stores in g of the caller's variables whose addresses the call passes, values in a
   copy; none of an address that g uses for more */
uint32_t site_accesses(const vir::CallSite &site, const vir::Function *g)
{
    constexpr uint32_t ADDRESS_MAX = 32;
    const vir::Function *f = site.f;
    const vir::Insn &call = f->insns[site.insn];
    std::array<uint32_t, ADDRESS_MAX> accesses = {};
    uint32_t addresses = 0;

    if (signature_length(f->extra, call.b) !=
        signature_length(g->extra, g->signature))
        return 0;
    /* by value of g: the address it is of, from 1 */
    common::AutoFree of = static_cast<uint8_t *>(calloc(g->insn_count, 1));
    if (!of)
        common::out_of_memory();
    for (uint32_t i = g->constant_count; i < g->insn_count; i++) {
        const vir::Insn &in = g->insns[i];
        if (in.op == vir::Op::Param) {
            if (in.type == vir::Type::Ptr && addresses < ADDRESS_MAX &&
                (group_in_memory(f, call, in.a) ||
                 slot_address(f, call_argument(f, call, in.a, in.b))))
                of[i] = static_cast<uint8_t>(++addresses);
            continue;
        }
        if (!addresses)
            continue;
        if (in.op == vir::Op::Ptradd && in.b < g->constant_count) {
            of[i] = of[in.a];
            continue;
        }
        const bool accesses_memory =
            in.op == vir::Op::Load || in.op == vir::Op::Store;
        /* (only read) */
        vir::OperandIterator it =
            vir::operand_iterator(const_cast<vir::Function *>(g),
                                  const_cast<vir::Insn *>(&in), false);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));) {
            if (!of[*p])
                continue;
            uint32_t &count = accesses[of[*p] - 1U];
            if (!accesses_memory || p != &in.a ||
                in.flags & vir::VirInsnFlagVol)
                count = UINT32_MAX;
            else if (count != UINT32_MAX)
                count++;
        }
    }
    uint32_t saved = 0;
    for (const uint32_t count : accesses)
        if (count != UINT32_MAX)
            saved += count;
    return saved;
}

} // namespace

uint64_t expected_time(const vir::Function *g, const uint64_t *frequency)
{
    uint64_t time = 0;
    for (uint32_t b = 0; b < g->block_count; b++) {
        const vir::Block &block = g->blocks[b];
        uint64_t once = 0;
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &in = g->insns[i];
            if (leaves_nothing(g, i) || is_free(g, in))
                continue;
            once += TIME_ONE;
            if (vir::op_is_call(in.op))
                once += CALL_TIME - TIME_ONE;
        }
        /* (a loop of loops: far above what any limit asks) */
        constexpr uint64_t ROUNDS_MAX = uint64_t{1} << 40;
        time += once * std::min(frequency[b], ROUNDS_MAX) /
                vir::BLOCK_FREQUENCY_ENTRY;
    }
    return time;
}

uint32_t inline_cost(const vir::Function *g)
{
    uint32_t cost = 0;
    for (uint32_t i = g->constant_count; i < g->insn_count; i++) {
        if (leaves_nothing(g, i))
            continue;
        cost++;
        if (vir::op_is_call(g->insns[i].op))
            cost += CALL_COST - 1;
        if (g->insns[i].op == vir::Op::Switch)
            cost += switch_cost(g, g->insns[i]);
    }
    return cost;
}

namespace
{

/* what the constants a call passes leave of its callee (LLVM's CallAnalyzer): the values they make known, and
   the blocks that are still reached.  One walk over the blocks in their order: a loop's parameters and a join's
   are not known */
class SiteConstants
{
  public:
    /* parked: the arguments that parked_value finds are constants too */
    SiteConstants(const vir::CallSite &site, const vir::Function *g,
                  bool parked)
        : g(g)
    {
        const vir::Function *f = site.f;
        const vir::Insn &call = f->insns[site.insn];

        if (signature_length(f->extra, call.b) !=
            signature_length(g->extra, g->signature))
            return;
        const vir::Block &entry = g->blocks[0];
        for (uint32_t i = entry.first; i < entry.first + entry.insn_count;
             i++) {
            const vir::Insn &in = g->insns[i];
            int64_t value = 0;
            if (in.op != vir::Op::Param || in.a == vir::GROUP_RESULT ||
                group_in_memory(f, call, in.a))
                continue;
            uint32_t argument = call_argument(f, call, in.a, in.b);
            if (parked)
                argument = parked_value(f, argument);
            if (!vir::alias::signed_constant(f, argument, &value))
                continue;
            if (!known) {
                known = static_cast<uint8_t *>(calloc(g->insn_count, 1));
                values = static_cast<int64_t *>(
                    malloc(g->insn_count * sizeof(int64_t)));
                reached = static_cast<uint8_t *>(calloc(g->block_count, 1));
                if (!known || !values || !reached)
                    common::out_of_memory();
            }
            known[i] = 1;
            values[i] = value;
        }
        if (!known)
            return;
        reached[0] = 1;
        for (uint32_t b = 0; b < g->block_count; b++)
            if (reached[b])
                walk(b);
    }
    bool reaches(uint32_t block) const
    {
        return !reached || reached[block];
    }
    bool knows_any() const
    {
        return known;
    }
    /* insn i is a constant in the copy, or a branch that goes one way */
    bool is_known(uint32_t i) const
    {
        return known && known[i];
    }

  private:
    /* What v, an argument, was stored as: a front end may park each argument in a slot until the call, and the
       caller is not optimized yet.  Read for an estimate alone, so nothing is asked of what is between */
    static uint32_t parked_value(const vir::Function *f, uint32_t v)
    {
        constexpr uint32_t DISTANCE_MAX = 64;
        const vir::Insn &load = f->insns[v];
        if (load.op != vir::Op::Load ||
            f->insns[load.a].op != vir::Op::Slotaddr)
            return v;
        const uint32_t end =
            std::max(f->constant_count, v - std::min(v, DISTANCE_MAX));
        for (uint32_t i = v; i-- > end;) {
            const vir::Insn &in = f->insns[i];
            if (in.op == vir::Op::Store && in.a == load.a &&
                vir::insn_width_log2(in.flags) ==
                    vir::insn_width_log2(load.flags))
                return in.b;
        }
        return v;
    }
    bool constant(uint32_t v, int64_t *value) const
    {
        if (!known[v])
            return vir::alias::signed_constant(g, v, value);
        *value = values[v];
        return true;
    }
    void walk(uint32_t b)
    {
        const vir::Block &block = g->blocks[b];
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &in = g->insns[i];
            const uint32_t operands = vir::integer_operands(in);
            int64_t a = 0, k = 0;
            if (in.op == vir::Op::Select) {
                if (constant(in.a, &a) &&
                    constant(static_cast<int32_t>(a) ? in.b : in.c, &values[i]))
                    known[i] = 1;
            } else if (in.op == vir::Op::Isconst) {
                values[i] = known[i] = constant(in.a, &a);
            } else if ((operands || in.op == vir::Op::Icmp ||
                        in.op == vir::Op::Ext || in.op == vir::Op::Trunc) &&
                       constant(in.a, &a) &&
                       ((operands != 2 && in.op != vir::Op::Icmp) ||
                        constant(in.b, &k)) &&
                       vir::constant_fold(g, in, a, k, &values[i])) {
                known[i] = 1;
            }
        }
        const uint32_t last = vir::block_terminator(g, b);
        const vir::Insn &out = g->insns[last];
        int64_t value = 0;
        if (out.op == vir::Op::Brif && constant(out.a, &value)) {
            known[last] = 1;
            reached[static_cast<int32_t>(value) ? out.b : out.c] = 1;
            return;
        }
        if (out.op == vir::Op::Switch && constant(out.a, &value)) {
            known[last] = 1;
            reached[vir::switch_target(g, &out, static_cast<uint64_t>(value))] =
                1;
            return;
        }
        vir::Insn copy = out;
        vir::OperandIterator it =
            vir::operand_iterator(const_cast<vir::Function *>(g), &copy, true);
        while (const uint32_t *to = vir::operand_iterator_next(&it))
            reached[*to] = 1;
    }

    const vir::Function *g;
    common::AutoFree<uint8_t> known = nullptr, reached = nullptr;
    common::AutoFree<int64_t> values = nullptr;
};

uint32_t optimized_cost(const vir::Function *g, const vir::CallSite *site,
                        const SiteConstants *constants)
{
    /* (what the copy saves: the call and its arguments' moves) */
    uint32_t cost = 0, count = 0, vectors = 0, saved = CALL_COST;
    uint32_t blocks = 0;
    for (uint32_t b = 0; b < g->block_count; b++) {
        const vir::Block &block = g->blocks[b];
        if (constants && !constants->reaches(b))
            continue;
        blocks++;
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &in = g->insns[i];
            if (in.op == vir::Op::Param || is_displacement(g, in))
                saved++;
            if (leaves_nothing(g, i) || is_free(g, in) ||
                (constants && constants->is_known(i)))
                continue;
            cost++;
            count++;
            if (vir::op_is_call(in.op))
                cost += CALL_COST - 1 + g->extra[in.c];
            if (in.op == vir::Op::Switch)
                cost += switch_cost(g, in);
            if (vir::type_is_vector(in.type) || in.op == vir::Op::Vextract)
                vectors++;
        }
    }
    if (site)
        saved += site_accesses(*site, g);
    cost -= std::min(cost, saved);
    uint32_t threshold = 100;
    if (blocks == 1)
        threshold += 50;
    if (vectors > count / 2)
        threshold += 150;
    else if (vectors > count / 10)
        threshold += 75;
    return static_cast<uint32_t>(uint64_t{cost} * 100 / threshold);
}

} // namespace

uint32_t inline_optimized_cost(const vir::Function *g,
                               const vir::CallSite *site)
{
    if (!site)
        return optimized_cost(g, nullptr, nullptr);
    /* (a parked constant counts where it leaves about what the call takes: counted everywhere, V8's largest files
       grow by two percent) */
    constexpr uint32_t PARKED_COST_MAX = 9;
    const SiteConstants parked(*site, g, true);
    const uint32_t cost = optimized_cost(g, site, &parked);
    /* (what is a constant is one where the parked ones are too: none there, and the answer is the same) */
    if (cost <= PARKED_COST_MAX || !parked.knows_any())
        return cost;
    const SiteConstants constants(*site, g, false);
    return optimized_cost(g, site, &constants);
}

void unwinds_resume(vir::Function *f)
{
    for (const vir::Block &block : f->blocks_range()) {
        if (!block.insn_count)
            continue;
        vir::Insn &last = f->insns[block.first + block.insn_count - 1];
        if (last.op != vir::Op::Unwind)
            continue;
        const uint32_t selector = last.b;
        last.op = vir::Op::Resume;
        last.b = 0;
        /* (as the front end builds it: right before, for this alone) */
        if (selector + 1 == block.first + block.insn_count - 1 &&
            f->insns[selector].op == vir::Op::Load)
            f->insns[selector] =
                vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
    }
}

/* what the places of f's slots are moved by a multiple of: each slot stays as aligned as it was */
static uint64_t places_align(const vir::Function *f)
{
    uint64_t align = 64;
    for (uint32_t k = 0; k < f->slot_count; k++)
        common::keep_max(align, uint64_t{f->slot[k].align});
    return align;
}

void slot_places_share(vir::Function *f)
{
    const uint64_t place_align = places_align(f);
    int64_t lowest = 0;
    for (uint32_t k = 0; k < f->slot_count; k++)
        if (f->slot[k].hint != INT64_MIN)
            lowest = std::min(lowest, f->slot[k].hint);
    lowest = -static_cast<int64_t>(
        valign_up(static_cast<uint64_t>(-lowest), place_align));
    for (uint32_t k = 0; k < f->slot_count; k++)
        if (f->slot[k].hint != INT64_MIN)
            f->slot[k].hint -= lowest;
    slot_places_pack(f);
}

void slot_places_pack(vir::Function *f)
{
    const auto place_align = static_cast<int64_t>(places_align(f));
    common::Owned<common::vector<uint32_t>> placed;
    common::Owned<common::vector<uint8_t>> used;
    used.resize(f->slot_count);
    for (uint32_t k = 1; k < f->constant_count; k++)
        if (f->insns[k].op == vir::Op::Slotaddr)
            used[f->insns[k].a] = 1;
    for (uint32_t k = 0; k < f->slot_count; k++) {
        vir::Slot &slot = f->slot[k];
        /* (one at a negative offset has storage of its own) */
        if (slot.hint == INT64_MIN || slot.hint < 0)
            continue;
        if (used[k])
            placed.push_back(k);
        else
            slot.hint = INT64_MIN;
    }
    std::sort(placed.begin(), placed.end(), [f](uint32_t x, uint32_t y) {
        if (f->slot[x].hint != f->slot[y].hint)
            return f->slot[x].hint < f->slot[y].hint;
        return x < y;
    });
    int64_t end = 0, new_end = 0, moved = 0;
    for (uint32_t k : placed) {
        vir::Slot &slot = f->slot[k];
        const int64_t hint = slot.hint;
        if (hint >= end) { /* overlaps none before it */
            /* (at the same distance from an aligned address) */
            const auto start = static_cast<int64_t>(
                valign_up(static_cast<uint64_t>(new_end),
                          static_cast<uint64_t>(place_align)));
            moved = start + hint % place_align - hint;
        }
        slot.hint = hint + moved;
        common::keep_max(end, hint + static_cast<int64_t>(slot.size));
        common::keep_max(new_end, slot.hint + static_cast<int64_t>(slot.size));
    }
}

bool never_returns(const vir::Function *g)
{
    for (uint32_t b = 0; b < g->block_count; b++) {
        const vir::Op last = g->insns[vir::block_terminator(g, b)].op;
        if (last == vir::Op::Ret || last == vir::Op::Ibr)
            return false;
    }
    return g->block_count != 0;
}

/* some block jumps to itself or to one before it */
static bool has_loop(vir::Function *f)
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        vir::OperandIterator it = vir::operand_iterator(
            f, &f->insns[vir::block_terminator(f, b)], true);
        for (const uint32_t *to = nullptr;
             (to = vir::operand_iterator_next(&it));)
            if (*to <= b)
                return true;
    }
    return false;
}

/* f's calls of itself are a tenth of its expected time or more: what its loops do is not faster in a copy, which is
   only larger (a quicksort was 4% slower) */
static bool own_calls_matter(vir::Function *f, uint32_t symbol)
{
    if (!calls_symbol(f, symbol))
        return false;
    common::AutoFree frequency =
        static_cast<uint64_t *>(malloc(f->block_count * sizeof(uint64_t)));
    if (!frequency)
        common::out_of_memory();
    if (!vir::block_frequencies(f, frequency))
        return false;
    constexpr uint64_t FREQUENCY_MAX = uint64_t{1} << 40;
    uint64_t calls = 0;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = f->blocks[b].first;
             i < f->blocks[b].first + f->blocks[b].insn_count; i++) {
            const vir::Insn &in = f->insns[i];
            if (vir::op_is_call(in.op) &&
                f->insns[in.a].op == vir::Op::Symaddr &&
                f->insns[in.a].a == symbol)
                calls += std::min(frequency[b], FREQUENCY_MAX);
        }
    return calls * vir::CALL_TIME / vir::BLOCK_FREQUENCY_ENTRY * 10 >=
           vir::expected_time(f, frequency);
}

uint32_t inline_calls(vir::Function *f, const vir::InlineHost &host)
{
    uint32_t made = 0;
    vir::InlineHost chosen = host;
    if (host.own_depth && !own_calls_matter(f, host.symbol))
        chosen.own_depth = 0;
    ExpandedSizes sizes(host);
    RecursiveFrame frame(host);
    Histories histories;
    slot_places_pack(f);
    for (uint32_t r = 0; r < host.rounds && !vir::is_failed(); r++) {
        frame.round_begin();
        if (host.never_returns && calls_end(f, host) && !vir::canon(f)) {
            vir::context_get()->fail = true;
            break;
        }
        uint32_t n = round_run(f, chosen, sizes, frame, histories);
        if (!n)
            break;
        made += n;
        /* (block_frequencies reads the blocks in their order, and a loop as a range of them: what follows one
           counted as in it, 32 times as often, when its way out was in front of its body. */
        if (!has_site(f, host))
            break;
        if (!vir::canon(f) ||
            (has_loop(f) && !vir::blocks_reverse_postorder(f)))
            vir::context_get()->fail = true;
    }
    if (made && !vir::is_failed() && !vir::canon(f))
        vir::context_get()->fail = true;
    return made;
}

} // namespace vir
