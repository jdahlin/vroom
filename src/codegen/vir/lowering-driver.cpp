/* The lowering driver (lowering-driver.h): the block loop, the allocator's edits, the edge blocks and the layout, for both targets. */
#include "lowering-driver.h"
#include "common/span.h"

/* callee k (a symbol's address) returns twice: setjmp headers do not universally attach returns_twice to their declaration */
VPRIV bool virbuild_call_returns_twice(codegen_context *e,
                                       const vir::Insn *callee)
{
    cc::Context *c = e->compile_context;
    uint32_t s;

    if (callee->op != vir::VIR_OP_SYMADDR ||
        CODEGEN_REFERENCE_KIND(callee->a) != CODEGEN_REFERENCE_SYMBOL)
        return false;
    s = codegen_symbol_canonical(c, CODEGEN_REFERENCE_INDEX(callee->a));
    return (codegen_symbol_attributes(c, s)->flags &
            CC_ATTRIBUTE_FLAG_TAIL_RETURNS_TWICE) ||
           CODEGEN_IDENTIFIER_IS(c->syms[s].name, "setjmp") ||
           CODEGEN_IDENTIFIER_IS(c->syms[s].name, "_setjmp") ||
           CODEGEN_IDENTIFIER_IS(c->syms[s].name, "sigsetjmp") ||
           CODEGEN_IDENTIFIER_IS(c->syms[s].name, "__sigsetjmp");
}

/* the edits at position pos, from *ei on */
static void virbuild_edits(const virbuild_lowering *d, uint32_t *ei,
                           uint32_t end, uint32_t pos)
{
    const vir::AllocOut *o = d->o;

    for (; *ei < end && o->edit[*ei].pos == pos; ++*ei)
        d->target->edit(d->ctx, &o->edit[*ei]);
}

VPRIV void virbuild_lower_edge_block(const virbuild_lowering *d, uint32_t label,
                                     uint32_t g)
{
    d->target->label(d->ctx, label);
    d->target->edge_moves(d->ctx, g);
}

VPRIV void virbuild_lower_block(const virbuild_lowering *d, uint32_t b)
{
    const virbuild_lowering_target *t = d->target;
    void *ctx = d->ctx;
    vir::Function *f = d->f;
    const vir::AllocOut *o = d->o;
    const vir::Block *k = &f->blocks[b];
    uint32_t pos = o->block_offsets[b],
             ei = o->block_offsets[f->block_count + 1 + b],
             eend = o->block_offsets[f->block_count + 2 + b];
    uint32_t first = k->first + (t->params_in_loop ? 0 : k->parameter_count),
             last = k->first + k->insn_count;
    uint32_t run =
        0; /* -g: the run of f->locations of instruction i (the last that starts at or before it) */

    if (d->row && f->location_count) {
        uint32_t lo = 0, hi = f->location_count;

        while (hi - lo > 1) {
            uint32_t m = lo + (hi - lo) / 2;

            if (f->locations[m].first <= first)
                lo = m;
            else
                hi = m;
        }
        run = lo;
    }

    t->block_begin(ctx, b);
    if (!t->params_in_loop)
        for (uint32_t q = 0; q < k->parameter_count; q++) {
            uint8_t r = o->operand_registers[pos++];
            uint32_t v = k->first + q;

            if (o->slot[v] != VIR_BLOCK_NONE && o->spill_defined[v] &&
                r != vir::VIR_REGISTER_NONE)
                t->result_spill(ctx, r, o->slot[v]);
        }
    for (uint32_t i = first; i < last; i++) {
        vir::Insn x = f->insns[i];
        vir::OperandIterator it;
        uint32_t *p, n = 0;
        uint8_t res = vir::VIR_REGISTER_NONE;
        bool result =
            x.type != vir::VIR_TYPE_VOID && x.type != vir::VIR_TYPE_MULTI;

        if (d->skip_at && i == *d->skip_at)
            break;
        if (d->row &&
            f->location_count) { /* (before the edits: they are this instruction's) */
            bool start = i == first;

            while (run + 1 < f->location_count &&
                   f->locations[run + 1].first <= i)
                run++, start = true;
            if (start && f->locations[run].first <= i)
                d->row(d->row_e, f->locations[run].source_location);
        }
        virbuild_edits(d, &ei, eend, i);
        vir::operand_iterator_init(&it, f, &x, false);
        if (t->skip_multi_operands) {
            while ((p = vir::operand_iterator_next(&it))) {
                if (f->insns[*p].type == vir::VIR_TYPE_MULTI)
                    continue;
                if (n == d->max_operands)
                    t->fail(ctx, VIRBUILD_FAILURE(too_many_operands));
                d->operand_value[n] = *p;
                d->operand_reg[n++] = o->operand_registers[pos++];
            }
            if (result)
                res = o->operand_registers[pos++];
            t->instruction(ctx, b, i, d->operand_reg, n, res);
        } else {
            while ((p = vir::operand_iterator_next(&it)))
                n += f->insns[*p].type != vir::VIR_TYPE_MULTI;
            if (result)
                res = o->operand_registers[pos + n];
            t->instruction(ctx, b, i, &o->operand_registers[pos], n, res);
            pos += n + result;
        }
        /* (an invoke ends its block: its lowering stores the result, before the jump) */
        if (res != vir::VIR_REGISTER_NONE && o->slot[i] != VIR_BLOCK_NONE &&
            o->spill_defined[i] && x.op != vir::VIR_OP_INVOKE)
            t->result_spill(ctx, res, o->slot[i]);
    }
    if (t->edits_at_block_end)
        virbuild_edits(d, &ei, eend, last);
    if (t->block_end)
        t->block_end(ctx, b);
}

