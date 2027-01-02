/*
 * chosen-operands (arm64, from -O1): a sum that goes on with a term or without it adds the term or 0.
 *
 *     t = or s, x                            u = select c, x, 0
 *     r = select c, t, s         =>          r = or s, u
 *
 * As many instructions, but the next such sum waits for one operation of this one, not two: the rounds of an
 * unrolled `if (v) set |= 1 << v`.  if-conversion does the same for a sum that a loop carries.
 *
 * Where s is such a sum itself, or the first choice of one: a value that is there before c is gains nothing.  Not
 * where the sum does x itself: a product, an extension, a shift by a constant, an immediate (arm64's `madd`,
 * `add x0, x1, x2, lsl #3`).
 */
#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* r = select c, (s op x), s, or with its ways the other way around */
struct Choice {
    vir::Op op = vir::Op::Add;
    uint32_t sum = 0, term = 0; /* s, x; term 0: none */
    bool if_true = false;
};

class ChosenOperands
{
  public:
    ChosenOperands(vir::Function *function, const uint8_t *use_counts)
        : f(function), uses(use_counts)
    {
        std::fill_n(f->scratch, f->insn_count, 0);
    }
    bool block_search(const vir::Block &k);
    void block_rewrite(vir::Editor *ed, uint32_t b) const;

  private:
    vir::Function *f; /* scratch: 1 for a choice that is made anew */
    const uint8_t *uses;

    bool is_zero(uint32_t v) const
    {
        const vir::Insn &in = f->insns[v];
        return in.op == vir::Op::Iconst && !in.b && !in.c;
    }
    bool is_part_of_sum(vir::Op op, uint32_t x) const;
    Choice find(uint32_t v, uint32_t first) const;
};

/* x is an instruction that the operation does itself */
bool ChosenOperands::is_part_of_sum(vir::Op op, uint32_t x) const
{
    const vir::Insn &in = f->insns[x];

    switch (in.op) {
    case vir::Op::Iconst:
        return true;
    case vir::Op::Mul:
    case vir::Op::Ext:
        return op == vir::Op::Add || op == vir::Op::Sub;
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        return in.b < f->constant_count;
    default:
        return false;
    }
}

Choice ChosenOperands::find(uint32_t v, uint32_t first) const
{
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Select ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64))
        return {};
    for (const bool if_true : {true, false}) {
        const uint32_t joined = if_true ? in.b : in.c,
                       sum = if_true ? in.c : in.b;
        const vir::Insn &join = f->insns[joined];
        if (joined < first || sum < first || uses[joined] != 1 ||
            (join.op != vir::Op::Add && join.op != vir::Op::Sub &&
             join.op != vir::Op::Or && join.op != vir::Op::Xor))
            continue;
        uint32_t term = 0;
        if (join.a == sum)
            term = join.b;
        else if (join.b == sum && join.op != vir::Op::Sub)
            term = join.a;
        if (!term || term == sum || is_part_of_sum(join.op, term))
            continue;
        const vir::Insn &before = f->insns[sum];
        if (f->scratch[sum] || before.op == join.op ||
            (before.op == vir::Op::Select &&
             (is_zero(before.b) || is_zero(before.c))))
            return {
                .op = join.op, .sum = sum, .term = term, .if_true = if_true};
    }
    return {};
}

bool ChosenOperands::block_search(const vir::Block &k)
{
    bool any = false;

    for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
        if (find(v, k.first).term)
            f->scratch[v] = 1, any = true;
    return any;
}

void ChosenOperands::block_rewrite(vir::Editor *ed, uint32_t b) const
{
    const vir::Block old = f->blocks[b];

    ed->block_restart(b);
    for (uint32_t v = old.first; v < old.first + old.insn_count; v++) {
        if (!f->scratch[v]) {
            ed->copy(v);
            continue;
        }
        const Choice choice = find(v, old.first);
        const vir::Insn in = f->insns[v];
        const uint32_t none =
            ed->insert(vir::Insn{.op = vir::Op::Iconst, .type = in.type}, v);
        const uint32_t term =
            ed->insert(vir::Insn{.op = vir::Op::Select,
                                 .type = in.type,
                                 .a = in.a,
                                 .b = choice.if_true ? choice.term : none,
                                 .c = choice.if_true ? none : choice.term},
                       v);
        ed->replace(v, ed->insert(vir::Insn{.op = choice.op,
                                            .type = in.type,
                                            .a = choice.sum,
                                            .b = term},
                                  v));
    }
}

} // namespace

bool chosen_operands_run(vir::Function *f, vir::PassContext *ctx)
{
    const common::AutoFree uses =
        static_cast<uint8_t *>(calloc(f->insn_count, 1));
    if (!uses)
        return false;
    vir::uses_count(f, uses.get());

    ChosenOperands operands(f, uses.get());
    vir::Editor ed(f);
    const uint32_t block_count = f->block_count;
    for (uint32_t b = 0; b < block_count; b++)
        if (operands.block_search(f->blocks[b]))
            operands.block_rewrite(&ed, b);
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
