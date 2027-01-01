/*
 * A synthetic register target for testing the allocator: N integer and M float registers, the
 * top C and D of them callee-saved, and optionally x86-64's constraints.
 *
 *   integer registers r0..r(N-1), float f0..f(M-1) (bytes 64..)
 *   calls: integer arguments in r0..r(min(N-C-1, 6)-1) (one caller-saved
 *          register stays free for the callee's address), float arguments
 *          in f0..f(min(M-D, 8)-1), a group that does not fit goes on the
 *          stack as a whole; the SRET pointer takes the first integer
 *          register; results in r0, r1 and f0, f1; every caller-saved
 *          register is clobbered; `param` and `ret` use the same registers
 *   asm:   each operand's register is in its descriptor (bits 8-15), any
 *          allocatable one; the outputs' are clobbered
 *   landingpad: the exception in r0, the selector in r1; every caller-saved
 *          register is clobbered
 *   x86:   two-address integer and float arithmetic (the result in the
 *          first operand's register), shift counts in r2, division with the
 *          dividend and quotient in r0, the remainder in r1, r1 written
 *          before the divisor is read; switch writes r0 after reading the selector
 *          and r1 before it
 *   both:  a constant second operand of an integer operation, a constant
 *          stored value and a direct callee are immediates
 *
 * Minimum: N >= 3 with C <= N - 2, M >= 2 with D <= M - 2.
 */
#include <array>
#include "vir-internal.h"
#include "vir/register-allocation.h"
#include "vir/synthetic-target.h"

