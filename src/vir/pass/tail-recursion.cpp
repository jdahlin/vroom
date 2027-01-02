/*
 * tail-recursion: a call of the function to itself whose result is returned as it is becomes a
 * jump to the start of the function, as clang's tail recursion elimination does.
 *
 *     b0:                               b0:
 *       p = param 0.0                     p0 = param 0.0
 *       ...                               br h(p0)
 *       r = call @self (x)              h(p):
 *       ret r                             ...
 *                                         br h(x)
 *
 * The parameters become the parameters of a new block h that holds what block 0 held; the call and
 * the return become a br to h with the call's arguments.  Each round then costs no prologue, no
 * epilogue and no call (Stanford's Treesort Insert: a descent of a tree).
 *
 * `return x + f(y)` is such a jump too, with what is still to be added to the result in one more
 * parameter, for any operation that may be done in another order (add, mul, and, or, xor of
 * integers, done without a promise of no overflow: the order is another):
 *
 *     b2:                               b2:
 *       r = call @self (y)                t = add a, x
 *       s = add x, r                      br h(y, t)
 *       ret s                           b1:
 *     b1:                                 s = add a, z        (a: h's last parameter, 0 at first)
 *       ret z                             ret s
 *
 * What the block computes between the call and the addition must be pure, since it runs before the
 * callee's work now.  The result may meet several operations in a row, all of one kind, as in
 * `return f(x) + f(y) + 1`: each operand is added to the parameter.  A 32-bit sum is found in the extended form results have, when every return's
 * value is a zero-extended 32-bit one.  All the sites of a function share one operation; those of
 * another stay calls.  (After the slots are values: the first row sees stores and loads there.)
 *
 * Where it applies: every parameter and the result are in registers (no by-value record in memory,
 * no hidden result pointer), the function is not variadic, block 0 has no predecessor, no local
 * has its address taken and the function does not call alloca (so the caller's frame is not
 * visible to the callee), and the call is an ordinary call (not an invoke, not musttail) whose
 * signature is the function's own, directly followed by a ret of its result or of nothing.
 */
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "common/scoped-cleanup.h"
#include <array>

namespace vir
{

namespace
{

/* the value a call passes for parameter p (`param group.piece`) of the function */
uint32_t argument_value(const vir::Function *f, uint32_t call,
                        const uint32_t *sig, uint32_t p)
{
    uint32_t at = 0;

    for (uint32_t k = 0; k < f->insns[p].a; k++)
        at += vir::group_piece_count(sig[3 + 2 * k]);
    return f->extra[f->insns[call].c + 1 + at + f->insns[p].b];
}

/* the register groups' pieces before group g: the index in a call's argument list of piece 0 of g */
uint32_t argument_index(const uint32_t *sig, uint32_t group)
{
    uint32_t at = 0;

    for (uint32_t k = 0; k < group; k++)
        at += vir::group_piece_count(sig[3 + 2 * k]);
    return at;
}

/* the signature has only register groups and a result that is not hidden */
bool signature_plain(const uint32_t *sig)
{
    if (vir::signature_is_variadic(sig[0]) ||
        vir::group_kind(sig[1]) == vir::VirGroupSret)
        return false;
    for (uint32_t k = 0; k < vir::signature_group_count(sig[0]); k++)
        if (vir::group_kind(sig[3 + 2 * k]) != vir::VirGroupReg)
            return false;
    return true;
}

constexpr uint32_t TAIL_SITES = 16, TAIL_PARAMETERS = 16, TAIL_OPERATIONS = 4;

/* a call that becomes a jump; with an accumulator the operations on its result, each on that of
   the one before, and what each combines it with */
struct Site {
    uint32_t block = 0, call = 0;
    uint32_t operation_count = 0;
    std::array<uint32_t, TAIL_OPERATIONS> operations = {}, others = {};

