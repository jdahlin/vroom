/*
 * fill-loops (from -O1): a loop that stores one repeated byte to consecutive addresses is a call of
 * memset in front of it, one that copies consecutive elements to memory that is no other's a call
 * of memcpy, as clang's loop-idiom.
 *
 *     b1: br b2(v0)                                b1: v5 = icmp.ne v0, v1;  brif v5, b8, b9
 *     b2(v2:ptr):                                  b8: v6 = psub v1, v0
 *       v3 = icmp.ne v2, v1                  =>        call @memset (v0, 0, v6);  br b2(v0)
 *       brif v3, b3, b4                            b9: br b2(v0)
 *     b3: store.4 v2, 0:i32                        b2, b3: as they were, without the store
 *       v4 = ptradd v2, 4;  br b2(v4)
 *
 * The library stores 32 bytes and more at a time (Shootout/sieve, a std::vector's zeros).  The
 * loop goes too when it did no more (delete-loops, behind this).
 *
 * The loop has no loop inside and is left from one block: from its header, whose test is on a
 * parameter that moves by a constant, or from one behind the store that tests what the parameter is
 * in the next round (`do ... while (++i <= 256)`), when the first round is one that this test
 * would let run, both numbers constant.  The store runs in every round and not in the header in front
 * of its test, and no other access of the loop may touch its bytes.  Nothing is done where the library's functions may not be called
 * (-ffreestanding, -fno-builtin) or the function is itself one of them.
 */
#include <array>
#include <utility>

#include "../vir-internal.h"
#include "library-calls.h"
#include "natural-loop.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t LOOP_BLOCKS = 16, ACCESSES = 32, ADDRESS_DEPTH = 8;
constexpr uint32_t NO_HOME = VIR_BLOCK_NONE;

/* the objects that an address may be in: slots, symbols, new memory, parameters */
struct Objects {
    std::array<uint32_t, 8> root = {};
    uint32_t count = 0;
    bool all_known = true;
};

/* the loop is left when `x <stay> bound` fails, x a header parameter, `step` more each round;
   at_end: the test is of the next round's x */
struct Rounds {
    bool at_end = false;
    uint32_t parameter = 0, start = 0, bound = 0;
    int64_t step = 0;
    vir::IntCondition stay = vir::IntCondition::Eq;
    vir::Type type = vir::Type::Void;
};

struct ValueRange {
    uint32_t first = 0, end = 0;
};

struct Fill {
    uint32_t store = 0, load = 0; /* load: 0 for a memset */
    uint32_t bytes = 0;           /* of one round */
    bool downwards = false;
};

class FillLoops
{
  public:
    FillLoops(vir::Function *function, const vir::PassContext *context)
        : f(function), ctx(context)
    {
    }
    bool find();
    bool apply();

  private:
    bool is_inside(uint32_t v) const
    {
        for (uint32_t i = 0; i < count; i++)
            if (v >= body[i].first && v < body[i].end)
                return true;
        return false;
    }
    bool is_header_parameter(uint32_t v) const
    {
        const vir::Block &k = f->blocks[header];
        return v >= k.first && v < k.first + k.parameter_count;
    }
    uint32_t at_entry(uint32_t parameter) const
    {
        return f->extra[entry_arguments + parameter - f->blocks[header].first];
    }
    uint32_t next_round(uint32_t parameter) const
    {
        const vir::Insn &br = f->insns[vir::block_terminator(f, latch)];
        return f->extra[br.c + parameter - f->blocks[header].first];
    }
    void to_header(vir::Editor &ed, uint32_t terminator) const;
    bool shape_find();
    bool rounds_find();
    bool advance(uint32_t parameter, int64_t *step, uint32_t *flags) const;
    bool narrow_is_linear(const vir::Insn &extension) const;
    bool stride(uint32_t v, int64_t *step, uint32_t depth) const;
    bool accesses_find();
    bool fill_find();
    bool fill_fits(uint32_t store);
    bool is_one_byte(uint32_t v, uint32_t bytes) const;
    bool others_are_apart(uint32_t address, uint32_t tag, bool written) const;
    void objects_collect(uint32_t v, Objects *to, uint32_t depth) const;
    bool are_apart(uint32_t a, uint32_t b) const;
    bool are_two_objects(uint32_t a, uint32_t b) const;
    bool is_new_memory(uint32_t v) const;

