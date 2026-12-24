/*
 * The rounds of a small loop made again, one behind the other: what unroll-two and unroll-counted
 * share.  The loop: a header h with two predecessors, a block in front of it and the body, both
 * ending in a br to h; h ends in a brif to the body, whose only predecessor it is, and out.  All
 * between can be made again: no call, asm, atomic or volatile access, no operand list.
 */
#pragma once
#include "common/int128.h"
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"

namespace vir
{

/* v is an integer constant, *k: also one an edit has just inserted, which canon will number among the
   function's constants */
inline bool round_constant(const vir::Function *f, uint32_t v, uint64_t *k)
{
    const vir::Insn *c = &f->insns[v];

    if (c->op != vir::Op::Iconst)
        return false;
    *k = c->b | static_cast<uint64_t>(c->c) << 32;
    return true;
}

/* k as a value of type t, signed or not */
inline common::Int128 round_value(uint64_t k, vir::Type t, bool is_signed)
{
    if (t == vir::Type::I32) {
        if (is_signed)
            return static_cast<int32_t>(k);
        return static_cast<uint32_t>(k);
    }
    if (is_signed)
        return static_cast<int64_t>(k);
    return k;
}

/* in can be made again with its operands renamed: no effect beyond memory, no operand list */
inline bool round_copyable(const vir::Insn *in)
{
    const vir::OpcodeInfo &info = vir::opcode_info(in->op);

    if (info.effects & (vir::VirEffectC | vir::VirEffectT | vir::VirEffectA))
        return false;
    for (uint8_t kind : info.operand_kinds)
        if (kind == vir::VirOperandKindExt || kind == vir::VirOperandKindSig ||
            kind == vir::VirOperandKindGrp || kind == vir::VirOperandKindTpl ||
            kind == vir::VirOperandKindBlk)
            return false;
    switch (in->op) {
    case vir::Op::Call:
    case vir::Op::Asm:
    case vir::Op::VaStart:
    case vir::Op::VaArg:
    case vir::Op::Barrier:
    case vir::Op::Labeladdr:
    case vir::Op::Setjmp:
    case vir::Op::Alloca:
    case vir::Op::Stacksave:
    case vir::Op::Stackrestore:
    case vir::Op::Bparam:
    case vir::Op::Param:
        return false;
    case vir::Op::Load:
    case vir::Op::Store:
        return !(in->flags & vir::VirInsnFlagVol);
    default:
        return true;
    }
}

struct LoopRounds {
    static constexpr uint32_t SIZE = 40, PARAMETERS = 16;

    uint32_t header = 0, front = 0, body = 0;
    uint32_t header_first = 0,
             parameter_count = 0; /* the header's parameters */
    uint32_t body_first = 0,
             back = 0; /* the body's first instruction, its br */
    uint32_t list =
        0; /* the body's br: its arguments, the next round's parameters */
    uint32_t size = 0;   /* the instructions of a round, no terminators */
    bool vector = false; /* one of them makes a vector */
    /* per parameter: the constant K when a round adds K to it, or takes it off, else 0 */
    std::array<uint32_t, PARAMETERS> step = {};
    std::array<bool, PARAMETERS> subtracts = {};
    /* the round being made: what it reads for each parameter, and that K * rounds is added to */
    std::array<uint32_t, PARAMETERS> start = {}, base = {};
    /* ... its values: from[k] is read as to[k] */
    std::array<uint32_t, SIZE + PARAMETERS> from = {}, to = {};
    uint32_t mapped = 0;

    /* whether h heads such a loop, of at most SIZE instructions */
    bool find(const vir::Function *f, uint32_t h);
    /* the rounds the header's compare lets the loop run, from the constants of parameter j; 0: not
       known or it may wrap */
    int64_t trips(const vir::Function *f, uint32_t j) const;
    /* round `number` (from 0) at the end of the open block; start is then the next round's */
    void round_add(vir::Editor &ed, uint32_t number);
    /* a br to `target` with start for its parameters, as the body's; false: no room */
    bool jump_add(vir::Editor &ed, uint32_t target) const;