    /* the value that stands for the result so far */
    uint32_t last() const
    {
        return operation_count ? operations[operation_count - 1] : call;
    }
};

/* the value that `op` leaves the other operand as it is with; false: the order of `op` matters */
bool identity_of(vir::Op op, uint64_t *k)
{
    switch (op) {
    case vir::Op::Add:
    case vir::Op::Or:
    case vir::Op::Xor:
        *k = 0;
        return true;
    case vir::Op::Mul:
        *k = 1;
        return true;
    case vir::Op::And:
        *k = ~uint64_t{0};
        return true;
    default:
        return false;
    }
}

/* no effect but, for some, undefined behaviour that a flag promises away */
bool is_pure(const vir::Insn &in)
{
    return (vir::opcode_info(in.op).effects & ~vir::VirEffectUf) ==
           vir::VirEffectP;
}

bool zero_extends_word(const vir::Insn &in)
{
    return in.op == vir::Op::Ext && in.type == vir::Type::I64 &&
           !(in.flags & vir::VirInsnFlagMs) &&
           vir::insn_width_log2(in.flags) == 2;
}

/* The returns of a function and the operations on the result of a call to itself. */
struct Returns {
    vir::Function *f;

    /* v is read as its low 32 bits, or extended from them: the value that has them */
    uint32_t word(uint32_t v) const
    {
        while (v >= f->constant_count &&
               ((f->insns[v].op == vir::Op::Trunc &&
                 f->insns[v].type == vir::Type::I32) ||
                zero_extends_word(f->insns[v])))
            v = f->insns[v].a;
        return v;
    }
    bool is_returned(uint32_t b, uint32_t v, bool narrow) const;
    bool is_word(uint32_t v, uint32_t depth) const;
    bool all_words() const;
    bool is_of_result(const Site &site, uint32_t i, bool words) const;
    bool operation_add(Site *site, const vir::Insn &in, uint32_t i,
                       bool words) const;
    bool site_find(uint32_t b, bool words, Site *site) const;
};

/* whether what block b's jump goes to returns the value v (of a word: its low half extended), and
   does nothing else */
bool Returns::is_returned(uint32_t b, uint32_t v, bool narrow) const
{
    for (uint32_t steps = 0; steps < 8; steps++) {
        const uint32_t t = vir::block_terminator(f, b);

        if (!t)
            return false;
        const vir::Insn &in = f->insns[t];
        auto same = [&](uint32_t passed) {
            return passed == v || (narrow && word(passed) == word(v));
        };
        if (in.op == vir::Op::Ret)
            return f->extra[in.c] == 1 && same(f->extra[in.c + 1]);
        if (in.op != vir::Op::Br || !in.c)
            return false;
        const vir::Block &to = f->blocks[in.a];
        uint32_t passed = 0;
        for (uint32_t i = 0; i < to.parameter_count; i++)
            if (same(f->extra[in.c + i]))
                passed = to.first + i;
        if (!passed)
            return false;
        for (uint32_t i = to.first + to.parameter_count;
             i < vir::block_terminator(f, in.a); i++)
            if (f->insns[i].op != vir::Op::Nop &&
                (!narrow || word(i) != passed))
                return false;
        b = in.a;
        v = passed;
    }
    return false;
}

/* v is a zero-extended 32-bit value */
bool Returns::is_word(uint32_t v, uint32_t depth) const
{
    const vir::Insn &in = f->insns[v];

    if (in.op == vir::Op::Iconst)
        return !in.c;
    if (v < f->constant_count || in.op != vir::Op::Bparam || !depth)
        return zero_extends_word(in);
    uint32_t home = 0;
    while (v >= f->blocks[home].first + f->blocks[home].insn_count)
        home++;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);

        if (t && f->insns[t].op == vir::Op::Br && f->insns[t].a == home &&
            !is_word(f->extra[f->insns[t].c + v - f->blocks[home].first],
                     depth - 1))
            return false;
    }
    return true;
}

/* every return's value is a zero-extended 32-bit one */
bool Returns::all_words() const
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);

        if (t && f->insns[t].op == vir::Op::Ret &&
            !is_word(f->extra[f->insns[t].c + 1], 3))
            return false;
    }
    return true;
}