    uint32_t emit(vir::Editor &ed, vir::Op op, vir::Type type, uint32_t a,
                  uint32_t b = 0, uint32_t c = 0, uint16_t flags = 0) const
    {
        return ed.insert(
            vir::Insn{
                .op = op, .type = type, .flags = flags, .a = a, .b = b, .c = c},
            fill.store);
    }
    uint32_t number(vir::Editor &ed, uint64_t k) const
    {
        return emit(ed, vir::Op::Iconst, vir::Type::I64, 0,
                    static_cast<uint32_t>(k), static_cast<uint32_t>(k >> 32));
    }
    uint32_t at_start(vir::Editor &ed, uint32_t v) const;
    uint32_t length(vir::Editor &ed) const;
    uint32_t first_address(vir::Editor &ed, uint32_t of, uint32_t size) const;
    void call(vir::Editor &ed) const;

    vir::Function *f;
    const vir::PassContext *ctx;
    vir::LoopFinder loop;
    /* per value: its block, NO_HOME a constant (the editor takes the array) */
    uint32_t *home = nullptr;
    uint32_t header = 0, before = 0, latch = 0, count = 0;
    uint32_t leaves = 0; /* the block with the way out */
    std::array<ValueRange, LOOP_BLOCKS> body = {}; /* of each block */
    uint32_t entry_arguments = 0; /* extra: what `before` gives the header */
    Rounds rounds;
    std::array<uint32_t, ACCESSES> access = {};
    uint32_t access_count = 0;
    Fill fill;
    uint32_t callee = vir::NO_LIBRARY_SYMBOL;
};

/* the loop of `header`: one latch, one block with an exit, which every round goes through */
bool FillLoops::shape_find()
{
    count = loop.find(header, &before);
    if (!count || count > LOOP_BLOCKS ||
        !loop_is_innermost(loop, header, count) ||
        !loop_is_plain(f, loop, count))
        return false;
    entry_arguments = f->insns[vir::block_terminator(f, before)].c;
    const vir::Block &k = f->blocks[header];
    uint32_t latches = 0;
    for (uint32_t j = 0; j < k.predecessor_count; j++) {
        const uint32_t p = f->extra[k.predecessor_first + j];
        if (loop.in_loop[p] == loop.stamp) {
            latch = p;
            latches++;
        }
    }
    if (latches != 1 ||
        f->insns[vir::block_terminator(f, latch)].op != vir::Op::Br)
        return false;
    leaves = NO_HOME;
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block &in_loop = f->blocks[loop.queue[i]];
        const uint32_t t = vir::block_terminator(f, loop.queue[i]);
        vir::OperandIterator it = {};
        uint32_t targets = 0;

        body[i] = {.first = in_loop.first,
                   .end = in_loop.first + in_loop.insn_count};

        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        while (const uint32_t *to = vir::operand_iterator_next(&it)) {
            targets++;
            if (loop.in_loop[*to] == loop.stamp)
                continue;
            if (leaves != NO_HOME)
                return false;
            leaves = loop.queue[i];
        }
        if (!targets)
            return false;
    }
    return leaves != NO_HOME && vir::block_dominates(f, leaves, latch);
}

/* what the latch adds to a parameter of the header, a constant */
bool FillLoops::advance(uint32_t parameter, int64_t *step,
                        uint32_t *flags) const
{
    const vir::Insn &next = f->insns[next_round(parameter)];

    *flags = next.flags;
    if ((next.op != vir::Op::Add && next.op != vir::Op::Ptradd &&
         next.op != vir::Op::Sub) ||
        next.a != parameter || !vir::alias::integer_constant(f, next.b, step) ||
        *step == INT64_MIN)
        return false;
    if (next.op == vir::Op::Sub) {
        *step = -*step;
        /* (of x - k, not of x + -k) */
        *flags &= ~static_cast<uint32_t>(vir::VirInsnFlagNuw);
    }
    return true;
}