/* whether a block of b's loop that the layout puts at or after b jumps back to it: the top
 * of a loop as laid out (after rotation, not the loop's header) */
static bool virbuild_block_tops_loop(const virbuild_lowering *d, uint32_t b)
{
    const vir::Function *f = d->f;
    const vir::Block *k = &f->blocks[b];

    if (d->lp->inner[b] == VIR_BLOCK_NONE)
        return false;
    for (uint32_t i = 0; i < k->predecessor_count; i++)
        if (d->position[f->extra[k->predecessor_first + i]] >= d->position[b])
            return true;
    return false;
}

VPRIV void virbuild_lower_body(const virbuild_lowering *d)
{
    const virbuild_lowering_target *t = d->target;
    vir::Function *f = d->f;

    vir::layout_chases_compute(f, d->o, d->chase, d->path);
    vir::layout_order(f, d->lp, d->chase, d->rotate && d->optimize, d->order,
                      d->position, d->rotation);
    if (t->order_adjust)
        t->order_adjust(d->ctx);
    if (t->body_begin)
        t->body_begin(d->ctx);
    for (auto entry : common::vspan(d->order, f->block_count)) {
        uint32_t b = entry;

        if (b && d->chase[b] != b)
            continue; /* (a block every branch goes past: not emitted) */
        if (t->loop_align && d->optimize && virbuild_block_tops_loop(d, b))
            t->loop_align(d->ctx);
        t->label(d->ctx, d->block_label[b]);
        t->block_enter(d->ctx, b);
        virbuild_lower_block(d, b);
    }
    if (t->after_blocks)
        t->after_blocks(d->ctx);
}

/*
 * Why the function's calls cannot be sibling calls (NULL: those right before a ret can):
 * the callee must not see the frame, so no slot's address may leave the loads, stores
 * and copies that use it (as LLVM's TailCallElim: no escaping alloca); one stored in the frame
 * itself does not, but then what is loaded from that slot counts as such an address.  d (one byte per instruction) may
 * arrive with the instructions already marked that are addresses in the frame.
 */