/* whether instruction i of the site's block is the result, or that of an operation on it, passed on: with `words`, its low half,
   which is all of it (a function of 64 bits reads the half as another value) */
bool Returns::is_of_result(const Site &site, uint32_t i, bool words) const
{
    uint32_t v = i;
    if (words)
        v = word(i);

    for (uint32_t k = 0; k < site.operation_count; k++)
        if (v == site.operations[k])
            return true;
    return v == site.call;
}

/* whether instruction `in` is one more operation on the site's result: on the last one's, for what
   reads an earlier one would need it twice.  Adds it to the site, as instruction i */
bool Returns::operation_add(Site *site, const vir::Insn &in, uint32_t i,
                            bool words) const
{
    uint64_t identity = 0;

    if (site->operation_count == TAIL_OPERATIONS ||
        !identity_of(in.op, &identity))
        return false;
    if (site->operation_count) {
        const vir::Insn &first = f->insns[site->operations[0]];
        if (in.op != first.op || in.type != first.type)
            return false;
    }
    const bool a = is_of_result(*site, in.a, words);
    if (a == is_of_result(*site, in.b, words))
        return false;
    const uint32_t result = a ? in.a : in.b;
    if ((words ? word(result) : result) != site->last())
        return false;
    site->operations[site->operation_count] = i;
    site->others[site->operation_count] = a ? in.b : in.a;
    site->operation_count++;
    return true;
}

/* whether block b returns the result of `call @self`, or an operation on it */
bool Returns::site_find(uint32_t b, bool words, Site *site) const
{
    const vir::Block &k = f->blocks[b];
    const uint32_t t = vir::block_terminator(f, b);
    uint32_t call = 0;

    if (!t || (f->insns[t].op != vir::Op::Ret && f->insns[t].op != vir::Op::Br))
        return false;
    for (uint32_t i = k.first; i < t; i++)
        if (f->insns[i].op == vir::Op::Call)
            call = i;
    if (!call || f->insns[call].type != vir::Type::I64)
        return false;
    *site = Site{.block = b, .call = call};
    for (uint32_t i = call + 1; i < t; i++) {
        vir::Insn in = f->insns[i];

        if (in.op == vir::Op::Nop || is_of_result(*site, i, words))
            continue;
        /* (a promise of no overflow made after the call would be made before it) */
        if (!is_pure(in))
            return false;
        if (operation_add(site, in, i, words))
            continue;
        if (in.flags && (vir::opcode_info(in.op).effects & vir::VirEffectUf))
            return false;
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        for (const uint32_t *o = nullptr;
             (o = vir::operand_iterator_next(&it));)
            if (is_of_result(*site, *o, words))
                return false;
    }
    if (!site->operation_count)
        return is_returned(b, call, words);
    const vir::Type type = f->insns[site->last()].type;
    return (type == vir::Type::I64 || (type == vir::Type::I32 && words)) &&
           is_returned(b, site->last(), type == vir::Type::I32);
}

/* whether block b holds nothing but jumps without arguments to a ret of nothing (what a void
   function's returns are before the CFG is cleaned up) */
bool returns_nothing(const vir::Function *f, uint32_t b)
{
    for (uint32_t steps = 0; steps < 32; steps++) {
        const vir::Block &k = f->blocks[b];
        uint32_t seen = 0, last = 0;

        for (uint32_t i = k.first; i < k.first + k.insn_count; i++)
            if (f->insns[i].op != vir::Op::Nop) {
                seen++;
                last = i;
            }
        if (seen != 1)
            return false;
        const vir::Insn &in = f->insns[last];

        if (in.op == vir::Op::Ret)
            return f->extra[in.c] == 0;
        if (in.op != vir::Op::Br || in.c)
            return false;
        b = in.a;
    }
    return false;
}