bool FillLoops::rounds_find()
{
    using enum vir::IntCondition;
    const vir::Insn &branch = f->insns[vir::block_terminator(f, leaves)];
    if (branch.op != vir::Op::Brif)
        return false;
    const bool body_is_true = loop.in_loop[branch.b] == loop.stamp;
    if (body_is_true == (loop.in_loop[branch.c] == loop.stamp))
        return false;
    const vir::Insn &compare = f->insns[branch.a];
    if (compare.op != vir::Op::Icmp || is_inside(compare.b))
        return false;
    const vir::Block &k = f->blocks[header];
    uint32_t x = compare.a, flags = 0;
    rounds.at_end = !is_header_parameter(x);
    for (uint32_t i = 0; i < k.parameter_count && rounds.at_end; i++)
        if (next_round(k.first + i) == compare.a)
            x = k.first + i;
    if (!is_header_parameter(x) || (!rounds.at_end && leaves != header) ||
        !advance(x, &rounds.step, &flags))
        return false;
    rounds.parameter = x;
    rounds.start = at_entry(x);
    rounds.bound = compare.b;
    rounds.type = f->insns[x].type;
    rounds.stay = vir::int_condition(&compare);
    if (!body_is_true)
        rounds.stay = vir::int_condition_inverted(rounds.stay);
    int64_t start = 0, bound = 0;
    if (rounds.at_end &&
        (!vir::alias::integer_constant(f, rounds.start, &start) ||
         !vir::alias::integer_constant(f, rounds.bound, &bound) ||
         !vir::compare_constants(static_cast<uint32_t>(rounds.stay),
                                 rounds.type, start, bound)))
        return false;
    const bool one = rounds.step == 1 || rounds.step == -1;
    /* (a pointer stays in its object) */
    const bool is_pointer = rounds.type == vir::Type::Ptr;
    const bool no_signed_wrap = flags & vir::VirInsnFlagNsw,
               no_wrap = no_signed_wrap || (flags & vir::VirInsnFlagNuw);
    switch (rounds.stay) {
    case Ne:
        /* (64 bits of addresses are not gone through) */
        return rounds.type != vir::Type::I32 || no_wrap;
    case Slt:
        return rounds.step > 0 && (one || no_signed_wrap);
    case Ult:
        return rounds.step > 0 &&
               (one || is_pointer || (flags & vir::VirInsnFlagNuw));
    case Sle:
        return rounds.step == 1 && no_signed_wrap && !is_pointer;
    case Sgt:
        return rounds.step < 0 && (one || no_signed_wrap);
    case Ugt:
        return rounds.step < 0 && (one || is_pointer);
    case Sge:
        return rounds.step == -1 && no_signed_wrap && !is_pointer;
    default:
        return false;
    }
}

/* an extension of an i32 that moves by a constant each round moves by it too: the i32 does not
   wrap in between */
bool FillLoops::narrow_is_linear(const vir::Insn &extension) const
{
    if (VIR_INSN_FLAG_WIDTH_LOG2(extension.flags) != 2)
        return false;
    uint32_t wanted = vir::VirInsnFlagNuw;
    if (extension.flags & vir::VirInsnFlagMs)
        wanted = vir::VirInsnFlagNsw;
    uint32_t x = extension.a;
    int64_t k = 0;
    if (!is_header_parameter(x)) {
        const vir::Insn &sum = f->insns[x];
        if (sum.op != vir::Op::Add || !is_header_parameter(sum.a) ||
            !vir::alias::integer_constant(f, sum.b, &k) ||
            !(sum.flags & wanted))
            return false;
        x = sum.a;
    }
    uint32_t flags = 0;
    if (!advance(x, &k, &flags))
        return false;
    if (flags & wanted)
        return true;
    /* (below the bound that the header has just tested it against) */
    using enum vir::IntCondition;
    if (x != rounds.parameter || x != extension.a || k != 1)
        return false;
    if (wanted == vir::VirInsnFlagNuw)
        return rounds.stay == Ult;
    return rounds.stay == Slt;
}