VPRIV const char *virbuild_tail_call_reason(codegen_context *e,
                                            const vir::Function *f, uint8_t *d)
{
    bool ch = true;
    /* the slots a frame address is stored in (bit 63: some slot not known):
       what is loaded from one of them may be such an address */
    uint64_t holds_address = 0;
    auto in_frame = [&](uint32_t v) {
        return f->insns[v].op == vir::VIR_OP_SLOTADDR || d[v];
    };
    auto slot_bit = [&](uint32_t v) {
        while (f->insns[v].op == vir::VIR_OP_PTRADD)
            v = f->insns[v].a;
        if (f->insns[v].op != vir::VIR_OP_SLOTADDR || f->insns[v].a >= 63)
            return uint64_t{1} << 63;
        return uint64_t{1} << f->insns[v].a;
    };
    auto may_hold_address = [&](uint32_t v) {
        uint64_t bit = slot_bit(v), unknown = uint64_t{1} << 63;
        if (bit == unknown)
            return holds_address != 0;
        return (holds_address & (bit | unknown)) != 0;
    };

    while (ch) {
        ch = false;
        for (const auto &block : f->blocks_range())
            for (uint32_t i = block.first; i < block.first + block.insn_count;
                 i++) {
                vir::Insn x = f->insns[i];
                vir::OperandIterator it;
                uint32_t *p;

                if (x.op == vir::VIR_OP_ASM || x.op == vir::VIR_OP_ASMGOTO ||
                    x.op == vir::VIR_OP_FRAMEADDR ||
                    x.op == vir::VIR_OP_RETADDR ||
                    x.op == vir::VIR_OP_STACKSAVE ||
                    x.op == vir::VIR_OP_VA_START)
                    return "asm or the frame's address";
                if (x.op == vir::VIR_OP_SETJMP)
                    return "a call that returns twice";
                if (x.op == vir::VIR_OP_ALLOCA ||
                    x.op == vir::VIR_OP_STACKRESTORE)
                    return "memory below the frame (alloca)";
                if (vir::op_is_call(x.op) &&
                    virbuild_call_returns_twice(e, &f->insns[x.a]))
                    return "a call that returns twice";
                if (x.op == vir::VIR_OP_LOAD && in_frame(x.a) && !d[i] &&
                    (x.type == vir::VIR_TYPE_I64 ||
                     x.type == vir::VIR_TYPE_PTR ||
                     x.type == vir::VIR_TYPE_I64X2 ||
                     x.type == vir::VIR_TYPE_I64X4 ||
                     x.type == vir::VIR_TYPE_I64X8) &&
                    may_hold_address(x.a)) {
                    d[i] = 1;
                    ch = true;
                }
                if (x.op == vir::VIR_OP_MEMCPY && in_frame(x.b) &&
                    may_hold_address(x.b)) {
                    if (!in_frame(x.a))
                        return "a slot's address escapes";
                    uint64_t bit = slot_bit(x.a);
                    ch |= !(holds_address & bit);
                    holds_address |= bit;
                }
                vir::operand_iterator_init(&it, VUNCONST(vir::Function *, f),
                                           &x, false);
                while ((p = vir::operand_iterator_next(&it))) {
                    if (!in_frame(*p))
                        continue;
                    if (x.op == vir::VIR_OP_STORE && it.pos == 1 &&
                        in_frame(x.a)) {
                        uint64_t bit = slot_bit(x.a);
                        ch |= !(holds_address & bit);
                        holds_address |= bit;
                    } else if (x.op == vir::VIR_OP_BR) {
                        /* (to a block parameter, which is such an address too) */
                        const vir::Block *next = &f->blocks[x.a];

                        for (uint32_t q = 0; q < next->parameter_count; q++)
                            if (f->extra[x.c + q] == *p &&
                                !d[next->first + q]) {
                                d[next->first + q] = 1;
                                ch = true;
                            }
                    } else if ((x.op == vir::VIR_OP_PTRADD ||
                                x.op == vir::VIR_OP_P2I ||
                                x.op == vir::VIR_OP_I2P) &&
                               it.pos == 0) {
                        ch |= !d[i];
                        d[i] = 1;
                    } else if (!(((x.op == vir::VIR_OP_LOAD ||
                                   x.op == vir::VIR_OP_STORE ||
                                   x.op == vir::VIR_OP_MEMSET) &&
                                  it.pos == 0) ||
                                 (x.op == vir::VIR_OP_MEMCPY && it.pos <= 1))) {
                        return "a slot's address escapes";
                    }
                }
            }
    }
    return nullptr;
}

/* from j in block k: past the instructions that only pass *res on (i2p, p2i; under ret32
 * trunc to i32 and ext.4: the low half is the result, the upper half unspecified), *res
 * following them; the first other instruction */
static uint32_t virbuild_pass_through_skip(const vir::Function *f, bool ret32,
                                           const vir::Block *k, uint32_t j,
                                           uint32_t *res)
{

    for (; j < k->first + k->insn_count && f->insns[j].a == *res; j++) {
        const vir::Insn *x = &f->insns[j];

        if (!(x->op == vir::VIR_OP_I2P || x->op == vir::VIR_OP_P2I ||
              (ret32 &&
               ((x->op == vir::VIR_OP_TRUNC && x->type == vir::VIR_TYPE_I32) ||
                (x->op == vir::VIR_OP_EXT &&
                 VIR_INSN_FLAG_WIDTH_LOG2(x->flags) == 2)))))
            break;
        *res = j;
    }
    return j;
}

/* v without the instructions that only pass a value on (virbuild_pass_through_skip's): a reader may name the
 * value under them, since the lowering reads through i2p and p2i */
static uint32_t virbuild_pass_through_value(const vir::Function *f, bool ret32,
                                            uint32_t v)
{
    for (;;) {
        const vir::Insn *x = &f->insns[v];

        if (!(x->op == vir::VIR_OP_I2P || x->op == vir::VIR_OP_P2I ||
              (ret32 &&
               ((x->op == vir::VIR_OP_TRUNC && x->type == vir::VIR_TYPE_I32) ||
                (x->op == vir::VIR_OP_EXT &&
                 VIR_INSN_FLAG_WIDTH_LOG2(x->flags) == 2)))))
            return v;
        v = x->a;
    }
}