/* call `in` is of the function itself, as it is declared */
bool signature_is_own(const vir::Function *f, const vir::Insn &in)
{
    const vir::Insn &callee = f->insns[in.a];

    if ((in.flags & vir::VirInsnFlagCallMusttail) ||
        callee.op != vir::Op::Symaddr || callee.a != f->symbol || callee.b ||
        callee.c || in.type == vir::Type::Multi)
        return false;
    uint32_t words = 3 + 2 * vir::signature_group_count(f->extra[f->signature]);

    return memcmp(&f->extra[in.b], &f->extra[f->signature], 4ul * words) == 0;
}

/* whether block b ends in `call @self`, then a return of its result (a ret, or for a void call
   jumps to one), with the same signature; the call's index in *call */
bool site_find(const vir::Function *f, uint32_t b, uint32_t *call)
{
    const vir::Block &k = f->blocks[b];
    uint32_t end = k.first + k.insn_count, t = end - 1;

    if (!k.insn_count)
        return false;
    uint32_t c = 0;
    for (uint32_t i = t - 1; i >= k.first && i > 0; i--) {
        if (f->insns[i].op == vir::Op::Nop)
            continue;
        c = i;
        break;
    }
    if (!c || f->insns[c].op != vir::Op::Call)
        return false;
    const vir::Insn &in = f->insns[c];

    if (!signature_is_own(f, in))
        return false;
    bool returns_result = false;

    if (f->insns[t].op == vir::Op::Ret) {
        uint32_t n = f->extra[f->insns[t].c];

        returns_result = n == 1 && f->extra[f->insns[t].c + 1] == c;
        if (in.type == vir::Type::Void)
            returns_result = n == 0;
    } else if (f->insns[t].op == vir::Op::Br && !f->insns[t].c &&
               in.type == vir::Type::Void) {
        returns_result = returns_nothing(f, f->insns[t].a);
    }
    if (returns_result)
        *call = c;
    return returns_result;
}

/* What the calls that became jumps still have to do to the result: the loop's last parameter. */
struct Accumulator {
    vir::Editor &ed;
    vir::Insn operation = {};
    uint32_t parameter = 0, start = 0; /* `start`: its value on the way in */

    void begin(const vir::Insn &of, uint32_t at)
    {
        uint64_t k = 0;

        identity_of(of.op, &k);
        if (of.type == vir::Type::I32)
            k &= 0xffffffffu;
        operation = vir::Insn{.op = of.op, .type = of.type};
        parameter =
            ed.insert(vir::Insn{.op = vir::Op::Bparam, .type = of.type}, at);
        start = ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                    .type = of.type,
                                    .b = static_cast<uint32_t>(k),
                                    .c = static_cast<uint32_t>(k >> 32)},
                          at);
    }
    uint32_t combine(uint32_t sum, uint32_t value, uint32_t at)
    {
        vir::Insn in = operation;

        in.a = sum;
        in.b = value;
        return ed.insert(in, at);
    }
    /* `ret z` (t) returns the operation on z */
    void return_make(uint32_t t)
    {
        const vir::Function *f = ed.f;
        uint32_t value = f->extra[f->insns[t].c + 1];
        const bool narrow = operation.type == vir::Type::I32;

        if (narrow)
            value = ed.insert(vir::Insn{.op = vir::Op::Trunc,
                                        .type = vir::Type::I32,
                                        .a = value},
                              t);
        value = combine(parameter, value, t);
        if (narrow)
            value =
                ed.insert(vir::Insn{.op = vir::Op::Ext,
                                    .type = vir::Type::I64,
                                    .flags = static_cast<uint16_t>(
                                        2u), /* (the width: 4 bytes, no sign) */
                                    .a = value},
                          t);
        const std::array<uint32_t, 2> list = {1, value};
        vir::Insn ret = f->insns[t];
        ret.c = vir::extra_add(ed.f, list.data(), 2);
        ed.replace(t, ed.insert(ret, t));
    }
};

} // namespace