/* v is the same more (*step) each round */
bool FillLoops::stride(uint32_t v, int64_t *step, uint32_t depth) const
{
    int64_t x = 0, y = 0;
    uint32_t flags = 0;

    *step = 0;
    if (!is_inside(v))
        return true;
    const vir::Insn &in = f->insns[v];
    if (is_header_parameter(v))
        return in.type != vir::Type::I32 && advance(v, step, &flags);
    if (!depth || (in.type != vir::Type::I64 && in.type != vir::Type::Ptr))
        return false;
    switch (in.op) {
    case vir::Op::Ext:
        if (!is_inside(in.a))
            return true;
        if (f->insns[in.a].type != vir::Type::I32 || !narrow_is_linear(in))
            return false;
        if (is_header_parameter(in.a))
            return advance(in.a, step, &flags);
        return advance(f->insns[in.a].a, step, &flags);
    case vir::Op::Add:
    case vir::Op::Ptradd:
        if (!stride(in.a, &x, depth - 1) || !stride(in.b, &y, depth - 1))
            return false;
        *step = static_cast<int64_t>(static_cast<uint64_t>(x) +
                                     static_cast<uint64_t>(y));
        return true;
    case vir::Op::Mul:
        if (!stride(in.a, &x, depth - 1))
            return false;
        if (!x && stride(in.b, &y, depth - 1) && !y)
            return true;
        if (!vir::alias::integer_constant(f, in.b, &y))
            return false;
        *step = static_cast<int64_t>(static_cast<uint64_t>(x) *
                                     static_cast<uint64_t>(y));
        return true;
    case vir::Op::Shl:
        if (!stride(in.a, &x, depth - 1) ||
            !vir::alias::integer_constant(f, in.b, &y) || y < 0 || y > 63)
            return false;
        *step = static_cast<int64_t>(static_cast<uint64_t>(x) << y);
        return true;
    default:
        return false;
    }
}

bool FillLoops::accesses_find()
{
    access_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block &k = f->blocks[loop.queue[i]];
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            const vir::Insn &in = f->insns[v];
            const bool is_load = in.op == vir::Op::Load;
            if (!is_load && !vir::alias::may_write(in.op) &&
                !(vir::opcode_info(in.op).effects & vir::VirEffectR))
                continue;
            if ((!is_load && in.op != vir::Op::Store) || vir::is_volatile(in) ||
                access_count == ACCESSES)
                return false;
            access[access_count++] = v;
        }
    }
    return true;
}

/* the low `bytes` bytes of v are one byte, the same in every round */
bool FillLoops::is_one_byte(uint32_t v, uint32_t bytes) const
{
    const vir::Insn &in = f->insns[v];

    if (is_inside(v))
        return false;
    if (in.op != vir::Op::Iconst && in.op != vir::Op::Fconst)
        return bytes == 1 &&
               (in.type == vir::Type::I32 || in.type == vir::Type::I64);
    if (bytes > 8)
        return false;
    const uint64_t bits = in.b | static_cast<uint64_t>(in.c) << 32;
    for (uint32_t i = 1; i < bytes; i++)
        if ((bits >> (8 * i) & 0xff) != (bits & 0xff))
            return false;
    return true;
}

bool FillLoops::is_new_memory(uint32_t v) const
{
    return vir::is_allocation(
        vir::library_function_called(f, ctx, f->insns[v]));
}