namespace vir
{

static bool synth_value_is_integer_constant(const vir::Function *f, uint32_t v)
{
    return v && v < f->constant_count && f->insns[v].op == vir::Op::Iconst;
}

/* the register of each value word of a signature's argument list (call order: SRET pointer,
 * then the groups), VIR_REGISTER_NONE for the stack; *nw words */
static uint32_t synth_arguments_assign(const vir::SyntheticTarget *t,
                                       const vir::Function *f, uint32_t sig,
                                       uint8_t *reg, uint32_t max,
                                       uint32_t *grp0)
{
    const uint32_t *w = &f->extra[sig];
    uint32_t ng = vir::signature_group_count(w[0]), nw = 0, ri = 0, fi = 0;

    if (vir::group_kind(w[1]) == vir::VirGroupSret) {
        if (nw < max) {
            if (ri < t->allocatable_integer_count) {
                reg[nw] = vir::register_make(0, ri);
            } else {
                reg[nw] = vir::VirRegisterNone;
            }
        }
        ri += ri < t->allocatable_integer_count;
        nw++;
    }
    for (uint32_t g = 0; g < ng; g++) {
        uint32_t w0 = w[3 + 2 * g], k = vir::group_kind(w0),
                 np = vir::group_piece_count(w0), ni = 0, nf = 0;

        if (grp0)
            grp0[g] = nw;
        if (k == vir::VirGroupMem) {
            if (nw < max)
                reg[nw] = vir::VirRegisterNone;
            nw++;
            continue;
        }
        if (k != vir::VirGroupReg)
            continue;
        for (uint32_t p = 0; p < np; p++)
            vir::group_class(w0, p) == vir::VirClassInt ? ni++ : nf++;
        bool fits = ri + ni <= t->allocatable_integer_count &&
                    fi + nf <= t->allocatable_float_count;

        for (uint32_t p = 0; p < np; p++) {
            uint8_t r = vir::VirRegisterNone;

            if (fits)
                r = vir::group_class(w0, p) == vir::VirClassInt
                        ? vir::register_make(0, ri++)
                        : vir::register_make(1, fi++);
            if (nw < max)
                reg[nw] = r;
            nw++;
        }
    }
    return nw;
}

/* the register of result piece p */
static uint8_t synth_return_register(const vir::Function *f, uint32_t sig,
                                     uint32_t p)
{
    uint32_t w0 = f->extra[sig + 1], ni = 0, nf = 0;

    if (vir::group_kind(w0) != vir::VirGroupReg ||
        p >= vir::group_piece_count(w0))
        return vir::VirRegisterNone;
    for (uint32_t i = 0; i < p; i++)
        vir::group_class(w0, i) == vir::VirClassInt ? ni++ : nf++;
    if (vir::group_class(w0, p) == vir::VirClassInt) {
        if (ni < 2) {
            return vir::register_make(0, ni);
        }
        return vir::VirRegisterNone;
    }
    if (nf < 2) {
        return vir::register_make(1, nf);
    }
    return vir::VirRegisterNone;
}

/* whether the descriptors of the asm whose list is at extra[at] name registers, as the
   compiler's do (codegen/vir/builder.h); a unit written by hand may have operand
   numbers alone (SPEC-vir.md 8.6), which constrain nothing */
static bool synth_asm_names_registers(const vir::Function *f, uint32_t at)
{
    uint32_t outputs = f->extra[at], inputs = f->extra[at + 1];
    const uint32_t *words = &f->extra[at + 2];

    for (uint32_t i = 0; i < outputs; i++)
        if (words[i] >> 8)
            return true;
    for (uint32_t i = 0; i < inputs; i++)
        if (words[outputs + 2 * i] >> 8)
            return true;
    return false;
}

/* the register of an asm operand's descriptor (codegen/vir/builder.h) */
static uint8_t synth_asm_register(uint32_t descriptor)
{
    return static_cast<uint8_t>(descriptor >> 8);
}

static void synth_fixed_registers_get(const vir::Function *f, uint32_t v,
                                      vir::RegisterConstraint *x, void *ctx)
{
    const auto *t = static_cast<const vir::SyntheticTarget *>(ctx);
    const vir::Insn *in = &f->insns[v];
    std::array<uint8_t, vir::REGISTER_CONSTRAINT_MAX> reg;

    switch (in->op) {
    case vir::Op::Param: {
        std::array<uint32_t, 256> gi;
        uint32_t n = 0;

        if (in->a == vir::GROUP_RESULT) {
            if (t->allocatable_integer_count) {
                x->result = vir::register_make(0, 0);
            } else {
                x->result = vir::VirRegisterNone;
            }
            return;
        }
        n = vir::synth_arguments_assign(
            t, f, f->signature, reg.data(), vir::REGISTER_CONSTRAINT_MAX,
            vir::signature_group_count(f->extra[f->signature]) <= 256
                ? gi.data()
                : nullptr);
        if (vir::signature_group_count(f->extra[f->signature]) <= 256 &&
            in->a < 256 &&
            vir::group_kind(f->extra[f->signature + 3 + 2 * in->a]) ==
                vir::VirGroupReg &&
            gi[in->a] + in->b < n &&
            gi[in->a] + in->b < vir::REGISTER_CONSTRAINT_MAX)
            x->result = reg[gi[in->a] + in->b];
        return;
    }
    case vir::Op::Landingpad:
        x->clobbered[0] = t->registers.alloc[0] & ~t->registers.callee[0];
        x->clobbered[1] = t->registers.alloc[1] & ~t->registers.callee[1];
        return;
    case vir::Op::Asm: {
        uint32_t outputs = f->extra[in->b], inputs = f->extra[in->b + 1];
        const uint32_t *words = &f->extra[in->b + 2];

        if (!synth_asm_names_registers(f, in->b))
            return;
        for (uint32_t i = 0; i < outputs; i++) {
            uint8_t r = vir::synth_asm_register(words[i]);

            x->clobbered[vir::register_class_of(r)] |=
                1ull << vir::register_number(r);
        }
        if (outputs == 1)
            x->result = vir::synth_asm_register(words[0]);
        x->operand_count = static_cast<uint8_t>(inputs);
        for (uint32_t i = 0; i < inputs; i++)
            x->operands[i] = vir::synth_asm_register(words[outputs + 2 * i]);
        return;
    }
    case vir::Op::Invoke:
    case vir::Op::Call: {
        uint32_t n = vir::synth_arguments_assign(
            t, f, in->b, reg.data(), vir::REGISTER_CONSTRAINT_MAX - 1, nullptr);

        x->operand_count =
            static_cast<uint8_t>(n + 1 < vir::REGISTER_CONSTRAINT_MAX
                                     ? n + 1
                                     : vir::REGISTER_CONSTRAINT_MAX);
        for (uint32_t i = 1; i < x->operand_count; i++) {
            x->operands[i] = reg[i - 1];
            if (reg[i - 1] == vir::VirRegisterNone)
                x->mem |= 1u
                          << i; /* on the stack: stored from wherever it is */
        }
        x->flags |= vir::VirConstraintFlagRestMemory;
        if (f->insns[in->a].op == vir::Op::Symaddr)
            x->mem |= 1;
        x->clobbered[0] = t->registers.alloc[0] & ~t->registers.callee[0];
        x->clobbered[1] = t->registers.alloc[1] & ~t->registers.callee[1];
        if (in->op == vir::Op::Call && in->type != vir::Type::Void &&
            in->type != vir::Type::Multi)
            x->result = vir::synth_return_register(f, in->b, 0);
        return;
    }
    case vir::Op::Proj:
        if (f->insns[in->a].op == vir::Op::Asm) {
            x->result = vir::synth_asm_register(
                f->extra[f->insns[in->a].b + 2 + in->b]);
            return;
        }
        if (f->insns[in->a].op == vir::Op::Landingpad) {
            x->result = vir::register_make(0, in->b);
            return;
        }
        x->result = vir::synth_return_register(f, f->insns[in->a].b, in->b);
        return;
    case vir::Op::Ret: {
        uint32_t n = f->extra[in->c];

        x->operand_count = static_cast<uint8_t>(
            n < vir::REGISTER_CONSTRAINT_MAX ? n
                                             : vir::REGISTER_CONSTRAINT_MAX);
        for (uint32_t i = 0; i < x->operand_count; i++)
            x->operands[i] = vir::synth_return_register(f, f->signature, i);
        return;
    }
    case vir::Op::Store:
        if (vir::opcode_is_constant(f->insns[in->b].op) &&
            f->insns[in->b].op != vir::Op::Fconst)
            x->mem |= 2;
        return;
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem:
        if (!t->is_x86)
            return;
        x->operand_count = 2;
        x->operands[0] = vir::register_make(0, 0);
        x->result = vir::register_make(
            0, in->op == vir::Op::Sdiv || in->op == vir::Op::Udiv ? 0 : 1);
        x->edge_clobbered[0] = 2;
        x->clobbered[0] = 3;
        return;
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        if (t->is_x86) {
            x->flags |= vir::VirConstraintFlagTied;
            if (!vir::synth_value_is_integer_constant(f, in->b)) {
                x->operand_count = 2;
                x->operands[1] = vir::register_make(0, 2);
            }
        }
        if (vir::synth_value_is_integer_constant(f, in->b))
            x->mem |= 2;
        return;
    case vir::Op::Add:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
        if (t->is_x86)
            x->flags |=
                vir::VirConstraintFlagTied | vir::VirConstraintFlagCommutative;
        if (vir::synth_value_is_integer_constant(f, in->b))
            x->mem |= 2;
        return;
    case vir::Op::Sub:
        if (t->is_x86)
            x->flags |= vir::VirConstraintFlagTied;
        if (vir::synth_value_is_integer_constant(f, in->b))
            x->mem |= 2;
        return;
    case vir::Op::Switch:
        if (t->is_x86) {
            x->clobbered[0] = 1; /* written after reading the selector */
            x->edge_clobbered[0] = 1u << 1;
        }
        return;
    case vir::Op::Icmp:
        if (vir::synth_value_is_integer_constant(f, in->b))
            x->mem |= 2;
        return;
    case vir::Op::Neg:
    case vir::Op::Not:
        if (t->is_x86)
            x->flags |= vir::VirConstraintFlagTied;
        return;
    case vir::Op::Fadd:
    case vir::Op::Fmul:
        if (t->is_x86)
            x->flags |=
                vir::VirConstraintFlagTied | vir::VirConstraintFlagCommutative;
        return;
    case vir::Op::Fsub:
    case vir::Op::Fdiv:
        if (t->is_x86)
            x->flags |= vir::VirConstraintFlagTied;
        return;
    default:
        return;
    }
}

static std::array<uint8_t, 256> synth_operand_fixes;

bool synth_init(vir::SyntheticTarget *t, uint32_t ni, uint32_t nf, uint32_t ci,
                uint32_t cf, bool x86, char *err, size_t en)
{
    static const auto ops = std::to_array<const vir::Op>(
        {vir::Op::Param,     vir::Op::Call,   vir::Op::Proj,   vir::Op::Ret,
         vir::Op::Store,     vir::Op::Sdiv,   vir::Op::Udiv,   vir::Op::Srem,
         vir::Op::Urem,      vir::Op::Shl,    vir::Op::Lshr,   vir::Op::Ashr,
         vir::Op::Add,       vir::Op::Mul,    vir::Op::And,    vir::Op::Or,
         vir::Op::Xor,       vir::Op::Sub,    vir::Op::Icmp,   vir::Op::Neg,
         vir::Op::Not,       vir::Op::Fadd,   vir::Op::Fmul,   vir::Op::Fsub,
         vir::Op::Fdiv,      vir::Op::Switch, vir::Op::Invoke, vir::Op::Asm,
         vir::Op::Landingpad});

    if (ni < 3 || ni > 64 || nf < 2 || nf > 64 || ci + 2 > ni || cf + 2 > nf) {
        snprintf(err, en,
                 "registers: need 3 <= N <= 64 with C <= N-2, 2 <= M <= 64 "
                 "with D <= M-2 (N %u M %u C %u D %u)",
                 ni, nf, ci, cf);
        return false;
    }
    memset(t, 0, sizeof(*t));
    for (auto op : ops)
        vir::synth_operand_fixes[std::to_underlying(op)] = 1;
    t->is_x86 = x86;
    if (ni == 64) {
        t->registers.alloc[0] = ~0ull;
    } else {
        t->registers.alloc[0] = (1ull << ni) - 1;
    }
    if (nf == 64) {
        t->registers.alloc[1] = ~0ull;
    } else {
        t->registers.alloc[1] = (1ull << nf) - 1;
    }
    t->registers.callee[0] = t->registers.alloc[0] & ~((1ull << (ni - ci)) - 1);
    t->registers.callee[1] = t->registers.alloc[1] & ~((1ull << (nf - cf)) - 1);
    if (ni - ci - 1 < 6) {
        t->allocatable_integer_count = ni - ci - 1;
    } else {
        t->allocatable_integer_count = 6;
    }
    if (nf - cf < 8) {
        t->allocatable_float_count = nf - cf;
    } else {
        t->allocatable_float_count = 8;
    }
    t->registers.fixed = vir::synth_fixed_registers_get;
    t->registers.context = t;
    t->registers.operand_fixes = vir::synth_operand_fixes.data();
    return true;
}

} // namespace vir
