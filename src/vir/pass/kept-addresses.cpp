#include "kept-addresses.h"

#include <stdlib.h>

#include "common/scoped-cleanup.h"
#include "vir/alias.h"

namespace vir
{

namespace
{

/* calls in calls that are followed, and the largest function that is looked at */
constexpr uint32_t CALLS_DEEP = 4, BODY_MAX = 2000;

const vir::Function *body_of(const vir::PassContext *ctx,
                             const vir::Insn &callee)
{
    if (callee.op != vir::Op::Symaddr || callee.b || callee.c)
        return nullptr;
    if (ctx->called_body)
        return ctx->called_body(ctx->symbol_data, callee.a);
    /* (virtest: a function of the same text) */
    if (!ctx->unit)
        return nullptr;
    for (uint32_t k = 0; k < ctx->unit->functions.size(); k++)
        if (ctx->unit->function_symbols[k] == callee.a)
            return &ctx->unit->functions[k];
    return nullptr;
}

/* both lists are made the same way: as many groups, each of the same kind */
bool signatures_agree(const vir::Function *f, const vir::Insn &call,
                      const vir::Function *g)
{
    const uint32_t *x = &f->extra[call.b], *y = &g->extra[g->signature];
    const uint32_t groups = vir::signature_group_count(x[0]);

    if (x[0] != y[0])
        return false;
    for (uint32_t k = 0; k <= groups; k++)
        if (x[1 + 2 * k] != y[1 + 2 * k])
            return false;
    return true;
}

/* the addresses in one function that are, or are offset from, those asked about */
class Followed
{
  public:
    Followed(const vir::Function *function, const vir::PassContext *context,
             uint32_t deep)
        : g(function), ctx(context), depth(deep),
          marked(static_cast<uint8_t *>(
              calloc(size_t{function->insn_count} + function->slot_count, 1)))
    {
        if (!marked)
            common::out_of_memory();
    }
    void add(uint32_t v)
    {
        changed = changed || !marked[v];
        marked[v] = 1;
    }
    /* one of them may be somewhere when the function returns */
    bool are_kept();
    /* ... when the call returns, which is passed one */
    bool keeps(const vir::Insn &call);

  private:
    bool is_kept_by(const vir::Insn &in, uint32_t i);
    /* v is the address of a variable that holds one */
    bool is_holder(uint32_t v) const
    {
        uint32_t slot = 0;
        int64_t offset = 0;
        return vir::alias::slot_address(g, v, &slot, &offset) &&
               slot < g->slot_count && marked[g->insn_count + slot];
    }

    const vir::Function *g;
    const vir::PassContext *ctx;
    uint32_t depth;
    bool changed = false;
    common::AutoFree<uint8_t> marked; /* per value, then per slot */
};

bool Followed::keeps(const vir::Insn &call)
{
    const uint32_t *list = &g->extra[call.c];
    bool passed = false;

    if (marked[call.a])
        return true;
    for (uint32_t k = 1; k <= list[0]; k++) {
        if (is_holder(list[k]))
            return true;
        passed = passed || marked[list[k]];
    }
    if (!passed)
        return false;
    const vir::Function *h = body_of(ctx, g->insns[call.a]);
    if (!h || depth == CALLS_DEEP || h->insn_count > BODY_MAX ||
        (h->flags & vir::VirFunctionFlagVariadic) ||
        !signatures_agree(g, call, h))
        return true;
    const uint32_t *signature = &g->extra[call.b];
    const uint32_t groups = vir::signature_group_count(signature[0]);
    for (uint32_t k = 0; k < groups; k++)
        /* (what is there is the argument) */
        if (vir::group_kind(signature[3 + 2 * k]) == vir::VirGroupMem &&
            marked[call_argument(g, call, k, 0)])
            return true;
    Followed callee(h, ctx, depth + 1);
    for (uint32_t i = h->constant_count; i < h->insn_count; i++)
        if (h->insns[i].op == vir::Op::Param &&
            marked[call_argument(g, call, h->insns[i].a, h->insns[i].b)])
            callee.add(i);
    return callee.are_kept();
}

/* what instruction i makes of those it reads */
bool Followed::is_kept_by(const vir::Insn &in, uint32_t i)
{
    if (vir::op_is_call(in.op))
        return keeps(in);
    if (in.op == vir::Op::Br) {
        for (uint32_t k = 0; k < g->blocks[in.a].parameter_count; k++) {
            if (is_holder(g->extra[in.c + k]))
                return true;
            if (marked[g->extra[in.c + k]])
                add(g->blocks[in.a].first + k);
        }
        return false;
    }
    bool kept = false;
    vir::Insn read = in;
    vir::value_operands_each(
        const_cast<vir::Function *>(g), /* const_cast: it only reads */
        &read, [&](uint32_t v, uint32_t position) {
            const bool is_access = position == 0 && (in.op == vir::Op::Load ||
                                                     in.op == vir::Op::Store);
            if (is_holder(v)) {
                kept = kept || !is_access;
                if (in.op == vir::Op::Load)
                    add(i);
            }
            if (!marked[v] || is_access)
                return;
            uint32_t slot = 0;
            int64_t offset = 0;
            switch (in.op) {
            case vir::Op::Ptradd:
            case vir::Op::Select:
                add(i);
                return;
            case vir::Op::Icmp:
            case vir::Op::Brif:
                return;
            case vir::Op::Memcpy:
                kept = kept || position > 1;
                return;
            case vir::Op::Memset:
                kept = kept || position > 0;
                return;
            case vir::Op::Store:
                /* (the function's own variable, as the front end has its parameters) */
                if (vir::alias::slot_address(g, in.a, &slot, &offset) &&
                    slot < g->slot_count &&
                    !(g->slot[slot].flags & vir::VirSlotFlagParam)) {
                    add(g->insn_count + slot);
                    return;
                }
                break;
            default:
                break;
            }
            kept = true;
        });
    return kept;
}

bool Followed::are_kept()
{
    do {
        changed = false;
        for (uint32_t i = g->constant_count; i < g->insn_count; i++)
            if (is_kept_by(g->insns[i], i))
                return true;
    } while (changed);
    return false;
}

} // namespace

uint32_t call_argument(const vir::Function *f, const vir::Insn &call,
                       uint32_t group, uint32_t piece)
{
    const uint32_t *signature = &f->extra[call.b];
    const uint32_t *values = &f->extra[call.c + 1];
    uint32_t at = 0;

    if (vir::group_kind(signature[1]) == vir::VirGroupSret) {
        if (group == vir::GROUP_RESULT)
            return values[0];
        at = 1;
    }
    for (uint32_t k = 0; k < group; k++) {
        const uint32_t kind = signature[3 + 2 * k];
        if (vir::group_kind(kind) == vir::VirGroupMem)
            at++;
        else if (vir::group_kind(kind) == vir::VirGroupReg)
            at += vir::group_piece_count(kind);
    }
    return values[at + piece];
}

bool call_keeps_slot(const vir::Function *f, const vir::PassContext *ctx,
                     const vir::Insn &call, uint32_t slot)
{
    Followed caller(f, ctx, 0);
    for (uint32_t v = 1; v < f->constant_count; v++)
        if (f->insns[v].op == vir::Op::Slotaddr && f->insns[v].a == slot)
            caller.add(v);
    return caller.keeps(call);
}

} // namespace vir