/* the objects v may point into, through block parameters; null is in none */
void FillLoops::objects_collect(uint32_t v, Objects *to, uint32_t depth) const
{
    while (f->insns[v].op == vir::Op::Ptradd)
        v = f->insns[v].a;
    const vir::Insn &in = f->insns[v];
    if (in.op == vir::Op::Iconst && !in.b && !in.c)
        return;
    for (uint32_t i = 0; i < to->count; i++)
        if (to->root[i] == v)
            return;
    if (in.op != vir::Op::Bparam) {
        if (to->count == to->root.size())
            to->all_known = false;
        else
            to->root[to->count++] = v;
        return;
    }
    if (!depth) {
        to->all_known = false;
        return;
    }
    const vir::Block &k = f->blocks[home[v]];
    for (uint32_t j = 0; j < k.predecessor_count; j++) {
        const uint32_t p = f->extra[k.predecessor_first + j];
        const vir::Insn &br = f->insns[vir::block_terminator(f, p)];
        const uint32_t from = f->extra[br.c + v - k.first];
        uint32_t base = from;
        while (f->insns[base].op == vir::Op::Ptradd)
            base = f->insns[base].a;
        /* (a pointer that moves through its object) */
        if (base != v)
            objects_collect(from, to, depth - 1);
    }
}

bool FillLoops::are_two_objects(uint32_t a, uint32_t b) const
{
    const vir::Insn &x = f->insns[a], &y = f->insns[b];
    const vir::SimplifyHost *host = ctx->simplify_host;
    const bool a_new = is_new_memory(a), b_new = is_new_memory(b);

    if (a == b)
        return false;
    if (a_new || b_new)
        return (a_new && b_new) || (a_new && y.op == vir::Op::Param) ||
               (b_new && x.op == vir::Op::Param) || y.op == vir::Op::Slotaddr ||
               x.op == vir::Op::Slotaddr || y.op == vir::Op::Symaddr ||
               x.op == vir::Op::Symaddr;
    if (x.op == vir::Op::Slotaddr && y.op == vir::Op::Slotaddr)
        return x.a != y.a;
    if (x.op == vir::Op::Symaddr && y.op == vir::Op::Symaddr)
        return x.a != y.a && host && host->symbol_owns_storage &&
               host->symbol_owns_storage(host->host, x.a) &&
               host->symbol_owns_storage(host->host, y.a);
    if (x.op != vir::Op::Slotaddr && y.op != vir::Op::Slotaddr)
        return false;
    return x.op == vir::Op::Param || y.op == vir::Op::Param ||
           x.op == vir::Op::Symaddr || y.op == vir::Op::Symaddr;
}

/* no byte reached from address a is one reached from address b */
bool FillLoops::are_apart(uint32_t a, uint32_t b) const
{
    constexpr uint32_t depth = 6;
    Objects x, y;

    objects_collect(a, &x, depth);
    objects_collect(b, &y, depth);
    if (!x.all_known || !y.all_known)
        return false;
    for (uint32_t i = 0; i < x.count; i++)
        for (uint32_t j = 0; j < y.count; j++)
            if (!are_two_objects(x.root[i], y.root[j]))
                return false;
    return true;
}

/* no access of the loop but the fill's own touches the object at address; written: the fill
   writes it, else only the loop's stores matter.  (What the fill writes early may have been read
   as another type before: a store gives memory a new type.) */
bool FillLoops::others_are_apart(uint32_t address, uint32_t tag,
                                 bool written) const
{
    for (uint32_t i = 0; i < access_count; i++) {
        const vir::Insn &in = f->insns[access[i]];
        if (access[i] == fill.store || access[i] == fill.load ||
            (!written && in.op == vir::Op::Load) ||
            (!written && !vir::may_alias(tag, vir::access_tag(&in))))
            continue;
        if (!are_apart(address, in.a))
            return false;
    }
    return true;
}

