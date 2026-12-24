/*
 * step-compare (from -O1): a compare of a counter with a constant, next to the counter's step and
 * the counter's last use, compares the stepped value instead.
 *
 *     v2:i32 = icmp.eq v1, 0                 v3:i32 = sub v1, 1
 *     v3:i32 = sub v1, 1              =>     v2:i32 = icmp.eq v3, -1
 *     brif v2, b3, b2                        brif v2, b3, b2
 *
 * What `while (n--)` is, whose branch may also read the counter itself.  The subtraction stood
 * between the compare and its branch: its flags were lost, so it was made a value and tested.
 * Behind the step the old value is dead, one register is enough, and x86-64 reads the answer from the subtraction's own
 * flags (arch/x64/vir: a result compared with zero, or with -1 after a step of -1).
 *
 * `x == j` is `x + c == j + c` in wrapping arithmetic.  An order is kept only by a step that does
 * not wrap (nsw, a signed counter of C) and a constant that does not: `n > 0`, `n - 1 >= 0`.
 *
 * The compare moves down to the step, or stays behind it; nothing may read it before.
 */
#include <stdlib.h>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* how far apart the compare and the step may stand */
constexpr uint32_t STEP_WINDOW = 8;

/* what takes the place of a compare, or of the counter in a branch: `step CONDITION constant` */
struct SteppedCompare {
    uint32_t compare = 0, step = 0;
    vir::IntCondition condition = vir::IntCondition::Eq;
    int64_t constant = 0;
};

/* the constant that step p adds to its operand */
bool step_constant(const vir::Function *f, uint32_t p, int64_t *constant)
{
    const vir::Insn &in = f->insns[p];

    if ((in.op != vir::Op::Add && in.op != vir::Op::Sub) ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        !vir::alias::integer_constant(f, in.b, constant) ||
        *constant <= INT32_MIN || *constant > INT32_MAX || !*constant)
        return false;
    if (in.op == vir::Op::Sub)
        *constant = -*constant;
    return true;
}

/* how often instructions [from, to] read v */
uint32_t reads_count(vir::Function *f, uint32_t from, uint32_t to, uint32_t v)
{
    uint32_t count = 0;

    for (uint32_t i = from; i <= to; i++) {
        vir::OperandIterator it{};
        vir::operand_iterator_init(&it, f, &f->insns[i], false);
        while (const uint32_t *o = vir::operand_iterator_next(&it))
            if (*o == v)
                count++;
    }
    return count;
}

/* the condition and constant of compare, or branch, q after the step by `add`; false: no such
   compare */
bool compare_step(const vir::Function *f, uint32_t q, uint32_t p, int64_t add,
                  SteppedCompare *out)
{
    const vir::Insn &compare = f->insns[q];
    vir::IntCondition condition = vir::IntCondition::Ne;
    int64_t j = 0;

    if (compare.a != f->insns[p].a)
        return false;
    if (compare.op == vir::Op::Icmp) {
        if (!vir::alias::integer_constant(f, compare.b, &j) || j < INT32_MIN ||
            j > INT32_MAX)
            return false;
        condition = vir::int_condition(&compare);
    } else if (compare.op != vir::Op::Brif) {
        return false;
    }
    *out = {
        .compare = q, .step = p, .condition = condition, .constant = j + add};
    const bool narrow = f->insns[p].type == vir::Type::I32;
    if (out->condition <= vir::IntCondition::Ne) {
        if (narrow)
            out->constant = static_cast<int32_t>(
                static_cast<uint32_t>(static_cast<uint64_t>(out->constant)));
        return true;
    }
    if (out->condition > vir::IntCondition::Sge ||
        !(f->insns[p].flags & vir::VirInsnFlagNsw) ||
        (narrow && (out->constant < INT32_MIN || out->constant > INT32_MAX)))
        return false;
    /* (with zero the sign tells) */
    if (out->constant == -1 && (out->condition == vir::IntCondition::Sle ||
                                out->condition == vir::IntCondition::Sgt)) {
        out->constant = 0;
        if (out->condition == vir::IntCondition::Sle)
            out->condition = vir::IntCondition::Slt;
        else
            out->condition = vir::IntCondition::Sge;
    }
    return true;
}

/* the compare that step p of the block's instructions [first, last] takes */
bool step_compare_find(vir::Function *f, const uint8_t *uses, uint32_t p,
                       uint32_t first, uint32_t last, SteppedCompare *out)
{
    int64_t add = 0;

    if (!step_constant(f, p, &add))
        return false;
    uint32_t from = first, to = last;
    if (p - first > STEP_WINDOW)
        from = p - STEP_WINDOW;
    if (last - p > STEP_WINDOW)
        to = p + STEP_WINDOW;
    for (uint32_t q = from; q <= to; q++) {
        if (q == p || !compare_step(f, q, p, add, out))
            continue;
        /* (the counter lives on where another instruction reads it behind the step) */
        const uint32_t counter = f->insns[p].a;
        uint32_t known = reads_count(f, first, p, counter);
        if (q > p)
            known++;
        if (known < UINT8_MAX && uses[counter] == known &&
            (q > p || !reads_count(f, q + 1, p, q)))
            return true;
    }
    return false;
}

/* `step CONDITION constant` at the end of the open block */
uint32_t compare_make(vir::Editor &ed, const SteppedCompare &made)
{
    const vir::Type type = ed.f->insns[made.step].type;
    uint32_t high = 0;

    if (type == vir::Type::I64)
        high =
            static_cast<uint32_t>(static_cast<uint64_t>(made.constant) >> 32);
    const uint32_t constant =
        ed.insert(vir::Insn{.op = vir::Op::Iconst,
                            .type = type,
                            .b = static_cast<uint32_t>(made.constant),
                            .c = high},
                  made.step);
    return ed.insert(vir::Insn{.op = vir::Op::Icmp,
                               .type = vir::Type::I32,
                               .flags = static_cast<uint16_t>(made.condition),
                               .a = ed.resolve(made.step),
                               .b = constant},
                     made.step);
}

/* block `old` again, the compare behind the step */
void block_rebuild(vir::Editor &ed, const vir::Block &old,
                   const SteppedCompare &made)
{
    const bool branch = ed.f->insns[made.compare].op == vir::Op::Brif;
    uint32_t stepped = 0;

    for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
        if (i == made.compare && !branch)
            continue;
        const uint32_t copied = ed.copy(i);
        if (i == made.compare)
            ed.f->insns[copied].a = stepped;
        if (i != made.step)
            continue;
        stepped = compare_make(ed, made);
        if (!branch)
            ed.replace(made.compare, stepped);
    }
}

} // namespace

bool step_compare_run(vir::Function *f, vir::PassContext *ctx)
{
    common::AutoFree uses = static_cast<uint8_t *>(calloc(f->insn_count, 1));
    const uint32_t block_count = f->block_count;
    uint32_t moved = 0;

    if (!uses)
        return false;
    vir::uses_count(f, uses.get());
    vir::Editor ed(f);
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t first = old.first + old.parameter_count,
                       end = old.first + old.insn_count;
        SteppedCompare made = {};
        bool found = false;

        /* (one a block: a loop's) */
        for (uint32_t p = first; p < end && !found; p++)
            found = step_compare_find(f, uses.get(), p, first, end - 1, &made);
        if (!found)
            continue;
        ed.block_restart(b);
        block_rebuild(ed, old, made);
        moved++;
    }
    if (!moved)
        return false;
    ctx->changes += moved;
    return ed.finish();
}

} // namespace vir