bool tail_recursion_run(vir::Function *f, vir::PassContext *ctx)
{
    const uint32_t *sig = &f->extra[f->signature];

    if (!f->block_count || !signature_plain(sig))
        return false;
    const vir::SimplifyHost *host = ctx->simplify_host;

    /* (a definition the linker may replace: the call reaches whichever body wins) */
    if (host && host->function_replaceable &&
        host->function_replaceable(host->host, f->symbol))
        return false;
    std::array<Site, TAIL_SITES> sites = {};
    uint32_t site_count = 0;

    const Returns returns = {.f = f};
    const uint32_t entry_end = vir::block_terminator(f, 0);
    /* (one result, in a register: what an accumulator is combined with) */
    const bool accumulates = vir::group_kind(sig[1]) == vir::VirGroupReg &&
                             vir::group_piece_count(sig[1]) == 1 && entry_end &&
                             f->insns[entry_end].op != vir::Op::Ret;
    const bool words = accumulates && returns.all_words();
    uint32_t operation = 0; /* the first site's */

    for (uint32_t b = 1; b < f->block_count; b++) {
        Site site = {.block = b};

        if (!site_find(f, b, &site.call)) {
            if (!accumulates || !returns.site_find(b, words, &site) ||
                !signature_is_own(f, f->insns[site.call]))
                continue;
            if (site.operation_count && operation &&
                (f->insns[operation].op != f->insns[site.last()].op ||
                 f->insns[operation].type != f->insns[site.last()].type))
                continue;
            if (site.operation_count)
                operation = site.last();
        }
        if (site_count == TAIL_SITES)
            return false;
        sites[site_count++] = site;
    }
    if (!site_count)
        return false;
    /* the frame must not be visible to the callee: no escaping local, no alloca; and block 0 is
       not a branch target */
    if (f->slot_count) {
        common::AutoFree escaped =
            static_cast<uint8_t *>(malloc(f->slot_count));

        if (!escaped)
            return false;
        vir::alias::slots_escaping(f, escaped);
        for (uint32_t k = 0; k < f->slot_count; k++)
            if (escaped[k])
                return false;
    }
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn *in = &f->insns[i];

        /* (the frame's own address and the return address differ per activation) */
        if (in->op == vir::Op::Alloca || in->op == vir::Op::Frameaddr ||
            in->op == vir::Op::Retaddr)
            return false;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t t = vir::block_terminator(f, b);

        if (!t)
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[t], true);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));)
            if (*p == 0)
                return false;
    }
    /* block 0's parameters: `param g.p` at its start (no block parameter) */
    const vir::Block entry = f->blocks[0];
    std::array<uint32_t, TAIL_PARAMETERS> params = {};
    uint32_t param_count = 0, i = entry.first;

    if (entry.parameter_count)
        return false;
    for (;
         i < entry.first + entry.insn_count && f->insns[i].op == vir::Op::Param;
         i++) {
        if (f->insns[i].a == vir::GROUP_RESULT ||
            param_count == TAIL_PARAMETERS)
            return false;
        params[param_count++] = i;
    }
    for (uint32_t n = 0; n < site_count; n++) {
        const Site &s = sites[n];

        /* (a pointer may travel as an integer before the slots are values, and the other way) */
        for (uint32_t q = 0; q < param_count; q++) {
            vir::Type have =
                f->insns[argument_value(f, s.call, sig, params[q])].type;
            vir::Type want = f->insns[params[q]].type;

            if (have != want &&
                !(want == vir::Type::Ptr && have == vir::Type::I64) &&
                !(want == vir::Type::I64 && have == vir::Type::Ptr))
                return false;
        }
        if (f->extra[f->insns[s.call].c] !=
            argument_index(sig, vir::signature_group_count(sig[0])))
            return false;
    }
    const uint32_t old_blocks = f->block_count;
    vir::Editor ed(f);
    const uint16_t flags = entry.flags;

    /* the loop's header h: what block 0 held after its parameters, behind a parameter for each */
    uint32_t h = ed.block_add(flags);
    std::array<uint32_t, TAIL_PARAMETERS> header_params = {};
    std::array<uint32_t, TAIL_PARAMETERS + 1> arguments = {};

    for (uint32_t k = 0; k < param_count; k++)
        header_params[k] = ed.insert(
            vir::Insn{.op = vir::Op::Bparam, .type = f->insns[params[k]].type},
            params[k]);
    Accumulator accumulator = {.ed = ed};
    if (operation)
        accumulator.begin(f->insns[operation], entry.first);
    for (uint32_t k = entry.first; k < entry.first + entry.insn_count; k++) {
        if (f->insns[k].op == vir::Op::Param || f->insns[k].op == vir::Op::Nop)
            continue;
        ed.copy(k);
    }
    /* block 0 again: the parameters, and a jump to h with them */
    ed.block_restart(0);
    for (uint32_t k = 0; k < param_count; k++)
        arguments[k] = ed.copy(params[k]);
    /* (after the copies: a copy sends its original's uses to itself) */
    for (uint32_t k = 0; k < param_count; k++)
        ed.replace(params[k], header_params[k]);
    uint32_t jump_count = param_count, list = 0;
    if (operation)
        arguments[jump_count++] = accumulator.start;
    if (jump_count)
        list = vir::extra_add(f, arguments.data(), jump_count);
    ed.insert(
        vir::Insn{
            .op = vir::Op::Br, .type = vir::Type::Void, .a = h, .c = list},
        entry.first);
    /* the calls: their blocks end in a jump to h with the call's arguments */
    for (uint32_t n = 0; n < site_count; n++) {
        const Site &s = sites[n];
        const vir::Block k = f->blocks[s.block];
        uint32_t call = s.call;

        ed.block_restart(s.block);
        for (uint32_t j = k.first; j < k.first + k.insn_count; j++) {
            /* (what reads the call's result is read by nothing now) */
            if (j == k.first + k.insn_count - 1 ||
                returns.is_of_result(s, j, words))
                continue;
            ed.copy(j);
        }
        /* (the argument for each parameter block 0 reads: its group and piece name it) */
        std::array<uint32_t, TAIL_PARAMETERS + 1> values = {};

        for (uint32_t q = 0; q < param_count; q++) {
            values[q] = argument_value(f, call, sig, params[q]);
            vir::Type have = f->insns[values[q]].type;
            vir::Type want = f->insns[params[q]].type;

            if (have == vir::Type::I64 && want == vir::Type::Ptr)
                values[q] = ed.insert(vir::Insn{.op = vir::Op::I2p,
                                                .type = vir::Type::Ptr,
                                                .a = values[q]},
                                      call);
            else if (have == vir::Type::Ptr && want == vir::Type::I64)
                values[q] = ed.insert(vir::Insn{.op = vir::Op::P2i,
                                                .type = vir::Type::I64,
                                                .a = values[q]},
                                      call);
        }
        uint32_t jump_list = 0;
        if (operation)
            values[param_count] = accumulator.parameter;
        for (uint32_t q = 0; q < s.operation_count; q++)
            values[param_count] =
                accumulator.combine(values[param_count], s.others[q], call);
        if (jump_count)
            jump_list = vir::extra_add(f, values.data(), jump_count);
        ed.insert(vir::Insn{.op = vir::Op::Br,
                            .type = vir::Type::Void,
                            .a = h,
                            .c = jump_list},
                  call);
    }
    for (uint32_t b = 1; operation && b < old_blocks; b++) {
        const vir::Block k = f->blocks[b];
        const uint32_t t = vir::block_terminator(f, b);
        bool is_site = false;

        for (uint32_t n = 0; n < site_count; n++)
            is_site = is_site || sites[n].block == b;
        if (is_site || !t || f->insns[t].op != vir::Op::Ret)
            continue;
        ed.block_restart(b);
        for (uint32_t j = k.first; j < t; j++)
            ed.copy(j);
        accumulator.return_make(t);
    }
    ctx->changes += site_count;
    return ed.finish();
}

} // namespace vir