bool FillLoops::fill_fits(uint32_t store)
{
    const vir::Insn &in = f->insns[store];
    int64_t step = 0;

    fill = {.store = store, .bytes = vir::alias::access_bytes(f, &in)};
    /* (as many times as the test lets a round run) */
    if (!vir::block_dominates(f, home[store], latch) ||
        (rounds.at_end && !vir::block_dominates(f, home[store], leaves)) ||
        (!rounds.at_end && home[store] == header) ||
        !stride(in.a, &step, ADDRESS_DEPTH))
        return false;
    fill.downwards = step < 0;
    const auto bytes = static_cast<int64_t>(fill.bytes);
    if (step != bytes && step != -bytes)
        return false;
    /* (a counter of rounds, or one of bytes) */
    if (rounds.step != 1 && rounds.step != -1 && rounds.step != bytes &&
        rounds.step != -bytes)
        return false;
    auto function = vir::LibraryFunction::Memset;
    if (!is_one_byte(in.b, fill.bytes)) {
        const vir::Insn &from = f->insns[in.b];
        int64_t from_step = 0;
        if (from.op != vir::Op::Load || !is_inside(in.b) ||
            vir::alias::access_bytes(f, &from) != fill.bytes ||
            !stride(from.a, &from_step, ADDRESS_DEPTH) || from_step != step)
            return false;
        fill.load = in.b;
        if (!are_apart(in.a, from.a) ||
            !others_are_apart(from.a, vir::access_tag(&from), false))
            return false;
        function = vir::LibraryFunction::Memcpy;
    }
    if (!others_are_apart(in.a, vir::access_tag(&in), true))
        return false;
    callee = vir::library_symbol(ctx, function);
    return callee != vir::NO_LIBRARY_SYMBOL;
}

bool FillLoops::fill_find()
{
    for (uint32_t i = 0; i < access_count; i++)
        if (f->insns[access[i]].op == vir::Op::Store && fill_fits(access[i]))
            return true;
    return false;
}

bool FillLoops::find()
{
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    home = f->scratch;
    loop.f = f;
    loop.in_loop = vir::context_get()->auxiliary;
    loop.queue = loop.in_loop + f->block_count;
    loop.stamp = 0;
    for (uint32_t b = 0; b < f->block_count; b++)
        loop.in_loop[b] = 0;
    for (uint32_t v = 0; v < f->constant_count; v++)
        home[v] = NO_HOME;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t v = f->blocks[b].first;
             v < f->blocks[b].first + f->blocks[b].insn_count; v++)
            home[v] = b;
    for (header = 1; header < f->block_count; header++)
        if (shape_find() && rounds_find() && accesses_find() && fill_find())
            return true;
    return false;
}

/* v as the first round has it, at the end of the open block */
uint32_t FillLoops::at_start(vir::Editor &ed, uint32_t v) const
{
    if (!is_inside(v))
        return v;
    if (is_header_parameter(v))
        return at_entry(v);
    vir::Insn in = f->insns[v];
    vir::OperandIterator it = {};
    vir::operand_iterator_init(&it, f, &in, false);
    while (uint32_t *o = vir::operand_iterator_next(&it))
        *o = at_start(ed, *o);
    return ed.insert(in, fill.store);
}

/* the bytes that all rounds store: there is one */
uint32_t FillLoops::length(vir::Editor &ed) const
{
    using enum vir::IntCondition;
    uint32_t from = rounds.start, to = rounds.bound;
    if (rounds.step < 0)
        std::swap(from, to);
    uint32_t distance = 0;
    if (rounds.type == vir::Type::Ptr) {
        distance = emit(ed, vir::Op::Psub, vir::Type::I64, to, from);
    } else if (rounds.type == vir::Type::I64) {
        distance = emit(ed, vir::Op::Sub, vir::Type::I64, to, from);
    } else {
        /* (at most 2^32 - 1, unsigned) */
        distance = emit(ed, vir::Op::Sub, vir::Type::I32, to, from);
        distance = emit(ed, vir::Op::Ext, vir::Type::I64, distance, 0, 0, 2);
    }
    if (rounds.stay == Sle || rounds.stay == Sge)
        distance =
            emit(ed, vir::Op::Add, vir::Type::I64, distance, number(ed, 1));
    if (fill.bytes == 1)
        return distance;
    if (rounds.step == 1 || rounds.step == -1)
        return emit(ed, vir::Op::Mul, vir::Type::I64, distance,
                    number(ed, fill.bytes));
    if (rounds.stay == Ne)
        return distance;
    /* the last round may start less than an element from the bound */
    distance = emit(ed, vir::Op::Add, vir::Type::I64, distance,
                    number(ed, fill.bytes - 1));
    return emit(ed, vir::Op::And, vir::Type::I64, distance,
                number(ed, ~uint64_t{fill.bytes - 1}));
}