    /* (round_add's) */
    uint32_t renamed(uint32_t v) const;
    static void offset_join(vir::Editor &ed, vir::Insn *y, uint32_t at);
    void debug_values_add(vir::Editor &ed, uint32_t v) const;
    void instructions_add(vir::Editor &ed, uint32_t first, uint32_t end,
                          uint32_t number);
};

/* the condition under which the loop goes on, of the header's compare */
inline bool round_condition(const vir::Function *f, uint32_t h, uint32_t body,
                            vir::IntCondition *code)
{
    const vir::Insn *br = &f->insns[vir::block_terminator(f, h)];
    const vir::Insn *compare = &f->insns[br->a];

    if (compare->op != vir::Op::Icmp)
        return false;
    *code = vir::int_condition(compare);
    if (br->b == body)
        return true;
    /* (eq ne slt sle sgt sge ult ule ugt uge) */
    static constexpr auto inverse =
        std::to_array<uint8_t>({1, 0, 5, 4, 3, 2, 9, 8, 7, 6});
    *code = static_cast<vir::IntCondition>(
        inverse[static_cast<size_t>(std::to_underlying(*code))]);
    return true;
}

inline bool LoopRounds::find(const vir::Function *f, uint32_t h)
{
    const vir::Block *k = &f->blocks[h];
    const uint32_t test = vir::block_terminator(f, h);

    if (k->predecessor_count != 2 || !k->parameter_count ||
        k->parameter_count > PARAMETERS || !test ||
        f->insns[test].op != vir::Op::Brif ||
        (k->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return false;
    header = h;
    body = f->extra[k->predecessor_first];
    front = f->extra[k->predecessor_first + 1];
    const vir::Insn *brif = &f->insns[test];
    if (brif->b != body && brif->c != body)
        std::swap(body, front);
    const uint32_t entry = vir::block_terminator(f, front);
    back = vir::block_terminator(f, body);
    body_first = f->blocks[body].first;

    if (body == h || front == h || brif->b == brif->c ||
        (brif->b != body && brif->c != body) ||
        f->blocks[body].predecessor_count != 1 || !back || !entry ||
        f->insns[back].op != vir::Op::Br || f->insns[back].a != h ||
        f->insns[entry].op != vir::Op::Br || f->insns[entry].a != h ||
        f->blocks[body].parameter_count ||
        (f->blocks[front].flags & vir::VirBlockFlagLpad))
        return false;
    header_first = k->first;
    parameter_count = k->parameter_count;
    list = f->insns[back].c;
    size = 0;
    vector = false;
    for (uint32_t b : {header, body})
        for (uint32_t v = f->blocks[b].first + f->blocks[b].parameter_count;
             v < vir::block_terminator(f, b); v++) {
            if (!round_copyable(&f->insns[v]) || ++size > SIZE)
                return false;
            vector = vector || vir::type_is_vector(f->insns[v].type);
        }
    for (uint32_t j = 0; j < parameter_count; j++) {
        const vir::Insn &next = f->insns[f->extra[list + j]];
        uint64_t constant = 0;

        step[j] = 0;
        subtracts[j] = next.op == vir::Op::Sub;
        if ((next.op == vir::Op::Add || next.op == vir::Op::Ptradd ||
             next.op == vir::Op::Sub) &&
            next.a == header_first + j && round_constant(f, next.b, &constant))
            step[j] = next.b;
    }
    return true;
}

inline int64_t LoopRounds::trips(const vir::Function *f, uint32_t j) const
{
    const uint32_t p = header_first + j;
    const uint32_t init =
        f->extra[f->insns[vir::block_terminator(f, front)].c + j];
    const vir::Insn *cmp =
        &f->insns[f->insns[vir::block_terminator(f, header)].a];
    uint64_t n = 0, first = 0, by = 0;
    vir::IntCondition code{};

    if (!step[j] || subtracts[j] || f->insns[p].type == vir::Type::Ptr ||
        !round_condition(f, header, body, &code) || cmp->a != p ||
        !round_constant(f, cmp->b, &n) || !round_constant(f, init, &first) ||
        !round_constant(f, step[j], &by) ||
        (code != vir::IntCondition::Ult && code != vir::IntCondition::Ule &&
         code != vir::IntCondition::Slt && code != vir::IntCondition::Sle))
        return 0;
    bool is_signed =
        code == vir::IntCondition::Slt || code == vir::IntCondition::Sle;
    vir::Type t = f->insns[p].type;
    common::Int128 k0 = round_value(first, t, is_signed),
                   c = round_value(by, t, is_signed),
                   limit = round_value(n, t, is_signed) +
                           (code == vir::IntCondition::Ule ||
                            code == vir::IntCondition::Sle);
    common::Int128 most = 0;

    if (c <= 0 || k0 >= limit)
        return 0;
    if (t == vir::Type::I32 && is_signed) {
        most = INT32_MAX;
    } else if (t == vir::Type::I32) {
        most = UINT32_MAX;
    } else if (is_signed) {
        most = INT64_MAX;
    } else {
        most = UINT64_MAX;
    }
    common::Int128 trips = (limit - k0 + c - 1) / c;

    if (k0 + trips * c > most || trips > INT64_MAX)
        return 0;
    return static_cast<int64_t>(trips);
}

/* v as the round reads it */
inline uint32_t LoopRounds::renamed(uint32_t v) const
{
    if (v >= header_first && v < header_first + parameter_count)
        return start[v - header_first];
    for (uint32_t k = 0; k < mapped; k++)
        if (from[k] == v)
            return to[k];
    return v;
}

/* the debug records before v, for the round (D5a) */
inline void LoopRounds::debug_values_add(vir::Editor &ed, uint32_t v) const
{
    vir::Function *f = ed.f;
    const vir::DebugValue *first = f->debug_values,
                          *last = first + ed.old_debug_value_count;
    const vir::DebugValue *r = std::lower_bound(
        first, last, v,
        [](const vir::DebugValue &d, uint32_t q) { return d.before < q; });

    for (auto k = static_cast<uint32_t>(r - first);
         k < ed.old_debug_value_count && f->debug_values[k].before == v; k++) {
        vir::DebugValue d = f->debug_values[k];

        if (d.value)
            ed.debug_value_add(d.variable, renamed(d.value));
        else if (f->debug_value_count < VIR_MAX_DEBUG_VALUE)
            f->debug_values[f->debug_value_count++] =
                vir::DebugValue{.before = f->insn_count,
                                .variable = d.variable,
                                .value = 0,
                                .sequence = 0,
                                .constant = d.constant};
    }
}

/* y, `ptradd q, L` where q is `ptradd p, K`: `ptradd p, K + L`, so that an access takes all of it
   as its displacement */
inline void LoopRounds::offset_join(vir::Editor &ed, vir::Insn *y, uint32_t at)
{
    uint64_t outer = 0, inner = 0;

    if (y->op != vir::Op::Ptradd || !round_constant(ed.f, y->b, &outer))
        return;
    const vir::Insn from_step = ed.f->insns[y->a];
    if (from_step.op != vir::Op::Ptradd ||
        !round_constant(ed.f, from_step.b, &inner))
        return;
    const uint64_t sum = outer + inner;
    if (static_cast<uint64_t>(static_cast<int64_t>(
            static_cast<int32_t>(static_cast<uint32_t>(sum)))) != sum)
        return;
    vir::Insn constant = ed.f->insns[y->b];
    constant.b = static_cast<uint32_t>(sum);
    constant.c = static_cast<uint32_t>(sum >> 32);
    y->a = from_step.a;
    y->b = ed.insert(constant, at);
}

/* instructions [first, end) of a block made again.  A step is made from the first round's
   value, `add base, K * (number + 1)`, so that no round waits for the one before and an address
   takes it as its displacement */
inline void LoopRounds::instructions_add(vir::Editor &ed, uint32_t first,
                                         uint32_t end, uint32_t number)
{
    vir::Function *f = ed.f;

    for (uint32_t v = first; v < end; v++) {
        debug_values_add(ed, v);
        vir::Insn y = f->insns[v];
        uint32_t j = parameter_count;
        if (y.op == vir::Op::Add || y.op == vir::Op::Ptradd ||
            y.op == vir::Op::Sub)
            j = y.a - header_first; /* (wraps for a value before them) */
        if (j < parameter_count && step[j] && f->extra[list + j] == v) {
            uint64_t k = 0;

            round_constant(f, step[j], &k);
            vir::Insn constant = f->insns[step[j]];
            /* the sum is the loop's, but a product cut to the type is not what it is made of:
               adding that may wrap where the steps did not */
            for (bool is_signed : {true, false}) {
                const common::Int128 product =
                    round_value(k, constant.type, is_signed) * (number + 1);
                if (product == round_value(static_cast<uint64_t>(product),
                                           constant.type, is_signed))
                    continue;
                if (is_signed)
                    y.flags &= ~vir::VirInsnFlagNsw;
                else
                    y.flags &= ~vir::VirInsnFlagNuw;
            }
            k *= number + 1;
            constant.b = static_cast<uint32_t>(k);
            constant.c = 0;
            if (constant.type == vir::Type::I64)
                constant.c = static_cast<uint32_t>(k >> 32);
            y.a = base[j];
            y.b = ed.insert(constant, v);
        } else {
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, f, &y, false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                *o = renamed(*o);
            offset_join(ed, &y, v);
        }
        from[mapped] = v;
        to[mapped++] = ed.insert(y, v);
    }
    debug_values_add(ed, end);
}

inline void LoopRounds::round_add(vir::Editor &ed, uint32_t number)
{
    std::array<uint32_t, PARAMETERS> next{};

    mapped = 0;
    instructions_add(ed, header_first + parameter_count,
                     vir::block_terminator(ed.f, header), number);
    instructions_add(ed, body_first, back, number);
    for (uint32_t j = 0; j < parameter_count; j++)
        next[j] = renamed(ed.f->extra[list + j]);
    start = next;
}

inline bool LoopRounds::jump_add(vir::Editor &ed, uint32_t target) const
{
    vir::Insn br = ed.f->insns[back];

    br.a = target;
    br.c = vir::extra_add(ed.f, start.data(), parameter_count);
    if (!br.c)
        return false;
    ed.insert(br, back);
    return true;
}

} // namespace vir
