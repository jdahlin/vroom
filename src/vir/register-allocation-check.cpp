/*
 * vir_alloc_check (SPEC-vir.md 15.11): the allocation, checked by a forward
 * symbolic walk that knows nothing of how it was made.
 *
 * A location is a register byte (0-255: the two classes and the scratch
 * registers) or a spill slot (256 + slot).  The state maps each location to
 * the value it holds, 0 for none.  Effects, in the order lowering performs
 * them (15.3): a bparam with a register and a slot is stored at the top of
 * its block; the edits at an instruction; the operands are read (each must be
 * in its register, or for an operand the target lets be memory or an
 * immediate, a constant or in its slot); the clobbers; the result written to
 * its register and, when the value has a slot, stored there.  An edge applies
 * its moves in order, then each block parameter's location must hold its
 * argument and is renamed to the parameter.  Block entry states meet by
 * intersection (a location keeps a value only if every incoming edge agrees)
 * and are iterated to a fixed point; when a check failed on the way they run
 * once more on the final states, so a failure means some path reads a wrong
 * value.
 *
 * What an instruction leaves in fixed registers for later ones is in the state
 * from the moment it is there, not from the instruction that names it: each
 * `proj` of a multi-result instruction from that instruction, each `param` from
 * the function's entry, a landing pad's exception and selector from its block's
 * entry (the unwinder writes them in front of the block's edits).  The `proj` or
 * `param` itself then changes nothing: an edit that wrote its register before is
 * what the register holds, and the value's first read fails.
 *
 * An edit or edge move names the value it moves, and lowering copies at that
 * value's width and class: when its source holds another, the destination holds
 * nothing known.
 *
 * Also checked: a spill slot is as large as each value stored in it, a register
 * is of its value's class, fixed operand and result registers, early clobbers, the
 * two-address rule (a result in a register other than the first operand's must
 * not be another operand's, since lowering copies the first operand there
 * first), registers are allocatable, and every callee-saved register written
 * is in the output's set.  Not a fast path: it allocates with calloc.
 */
#include <algorithm>
#include <array>
#include <bit>
#include "common/attributes.h"
#include "vir-internal.h"
#include "vir/register-allocation.h"
#include "common/span.h"
#include "common/fail.h"