uint32_t FillLoops::first_address(vir::Editor &ed, uint32_t of,
                                  uint32_t size) const
{
    const uint32_t start = at_start(ed, f->insns[of].a);
    if (!fill.downwards)
        return start;
    return emit(
        ed, vir::Op::Ptradd, vir::Type::Ptr, start,
        emit(ed, vir::Op::Sub, vir::Type::I64, number(ed, fill.bytes), size));
}

void FillLoops::call(vir::Editor &ed) const
{
    const uint32_t size = length(ed);
    const uint32_t to = first_address(ed, fill.store, size);
    uint32_t second = 0;
    if (fill.load) {
        second = first_address(ed, fill.load, size);
    } else {
        const uint32_t value = f->insns[fill.store].b;
        const vir::Insn &in = f->insns[value];
        second = value;
        if (in.op == vir::Op::Iconst || in.op == vir::Op::Fconst)
            second = number(ed, in.b & 0xff);
        else if (in.type == vir::Type::I32)
            second = emit(ed, vir::Op::Ext, vir::Type::I64, value, 0, 0, 2);
    }
    constexpr uint32_t integer =
        VIR_GROUP_WORD0(vir::VirGroupReg, 1, vir::VirClassInt, 0, 0, 0, 0);
    const std::array<uint32_t, 9> signature = {
        VIR_SIGNATURE_HEADER(3, 0),
        VIR_GROUP_WORD0(vir::VirGroupNone, 0, 0, 0, 0, 0, 0),
        0,
        integer,
        0,
        integer,
        0,
        integer,
        0};
    const std::array<uint32_t, 4> arguments = {3, to, second, size};
    const uint32_t symbol = emit(ed, vir::Op::Symaddr, vir::Type::Ptr, callee);
    emit(ed, vir::Op::Call, vir::Type::Void, symbol,
         vir::extra_add(f, signature.data(), signature.size()),
         vir::extra_add(f, arguments.data(), arguments.size()));
}

/* the open block goes to the loop, with an argument list of its own */
void FillLoops::to_header(vir::Editor &ed, uint32_t terminator) const
{
    vir::Insn br = f->insns[terminator];

    br.c = vir::extra_add(f, &f->extra[entry_arguments],
                          f->blocks[header].parameter_count);
    ed.insert(br, terminator);
}

/* the call in front of the loop, on the way that the loop runs at all; the store goes */
bool FillLoops::apply()
{
    const vir::Block k = f->blocks[before];
    const uint32_t end = vir::block_terminator(f, before);
    vir::Editor ed(f);

    ed.block_restart(before);
    for (uint32_t v = k.first; v < end; v++)
        ed.copy(v);
    const vir::Insn &compare =
        f->insns[f->insns[vir::block_terminator(f, leaves)].a];
    const uint32_t runs =
        emit(ed, vir::Op::Icmp, vir::Type::I32, rounds.start, rounds.bound, 0,
             static_cast<uint16_t>(std::to_underlying(rounds.stay)) |
                 (compare.flags & static_cast<uint16_t>(~15)));
    const uint32_t blocks = f->block_count;
    emit(ed, vir::Op::Brif, vir::Type::Void, runs, blocks, blocks + 1);
    ed.block_add(k.flags & vir::VirBlockFlagCold);
    call(ed);
    to_header(ed, end);
    ed.block_add(k.flags & vir::VirBlockFlagCold);
    to_header(ed, end);
    f->insns[fill.store] =
        vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
    return ed.finish();
}

} // namespace

bool fill_loops_run(vir::Function *f, vir::PassContext *ctx)
{
    /* (each takes a store out of a loop) */
    constexpr uint32_t most = 256;
    FillLoops fills(f, ctx);
    bool changed = false;

    for (uint32_t i = 0; i < most && fills.find(); i++) {
        if (!fills.apply())
            break;
        ctx->changes++;
        changed = true;
    }
    return changed;
}

} // namespace vir
