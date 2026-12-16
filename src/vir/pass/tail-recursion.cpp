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
        at += VIR_GROUP_PIECE_COUNT(sig[3 + 2 * k]);
    return f->extra[f->insns[call].c + 1 + at + f->insns[p].b];
}

/* the register groups' pieces before group g: the index in a call's argument list of piece 0 of g */
uint32_t argument_index(const uint32_t *sig, uint32_t group)
{
    uint32_t at = 0;

    for (uint32_t k = 0; k < group; k++)
        at += VIR_GROUP_PIECE_COUNT(sig[3 + 2 * k]);
    return at;
}

/* the signature has only register groups and a result that is not hidden */
bool signature_plain(const uint32_t *sig)
{
    if (VIR_SIGNATURE_IS_VARIADIC(sig[0]) ||
        VIR_GROUP_KIND(sig[1]) == vir::VirGroupSret)
        return false;
    for (uint32_t k = 0; k < VIR_SIGNATURE_GROUP_COUNT(sig[0]); k++)
        if (VIR_GROUP_KIND(sig[3 + 2 * k]) != vir::VirGroupReg)
            return false;
    return true;
}

constexpr uint32_t TAIL_SITES = 16, TAIL_PARAMETERS = 16;

struct Site {
    uint32_t block, call;
};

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
    const vir::Insn &callee = f->insns[in.a];

    if ((in.flags & vir::VirInsnFlagCallMusttail) ||
        callee.op != vir::Op::Symaddr || callee.a != f->symbol || callee.b ||
        callee.c || in.type == vir::Type::Multi)
        return false;
    uint32_t words = 3 + 2 * VIR_SIGNATURE_GROUP_COUNT(f->extra[f->signature]);

    if (memcmp(&f->extra[in.b], &f->extra[f->signature], 4ul * words) != 0)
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

    for (uint32_t b = 1; b < f->block_count; b++)
        if (uint32_t call = 0; site_find(f, b, &call)) {
            if (site_count == TAIL_SITES)
                return false;
            sites[site_count++] = Site{.block = b, .call = call};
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
        vir::OperandIterator it = {};

        if (!t)
            continue;
        vir::operand_iterator_init(&it, f, &f->insns[t], true);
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
        if (f->insns[i].a == VIR_GROUP_RESULT || param_count == TAIL_PARAMETERS)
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
            argument_index(sig, VIR_SIGNATURE_GROUP_COUNT(sig[0])))
            return false;
    }
    vir::Editor ed(f);
    const uint16_t flags = entry.flags;

    /* the loop's header h: what block 0 held after its parameters, behind a parameter for each */
    uint32_t h = ed.block_add(flags);
    std::array<uint32_t, TAIL_PARAMETERS> header_params = {}, arguments = {};

    for (uint32_t k = 0; k < param_count; k++)
        header_params[k] = ed.insert(
            vir::Insn{.op = vir::Op::Bparam, .type = f->insns[params[k]].type},
            params[k]);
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
    uint32_t list = 0;
    if (param_count)
        list = vir::extra_add(f, arguments.data(), param_count);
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
            if (j == call || j == k.first + k.insn_count - 1)
                continue;
            ed.copy(j);
        }
        /* (the argument for each parameter block 0 reads: its group and piece name it) */
        std::array<uint32_t, TAIL_PARAMETERS> values = {};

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
        if (param_count)
            jump_list = vir::extra_add(f, values.data(), param_count);
        ed.insert(vir::Insn{.op = vir::Op::Br,
                            .type = vir::Type::Void,
                            .a = h,
                            .c = jump_list},
                  call);
    }
    ctx->changes += site_count;
    return ed.finish();
}

} // namespace vir