/* a call of several results (a record in two registers) at i, in b, is a sibling call: the
 * results taken out in order, and returned in that order and no other (so each is already in
 * the register this function returns it in), also through brs to blocks that only pass them on */
static bool virbuild_call_results_returned(const vir::Function *f, uint32_t b,
                                           uint32_t i)
{
    const vir::Block *k = &f->blocks[b];
    uint32_t value[8], count = 0, j;

    for (j = i + 1; j < k->first + k->insn_count && count < 8 &&
                    f->insns[j].op == vir::VIR_OP_PROJ && f->insns[j].a == i &&
                    f->insns[j].b == count;
         j++)
        value[count++] = j;
    if (!count)
        return false;
    for (int hop = 0; hop <= 4; hop++) {
        const vir::Insn *t;

        /* a store to this frame's own slot (the results kept in the
           walker's record): nothing reads it once the function returns */
        while (j < k->first + k->insn_count &&
               f->insns[j].op == vir::VIR_OP_STORE &&
               !(f->insns[j].flags & vir::VIR_INSN_FLAG_VOL) &&
               f->insns[f->insns[j].a].op == vir::VIR_OP_SLOTADDR)
            j++;
        if (j >= k->first + k->insn_count)
            return false;
        t = &f->insns[j];
        if (t->op == vir::VIR_OP_RET) {
            if (f->extra[t->c] != count)
                return false;
            for (uint32_t n = 0; n < count; n++)
                if (f->extra[t->c + 1 + n] != value[n])
                    return false;
            return true;
        }
        if (t->op != vir::VIR_OP_BR)
            return false;
        const vir::Block *next = &f->blocks[t->a];

        for (auto &entry : common::vspan(value, count)) {
            uint32_t q = 0;

            while (q < next->parameter_count && f->extra[t->c + q] != entry)
                q++;
            if (q == next->parameter_count)
                return false;
            entry = next->first + q;
        }
        k = next;
        j = next->first + next->parameter_count;
    }
    return false;
}

/* the call at i, in b, is a sibling call: what the ret after it returns is its result (or
 * nothing), also through brs to blocks of only what passes the result on */
VPRIV bool virbuild_call_is_sibling(codegen_context *e, const vir::Function *f,
                                    bool ret32, bool tail, uint32_t b,
                                    uint32_t i)
{
    const vir::Block *k = &f->blocks[b];
    const vir::Insn *r, *t = &f->insns[f->insns[i].a];
    uint32_t res = i, j;

    if (f->insns[i].op ==
        vir::VIR_OP_INVOKE) /* (its frame must stay for the landing pad) */
        return false;
    if (!tail || (t->op == vir::VIR_OP_SYMADDR &&
                  CODEGEN_REFERENCE_KIND(t->a) == CODEGEN_REFERENCE_SYMBOL &&
                  !em_tail_target_ok(e, codegen_symbol_canonical(
                                            e->compile_context,
                                            CODEGEN_REFERENCE_INDEX(t->a)))))
        return false;
    /* a result in memory: the callee writes where this call says, which a
       jump would not tell it (arm64's x8 is no argument register of a tail
       call; x86-64 would return that address, not this function's own) */
    if (VIR_GROUP_KIND(f->extra[f->insns[i].b + 1]) == vir::VIR_GROUP_SRET)
        return false;
    if (f->insns[i].type == vir::VIR_TYPE_MULTI)
        return virbuild_call_results_returned(f, b, i);
    j = virbuild_pass_through_skip(f, ret32, k, i + 1, &res);
    for (int hop = 0;; hop++) {
        uint32_t q;

        if (j >= k->first + k->insn_count)
            return false;
        r = &f->insns[j];
        if (r->op != vir::VIR_OP_BR || hop == 4)
            break;
        k = &f->blocks[r->a];
        for (q = 0; q < k->parameter_count &&
                    virbuild_pass_through_value(f, ret32, f->extra[r->c + q]) !=
                        virbuild_pass_through_value(f, ret32, res);
             q++)
            ;
        if (q < k->parameter_count)
            res = k->first + q; /* (else the ret may name the value itself) */
        j = virbuild_pass_through_skip(f, ret32, k,
                                       k->first + k->parameter_count, &res);
    }
    if (r->op != vir::VIR_OP_RET)
        return false;
    return !f->extra[r->c] ||
           (f->extra[r->c] == 1 &&
            virbuild_pass_through_value(f, ret32, f->extra[r->c + 1]) ==
                virbuild_pass_through_value(f, ret32, res));
}