namespace vir
{

struct AllocChecker {
    vir::Function *function{};
    const vir::TargetRegisters *registers{};
    const vir::AllocOut *out{};
    common::Buffer *message{};
    uint32_t location_count{}, error_count{}, *names{};
    /* the `proj`s of each multi-result instruction: the first one per producer,
       the next one per `proj`, 0 the end */
    uint32_t *result_first{}, *result_next{};
    std::array<uint64_t, 2> written_count{};
    bool in_worklist{}; /* report (the last round) */
    bool failed{};      /* a check failed before the last round */
    const vir::AllocObserver
        *observer{}; /* alloc_observe's, told the last round's states */
    common::vector<vir::AllocWrite>
        writes; /* the observer's: since the last point */
};

#define VIR_ALLOC_CHECK_SLOT_LOCATION(s) (256u + (s))

static void alloc_check_value_name(const vir::AllocChecker *c, char *o,
                                   uint32_t v)
{
    const vir::Insn *in = &c->function->insns[v];

    if (v < c->function->constant_count) {
        if (in->op == vir::Op::Iconst || in->op == vir::Op::Fconst)
            snprintf(o, 40, "%s 0x%llx", vir::opcode_info(in->op).name,
                     static_cast<unsigned long long>(
                         static_cast<uint64_t>(in->c) << 32 | in->b));
        else
            snprintf(o, 40, "%s(%u)", vir::opcode_info(in->op).name, in->a);
    } else if (c->names[v] != vir::BLOCK_NONE) {
        snprintf(o, 40, "v%u", c->names[v]);
    } else {
        snprintf(o, 40, "#%u", v);
    }
}

/* the last round's state at point k of instruction i (AllocObserver) */
static void alloc_check_observe(vir::AllocChecker *c, uint32_t b, uint32_t i,
                                vir::ObservePoint k, const uint32_t *st)
{
    if (c->observer && c->in_worklist) {
        c->observer->point(c->observer->context, b, i, k, st, c->writes);
        c->writes.clear();
    }
}

/* location l holds value v from here on: every change to a block's state between its points
   goes through here, so that the observer need not look for them */
static void alloc_check_location_set(vir::AllocChecker *c, uint32_t *st,
                                     uint32_t l, uint32_t v)
{
    if (c->observer && c->in_worklist && st[l] != v)
        c->writes.push_back({.location = l, .before = st[l]});
    st[l] = v;
}

static void alloc_check_location_name(char *o, uint32_t l)
{
    if (l >= 256)
        snprintf(o, 16, "ss%u", l - 256);
    else
        vir::alloc_register_name(o, l);
}

VFORMAT(4, 5)
static void alloc_check_failure_add(vir::AllocChecker *c, uint32_t b,
                                    uint32_t i, const char *fmt, ...)
{
    std::array<char, 300> t;
    va_list ap;

    if (!c->in_worklist) {
        c->failed = true;
        return;
    }
    if (c->error_count++ >= 10)
        return;
    va_start(ap, fmt);
    vsnprintf(t.data(), sizeof(t), fmt, ap);
    va_end(ap);
    if (i)
        common::buffer_format_append(
            c->message, "alloc-check: b%u ins %u: %s\n", b, i, t.data());
    else
        common::buffer_format_append(c->message, "alloc-check: b%u: %s\n", b,
                                     t.data());
}

static bool alloc_check_register_is_valid(const vir::AllocChecker *c,
                                          uint32_t r, bool scratch)
{
    if (r == vir::VirRegisterScratch0 || r == vir::VirRegisterScratch1)
        return scratch;
    return r < 128 && (c->registers->alloc[vir::register_class_of(r)] >>
                           vir::register_number(r) &
                       1);
}

static void alloc_check_register_written_mark(vir::AllocChecker *c, uint32_t r)
{
    if (r < 128)
        c->written_count[vir::register_class_of(r)] |=
            1ull << vir::register_number(r);
}

/* the location an operand of the edge or block-top logic means for value v in register byte r */
static uint32_t alloc_check_parameter_location(const vir::AllocChecker *c,
                                               uint32_t q, uint8_t r)
{
    if (r != vir::VirRegisterNone)
        return r;
    return c->out->slot[q] == vir::BLOCK_NONE
               ? vir::BLOCK_NONE
               : VIR_ALLOC_CHECK_SLOT_LOCATION(c->out->slot[q]);
}

/* register r given value v: one of r's class, and a `wide` register holds values of 64
 * bytes only */
static void alloc_check_register_fits(vir::AllocChecker *c, uint32_t b,
                                      uint32_t i, uint32_t r, uint32_t v)
{
    std::array<char, 40> t;
    std::array<char, 16> name;

    if (r >= 128 || !v)
        return;
    if (vir::register_class_of(r) !=
        vir::register_class(c->function->insns[v].type)) {
        vir::alloc_register_name(name.data(), r);
        vir::alloc_check_value_name(c, t.data(), v);
        vir::alloc_check_failure_add(c, b, i,
                                     "%s takes %s, a value of the other class",
                                     name.data(), t.data());
        return;
    }
    if (!(c->registers->wide[vir::register_class_of(r)] >>
              vir::register_number(r) &
          1) ||
        vir::type_size(c->function->insns[v].type) == 64)
        return;
    vir::alloc_register_name(name.data(), r);
    vir::alloc_check_value_name(c, t.data(), v);
    vir::alloc_check_failure_add(
        c, b, i, "%s takes %s, which is not a value of 64 bytes", name.data(),
        t.data());
}

/* value v stored to spill slot s, when the place it is stored from holds it */
static void alloc_check_slot_store(vir::AllocChecker *c, uint32_t b, uint32_t i,
                                   uint32_t *st, uint32_t s, uint32_t held,
                                   uint32_t v)
{
    std::array<char, 40> t;

    if (held != v) {
        vir::alloc_check_location_set(c, st, VIR_ALLOC_CHECK_SLOT_LOCATION(s),
                                      0);
        return;
    }
    vir::alloc_check_location_set(c, st, VIR_ALLOC_CHECK_SLOT_LOCATION(s), v);
    if (vir::type_size(c->function->insns[v].type) <= c->out->slot_sizes[s])
        return;
    vir::alloc_check_value_name(c, t.data(), v);
    vir::alloc_check_failure_add(c, b, i,
                                 "%s is stored in ss%u, which has %u bytes",
                                 t.data(), s, c->out->slot_sizes[s]);
}

/* instructions x and y are the same piece of the same result or argument */
static bool alloc_check_piece_is_same(const vir::Function *f, uint32_t x,
                                      uint32_t y)
{
    const vir::Insn &p = f->insns[x], &q = f->insns[y];

    return x == y || (p.op == q.op && p.a == q.a && p.b == q.b);
}

/* value v (a `proj` or a `param`) is in its fixed register from here on */
static void alloc_check_pending_define(vir::AllocChecker *c, uint32_t v,
                                       uint32_t *st)
{
    vir::RegisterConstraint fx = {};

    fx = vir::fix_none();
    c->registers->fixed(c->function, v, &fx, c->registers->context);
    if (fx.result == vir::VirRegisterNone)
        return; /* (a parameter on the stack; a `proj` without one fails there) */
    vir::alloc_check_location_set(c, st, fx.result, v);
    vir::alloc_check_register_written_mark(c, fx.result);
}

static void alloc_check_results_define(vir::AllocChecker *c, uint32_t producer,
                                       uint32_t *st)
{
    for (uint32_t v = c->result_first[producer]; v; v = c->result_next[v])
        vir::alloc_check_pending_define(c, v, st);
}

static void alloc_check_clobbers_apply(vir::AllocChecker *c,
                                       const vir::RegisterConstraint *fx,
                                       uint32_t *st)
{
    for (size_t cl = 0; cl < 2; cl++) {
        uint64_t m = fx->clobbered[cl] | fx->edge_clobbered[cl];

        while (m) {
            uint32_t r = vir::register_make(cl, std::countr_zero(m));

            m &= m - 1;
            vir::alloc_check_location_set(c, st, r, 0);
            vir::alloc_check_register_written_mark(c, r);
        }
    }
}

/* behind call i, which saves registers itself, the caller-saved ones it does not save hold nothing */
static void alloc_check_kept_apply(vir::AllocChecker *c, uint32_t i,
                                   uint32_t *st)
{
    const vir::AllocKept *first = c->out->kept;
    const vir::AllocKept *end = first + c->out->kept_count;
    const vir::AllocKept *kept = std::lower_bound(
        first, end, i,
        [](const vir::AllocKept &k, uint32_t call) { return k.call < call; });

    if (kept == end || kept->call != i)
        return;
    vir::RegisterConstraint lost = vir::fix_none();
    for (size_t cl = 0; cl < 2; cl++)
        lost.clobbered[cl] = c->registers->alloc[cl] &
                             ~c->registers->callee[cl] & ~kept->live[cl];
    alloc_check_clobbers_apply(c, &lost, st);
}

static bool alloc_check_move_apply(vir::AllocChecker *c, uint32_t *st,
                                   const vir::EdgeMove *m, uint32_t b)
{
    uint32_t d = m->dst, s = m->src;
    std::array<char, 40> t;

    if (d & vir::LOCATION_SLOT) {
        d = VIR_ALLOC_CHECK_SLOT_LOCATION(d & ~vir::LOCATION_SLOT);
    }
    if (s & vir::LOCATION_SLOT) {
        s = VIR_ALLOC_CHECK_SLOT_LOCATION(s & ~vir::LOCATION_SLOT);
    }
    if (d >= c->location_count ||
        (m->kind != vir::VirEditRematerialize && s >= c->location_count) ||
        (d < 256 && !vir::alloc_check_register_is_valid(c, d, true))) {
        vir::alloc_check_failure_add(c, b, 0, "edge move with a bad location");
        return false;
    }
    vir::alloc_check_register_written_mark(c, d);
    switch (m->kind) {
    case vir::VirEditMove:
        if (d >= 256) {
            vir::alloc_check_slot_store(c, b, 0, st, d - 256, st[s], m->value);
            break;
        }
        st[d] = 0;
        if (st[s] == m->value)
            st[d] = m->value;
        vir::alloc_check_register_fits(c, b, 0, d, st[d]);
        break;
    case vir::VirEditRematerialize:
        if (m->value >= c->function->constant_count || !m->value) {
            vir::alloc_check_value_name(c, t.data(), m->value);
            vir::alloc_check_failure_add(
                c, b, 0, "edge rematerializes %s, not a constant", t.data());
        }
        if (d >= 256) {
            vir::alloc_check_slot_store(c, b, 0, st, d - 256, m->value,
                                        m->value);
            break;
        }
        st[d] = m->value;
        vir::alloc_check_register_fits(c, b, 0, d, st[d]);
        break;
    case vir::VirEditExchange: {
        uint32_t x = st[d];

        vir::alloc_check_register_written_mark(c, s);
        st[d] = st[s];
        st[s] = x;
        vir::alloc_check_register_fits(c, b, 0, d, st[d]);
        vir::alloc_check_register_fits(c, b, 0, s, st[s]);
        break;
    }
    default:
        vir::alloc_check_failure_add(c, b, 0, "edge move of kind %u", m->kind);
        return false;
    }
    return true;
}

/* one block from its entry state (in st, changed); calls meet for each edge */
static void alloc_check_block(vir::AllocChecker *c, uint32_t b, uint32_t *st,
                              uint32_t *tmp, uint32_t **ent, bool *seen,
                              uint32_t *wl, uint32_t *nwl, bool *inwl)
{
    vir::Function *f = c->function;
    const vir::AllocOut *o = c->out;
    const vir::Block *k = &f->blocks[b];
    uint32_t pos = o->block_offsets[b],
             e = o->block_offsets[f->block_count + 1 + b],
             eend = o->block_offsets[f->block_count + 2 + b];
    std::array<uint32_t, OPERANDS_MAX> ops;
    std::array<char, 40> t1;
    std::array<char, 40> t2;
    std::array<char, 16> t3;
    uint32_t pad = k->first + k->parameter_count;

    if (pad < k->first + k->insn_count &&
        f->insns[pad].op == vir::Op::Landingpad) {
        vir::RegisterConstraint unwound = {};

        unwound = vir::fix_none();
        c->registers->fixed(f, pad, &unwound, c->registers->context);
        vir::alloc_check_clobbers_apply(c, &unwound, st);
        vir::alloc_check_results_define(c, pad, st);
    }
    for (uint32_t j = 0; j < k->parameter_count; j++) {
        uint32_t q = k->first + j;
        uint8_t r = o->operand_registers[pos++];

        vir::alloc_check_register_fits(c, b, 0, r, q);
        if (r != vir::VirRegisterNone && o->slot[q] != vir::BLOCK_NONE &&
            o->spill_defined[q]) /* the store at the top */
            vir::alloc_check_slot_store(c, b, 0, st, o->slot[q], st[r], q);
    }
    for (uint32_t i = k->first + k->parameter_count;
         i < k->first + k->insn_count; i++) {
        vir::Insn in = f->insns[i];
        vir::RegisterConstraint fx = {};
        vir::OperandIterator it{};
        uint32_t *p = nullptr, n = 0;
        bool swapped = false;
        std::array<uint8_t, OPERANDS_MAX> rr;

        vir::alloc_check_observe(c, b, i, vir::ObservePoint::BeforeEdits, st);

        for (; e < eend && o->edit[e].pos == i; e++) {
            const vir::Edit *d = &o->edit[e];

            if (d->kind == vir::VirEditStore) {
                if (d->value >= f->insn_count ||
                    o->slot[d->value] == vir::BLOCK_NONE) {
                    vir::alloc_check_value_name(c, t1.data(), d->value);
                    vir::alloc_check_failure_add(
                        c, b, i, "store of %s, which has no slot", t1.data());
                } else if (!vir::alloc_check_register_is_valid(c, d->src,
                                                               false)) {
                    vir::alloc_check_failure_add(
                        c, b, i, "store from register byte %u", d->src);
                } else {
                    /* on a path where v is not defined (15.5: liveness over loop ranges
					 * keeps it live there) the register holds something else: the slot
					 * then holds nothing, which only a read can get wrong */
                    vir::alloc_check_slot_store(c, b, i, st, o->slot[d->value],
                                                st[d->src], d->value);
                }
                continue;
            }
            if (d->kind != vir::VirEditSwap &&
                !vir::alloc_check_register_is_valid(c, d->dst, false)) {
                vir::alloc_check_failure_add(
                    c, b, i, "edit writes register byte %u", d->dst);
                continue;
            }
            switch (d->kind) {
            case vir::VirEditReload:
                if (d->value >= f->insn_count ||
                    o->slot[d->value] == vir::BLOCK_NONE) {
                    vir::alloc_check_value_name(c, t1.data(), d->value);
                    vir::alloc_check_failure_add(
                        c, b, i, "reload of %s, which has no slot", t1.data());
                    vir::alloc_check_location_set(c, st, d->dst, 0);
                } else {
                    vir::alloc_check_location_set(c, st, d->dst, 0);
                    if (st[VIR_ALLOC_CHECK_SLOT_LOCATION(o->slot[d->value])] ==
                        d->value)
                        vir::alloc_check_location_set(c, st, d->dst, d->value);
                }
                vir::alloc_check_register_written_mark(c, d->dst);
                vir::alloc_check_register_fits(c, b, i, d->dst, st[d->dst]);
                break;
            case vir::VirEditRematerialize:
                if (!d->value || d->value >= f->constant_count)
                    vir::alloc_check_failure_add(
                        c, b, i, "rematerializes a non-constant");
                vir::alloc_check_location_set(c, st, d->dst, d->value);
                vir::alloc_check_register_written_mark(c, d->dst);
                vir::alloc_check_register_fits(c, b, i, d->dst, st[d->dst]);
                break;
            case vir::VirEditMove:
                if (!vir::alloc_check_register_is_valid(c, d->src, false)) {
                    vir::alloc_check_failure_add(
                        c, b, i, "move from register byte %u", d->src);
                    vir::alloc_check_location_set(c, st, d->dst, 0);
                } else if (st[d->src] == d->value) {
                    vir::alloc_check_location_set(c, st, d->dst, d->value);
                } else {
                    vir::alloc_check_location_set(c, st, d->dst, 0);
                }
                vir::alloc_check_register_written_mark(c, d->dst);
                vir::alloc_check_register_fits(c, b, i, d->dst, st[d->dst]);
                break;
            case vir::VirEditSwap:
                swapped = true;
                break;
            default:
                vir::alloc_check_failure_add(c, b, i, "edit of kind %u",
                                             d->kind);
            }
        }
        vir::alloc_check_observe(c, b, i, vir::ObservePoint::Instruction, st);
        /* fixed() is asked about every instruction here; the allocator
           asks only about the opcodes operand_fixes names, so one that
           fixed() constrains and the table leaves out is a target bug
           (its constraints silently dropped) */
        fx = vir::fix_none();
        c->registers->fixed(f, i, &fx, c->registers->context);
        if (c->registers->operand_fixes &&
            !c->registers->operand_fixes[std::to_underlying(in.op)]) {
            if (!vir::fix_is_clear(&fx))
                vir::alloc_check_failure_add(
                    c, b, i,
                    "the target constrains %s, which its operand_fixes "
                    "leaves out",
                    vir::opcode_info(in.op).name);
            fx = vir::fix_none();
        }
        it = vir::operand_iterator(f, &in, false);
        while ((p = vir::operand_iterator_next(&it)) && n < OPERANDS_MAX) {
            if (f->insns[*p].type == vir::Type::Multi)
                continue; /* a call's results are read by its projs, from registers */
            ops[n] = *p;
            rr[n] = o->operand_registers[pos++];
            n++;
        }
        if (in.op != vir::Op::Br)
            for (uint32_t j = 0; j < n; j++) {
                uint32_t v = ops[j], r = rr[j];
                bool fixd = j < fx.operand_count &&
                            fx.operands[j] != vir::VirRegisterNone;
                bool rest = j >= fx.operand_count &&
                            (fx.flags & vir::VirConstraintFlagRestMemory);
                bool mem = (j < 32 && (fx.mem >> j & 1)) || rest;

                if (r == vir::VirRegisterNone) {
                    bool in_slot =
                        o->slot[v] != vir::BLOCK_NONE &&
                        st[VIR_ALLOC_CHECK_SLOT_LOCATION(o->slot[v])] == v;

                    if (mem && (v < f->constant_count || in_slot))
                        continue;
                    vir::alloc_check_value_name(c, t1.data(), v);
                    if (!mem)
                        vir::alloc_check_failure_add(
                            c, b, i, "operand %u (%s) has no register", j,
                            t1.data());
                    else
                        vir::alloc_check_failure_add(
                            c, b, i, "memory operand %u: %s is not in its slot",
                            j, t1.data());
                    continue;
                }
                /* (the lowering reads it from its slot, or its constant) */
                if (rest) {
                    vir::alloc_check_value_name(c, t1.data(), v);
                    vir::alloc_check_failure_add(
                        c, b, i, "memory operand %u: %s is in a register", j,
                        t1.data());
                    continue;
                }
                if (!vir::alloc_check_register_is_valid(c, r, false)) {
                    vir::alloc_check_failure_add(
                        c, b, i, "operand %u in register byte %u", j, r);
                    continue;
                }
                if (st[r] != v) {
                    vir::alloc_check_value_name(c, t1.data(), v);
                    vir::alloc_register_name(t3.data(), r);
                    if (st[r])
                        vir::alloc_check_value_name(c, t2.data(), st[r]);
                    else
                        strcpy(t2.data(), "nothing");
                    vir::alloc_check_failure_add(
                        c, b, i, "operand %u: %s holds %s, not %s", j,
                        t3.data(), t2.data(), t1.data());
                }
                if (fixd && r != fx.operands[j]) {
                    vir::alloc_register_name(t3.data(), fx.operands[j]);
                    vir::alloc_check_failure_add(
                        c, b, i, "operand %u must be in %s", j, t3.data());
                }
                if (!fixd && (fx.edge_clobbered[vir::register_class_of(r)] >>
                                  vir::register_number(r) &
                              1))
                    vir::alloc_check_failure_add(
                        c, b, i, "operand %u is in an early-clobbered register",
                        j);
            }
        if (in.op !=
            vir::Op::Landingpad) { /* (a pad's: at the block's entry) */
            vir::alloc_check_clobbers_apply(c, &fx, st);
            if (in.op == vir::Op::Call && o->kept_count)
                alloc_check_kept_apply(c, i, st);
            vir::alloc_check_results_define(c, i, st);
        }
        if (in.type != vir::Type::Void && in.type != vir::Type::Multi) {
            uint8_t r = o->operand_registers[pos++];

            if (fx.result != vir::VirRegisterNone &&
                r != vir::VirRegisterNone && r != fx.result) {
                vir::alloc_register_name(t3.data(), fx.result);
                vir::alloc_check_failure_add(c, b, i, "result must be in %s",
                                             t3.data());
            }
            /* a result that has been in its register since before (above) */
            bool pending =
                in.op == vir::Op::Proj ||
                (in.op == vir::Op::Param && fx.result != vir::VirRegisterNone);

            if (in.op == vir::Op::Proj && r != vir::VirRegisterNone &&
                fx.result == vir::VirRegisterNone)
                vir::alloc_check_failure_add(
                    c, b, i, "the target names no register for the result");
            if (r != vir::VirRegisterNone) {
                if (!vir::alloc_check_register_is_valid(c, r, false) ||
                    vir::register_class_of(r) != vir::register_class(in.type)) {
                    vir::alloc_check_failure_add(
                        c, b, i, "result in register byte %u", r);
                } else {
                    vir::alloc_check_register_fits(c, b, i, r, i);
                    if ((fx.flags & vir::VirConstraintFlagTied) && n >= 1) {
                        uint32_t first = 0;
                        if (swapped && n >= 2) {
                            first = 1;
                        } else {
                            first = 0;
                        }

                        if (r != rr[first])
                            for (uint32_t j = 0; j < n; j++)
                                if (j != first && rr[j] == r)
                                    vir::alloc_check_failure_add(
                                        c, b, i,
                                        "two-address result in operand %u's "
                                        "register",
                                        j);
                    }
                    if (!pending || alloc_check_piece_is_same(f, st[r], i))
                        vir::alloc_check_location_set(c, st, r, i);
                    vir::alloc_check_register_written_mark(c, r);
                }
            }
            if (o->slot[i] != vir::BLOCK_NONE && o->spill_defined[i]) {
                if (r == vir::VirRegisterNone)
                    vir::alloc_check_failure_add(
                        c, b, i,
                        "a value with a slot is defined without a register");
                uint32_t held = 0;

                if (r != vir::VirRegisterNone)
                    held = st[r];
                vir::alloc_check_slot_store(c, b, i, st, o->slot[i], held, i);
            }
        }
        vir::alloc_check_observe(c, b, i, vir::ObservePoint::After, st);
        if (swapped &&
            !((fx.flags & vir::VirConstraintFlagCommutative) && n >= 2))
            vir::alloc_check_failure_add(
                c, b, i, "operands swapped on a non-commutative instruction");
        if (i + 1 == k->first + k->insn_count) { /* the terminator: the edges */
            uint32_t kk = 0;

            vir::OperandIterator bi = vir::operand_iterator(f, &in, true);
            while ((p = vir::operand_iterator_next(&bi))) {
                uint32_t to = *p, ei = o->edge_indices[o->slot_offsets[b] + kk];
                const vir::Block *tk = &f->blocks[to];

                memcpy(tmp, st, static_cast<size_t>(c->location_count) * 4);
                if (ei != vir::BLOCK_NONE)
                    for (uint32_t m = 0; m < o->edge[ei].count; m++)
                        vir::alloc_check_move_apply(
                            c, tmp, &o->move[o->edge[ei].first + m], b);
                for (uint32_t j = 0; j < tk->parameter_count; j++) {
                    uint32_t
                        q = tk->first + j,
                        l = vir::alloc_check_parameter_location(
                            c, q,
                            o->operand_registers[o->block_offsets[to] + j]);
                    uint32_t a = 0;
                    if (in.op == vir::Op::Br) {
                        a = f->extra[in.c + j];
                    } else {
                        a = 0;
                    }

                    if (l == vir::BLOCK_NONE)
                        continue; /* unused parameter: nowhere */
                    if (tmp[l] != a) {
                        vir::alloc_check_value_name(c, t1.data(), q);
                        vir::alloc_check_value_name(c, t2.data(), a);
                        vir::alloc_check_location_name(t3.data(), l);
                        vir::alloc_check_failure_add(
                            c, b, 0,
                            "edge to b%u: %s (%s) does "
                            "not hold the argument %s",
                            to, t1.data(), t3.data(), t2.data());
                    }
                    tmp[l] = q;
                }
                /* meet */
                {
                    uint32_t *en = ent[to];
                    bool ch = false;

                    if (!seen[to]) {
                        memcpy(en, tmp,
                               static_cast<size_t>(c->location_count) * 4);
                        seen[to] = ch = true;
                    } else {
#if defined(__x86_64__) && defined(__has_attribute)
#if __has_attribute(code_align)
                        /* Keep the hot state-merge path within one cache line. */
                        VCODE_ALIGN64
#endif
#endif
                        for (uint32_t l = 0; l < c->location_count; l++)
                            if (en[l] && en[l] != tmp[l]) {
                                en[l] = 0;
                                ch = true;
                            }
                    }
                    if (ch && !inwl[to]) {
                        inwl[to] = true;
                        wl[(*nwl)++] = to;
                    }
                }
                kk++;
            }
        }
    }
}

/* after a returns-twice call, a slot belongs to one value (15.11) */
static void alloc_check_private_slots(vir::AllocChecker *c)
{
    const vir::Function *f = c->function;
    auto *owner = static_cast<uint32_t *>(
        malloc((c->out->spill_count + 1) * sizeof(uint32_t)));

    if (!owner)
        abort();
    for (uint32_t s = 0; s <= c->out->spill_count; s++)
        owner[s] = vir::BLOCK_NONE;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        uint32_t s = c->out->slot[v];

        if (s == vir::BLOCK_NONE || s >= c->out->spill_count)
            continue;
        if (owner[s] == vir::BLOCK_NONE)
            owner[s] = v;
        else
            vir::alloc_check_failure_add(
                c, 0, 0,
                "returns-twice function: values %u and %u share spill slot %u",
                owner[s], v, s);
    }
    free(owner);
}

static uint32_t alloc_check_run(vir::Function *f,
                                const vir::TargetRegisters *rg,
                                const vir::AllocOut *o, common::Buffer *msg,
                                bool returns_twice,
                                const vir::AllocObserver *observer)
{
    vir::AllocChecker c = {.function = f,
                           .registers = rg,
                           .out = o,
                           .message = msg,
                           .location_count = 256 + o->spill_count,
                           .error_count = 0,
                           .names = nullptr,
                           .result_first = nullptr,
                           .result_next = nullptr,
                           .written_count = {0, 0},
                           .in_worklist = false,
                           .failed = false,
                           .observer = observer,
                           .writes = {}};
    uint32_t nb = f->block_count, *wl = nullptr, nwl = 0, *st = nullptr,
             *tmp = nullptr, **ent = nullptr, n = 0;
    bool *seen = nullptr, *inwl = nullptr;

    if (!nb)
        return 0;
    c.names = static_cast<uint32_t *>(calloc(f->insn_count, 4));
    ent = static_cast<uint32_t **>(calloc(nb, sizeof(*ent)));
    seen = static_cast<bool *>(calloc(nb, 1));
    inwl = static_cast<bool *>(calloc(nb, 1));
    wl = static_cast<uint32_t *>(calloc(nb, 4));
    st = static_cast<uint32_t *>(calloc(c.location_count, 4));
    tmp = static_cast<uint32_t *>(calloc(c.location_count, 4));
    c.result_first = static_cast<uint32_t *>(calloc(f->insn_count, 4));
    c.result_next = static_cast<uint32_t *>(calloc(f->insn_count, 4));
    if (!c.names || !c.result_first || !c.result_next || !ent || !seen ||
        !inwl || !wl || !st || !tmp)
        common::out_of_memory();
    for (uint32_t i = 0; i < f->insn_count; i++)
        c.names[i] = vir::BLOCK_NONE;
    for (uint32_t b = 0; b < nb; b++) {
        for (uint32_t i = f->blocks[b].first;
             i < f->blocks[b].first + f->blocks[b].insn_count; i++)
            if (f->insns[i].type != vir::Type::Void)
                c.names[i] = n++;
        ent[b] = static_cast<uint32_t *>(calloc(c.location_count, 4));
        if (!ent[b])
            common::out_of_memory();
    }
    for (uint32_t i = f->insn_count; i-- > f->constant_count;)
        if (f->insns[i].op == vir::Op::Proj) {
            c.result_next[i] = c.result_first[f->insns[i].a];
            c.result_first[f->insns[i].a] = i;
        }
    for (uint32_t i = f->blocks[0].first;
         i < f->blocks[0].first + f->blocks[0].insn_count; i++)
        if (f->insns[i].op == vir::Op::Param)
            vir::alloc_check_pending_define(&c, i, ent[0]);
    seen[0] = inwl[0] = true;
    /* the first block waiting, in the blocks' order, so that a block is visited
       after its predecessors but for back edges; terminates because states
       only lose entries */
    for (uint32_t b = 0; b < nb;) {
        if (!inwl[b]) {
            b++;
            continue;
        }
        inwl[b] = false;
        memcpy(st, ent[b], static_cast<size_t>(c.location_count) * 4);
        vir::alloc_check_block(&c, b, st, tmp, ent, seen, wl, &nwl, inwl);
        while (nwl)
            b = std::min(b, wl[--nwl]);
    }
    for (uint32_t b = 0; b < nb; b++)
        if (!seen[b])
            c.failed = true;
    /* A block's last visit above had its final entry state, so when no visit
       failed the last round would find nothing: it is there to report. */
    c.in_worklist = true;
    for (uint32_t b = 0; b < nb && (c.failed || observer); b++) {
        if (!seen[b]) {
            vir::alloc_check_failure_add(&c, b, 0, "not reached");
            continue;
        }
        memcpy(st, ent[b], static_cast<size_t>(c.location_count) * 4);
        vir::alloc_check_block(&c, b, st, tmp, ent, seen, wl, &nwl, inwl);
    }
    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        if (f->insns[i].op == vir::Op::Setjmp)
            returns_twice = true;
    if (returns_twice)
        alloc_check_private_slots(&c);
    for (int cl = 0; cl < 2; cl++) {
        uint64_t m = c.written_count[static_cast<size_t>(cl)] &
                     rg->callee[static_cast<size_t>(cl)] &
                     ~o->callee[static_cast<size_t>(cl)];

        if (m)
            vir::alloc_check_failure_add(
                &c, 0, 0, "callee-saved %s%d written but not in the used set",
                cl ? "f" : "r", std::countr_zero(m));
    }
    if (c.error_count > 10)
        common::buffer_format_append(
            msg, "alloc-check: ... %u failures in all\n", c.error_count);
    for (auto *entry : common::vspan(ent, nb))
        free(entry);
    free(ent);
    free(seen);
    free(inwl);
    free(wl);
    free(st);
    free(tmp);
    free(c.names);
    free(c.result_first);
    free(c.result_next);
    c.writes.release();
    return c.error_count;
}

uint32_t alloc_check(vir::Function *f, const vir::TargetRegisters *rg,
                     const vir::AllocOut *o, common::Buffer *msg,
                     bool returns_twice)
{
    return vir::alloc_check_run(f, rg, o, msg, returns_twice, nullptr);
}

void alloc_observe(vir::Function *f, const vir::TargetRegisters *rg,
                   const vir::AllocOut *o, const vir::AllocObserver *observer)
{
    common::Buffer discarded = {.p = nullptr};

    vir::alloc_check_run(f, rg, o, &discarded, false, observer);
    free(discarded.p);
}

} // namespace vir
