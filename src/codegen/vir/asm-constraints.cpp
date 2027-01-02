/* asm-constraints.cpp: what an asm statement's constraints and clobbers mean on arm64 and x86-64: the registers they
   name, the immediates they take, the operands the allocator fixes (SPEC-vir.md 8.6, 15.10; the descriptors are in
   builder.cppm). */
module;

#include <array>
#include <bit>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"
#include "port/stack-guard.h"

module codegen;

import :internal;
import :function;
import :x64;
import :builder;

extern "C++" {

namespace codegen
{

namespace
{

/* the target's constraint letters: a general register, memory, a vector
   register, an immediate */
struct AsmLetters {
    const char *reg, *mem, *vector, *immediate;
};

AsmLetters asm_letters(bool x64)
{
    if (x64)
        return {
            .reg = "rqRQgabcdSDAp",
            .mem = "mogV",
            .vector =
                "xvy", /* ("y": an MMX register; an 8-byte vector lives in an xmm register here) */
            .immediate = "inIJKLMNOeZsg"};
    return {.reg = "rpg",
            .mem = "mQog",
            .vector = "wxy",
            .immediate = "iInJKLMNsgS"};
}

/* the number of the register `name` (with or without %) of the file
   `prefix`, of `count` registers */
std::optional<uint32_t>
asm_numbered_register(const char *name, const char *prefix, uint32_t count)
{
    if (*name == '%')
        name++;
    const size_t length = strlen(prefix);
    if (strncmp(name, prefix, length) != 0)
        return std::nullopt;
    const char *digits = name + length;
    uint32_t number = 0;
    if (!*digits || (*digits == '0' && digits[1]))
        return std::nullopt;
    for (const char *digit = digits; *digit; digit++) {
        if (*digit < '0' || *digit > '9')
            return std::nullopt;
        number = number * 10 + static_cast<uint32_t>(*digit - '0');
        if (number >= count)
            return std::nullopt;
    }
    return number;
}

/* the general register a clobber names (x0-x30, w0-w30, r0-r30, fp, lr), -1 none;
   *bad when it names sp.  x18 is left as clang leaves it; lr makes the frame
   save it (the record of the asm writes it); fp as clang: a function that
   needs no frame record saves it as a callee-saved register
   (a64_vir_function_lower) */
int asm_clobber_integer(const char *s, bool *bad)
{
    if ((s[0] == 'x' || s[0] == 'w' || s[0] == 'r') && s[1] >= '0' &&
        s[1] <= '9') {
        int r = atoi(s + 1);

        if (r > 30) {
            /* (no index: the callers shift by it) */
            *bad = true;
            return -1;
        }
        return r;
    }
    if (!strcmp(s, "fp"))
        return 29;
    if (!strcmp(s, "lr"))
        return 30;
    if (!strcmp(s, "sp"))
        *bad = true;
    return -1;
}

/* whether a clobber names a register no value of VIR's is in: SVE's
   predicates, SME's arrays */
bool asm_clobber_is_unused(const char *s)
{
    for (const char *file : {"p", "pn"})
        if (asm_numbered_register(s, file, 16))
            return true;
    return !strcmp(s, "za") || !strcmp(s, "zt0") || !strcmp(s, "ffr");
}

/* the vector register a clobber names (v0-v31 and its other names), -1
   none (d8-d15: the lowering saves them, a64_vir_function_lower) */
int asm_clobber_float(const char *s, bool *bad)
{
    if (s[0] && strchr("vqdshbz", s[0]) && s[1] >= '0' && s[1] <= '9') {
        int r = atoi(s + 1);

        if (r > 31) {
            /* (no index: the callers shift by it) */
            *bad = true;
            return -1;
        }
        return r;
    }
    return -1;
}

/* whether the name is that of one of APX's general registers, r16 to r31, or of a part of one */
bool x64_asm_register_is_extended(const char *name)
{
    if (*name == '%')
        name++;
    if (*name != 'r' || name[1] < '1' || name[1] > '3' || name[2] < '0' ||
        name[2] > '9')
        return false;
    const int number = (name[1] - '0') * 10 + (name[2] - '0');
    const bool whole = !name[3], part = name[3] && strchr("bwd", name[3]);
    return number >= 16 && number <= 31 && (whole || (part && !name[4]));
}

/* an x86-64 clobber: into *integer or *vector, *bad when it names one the
   function cannot give up (rsp, rbp) or no register the builder knows */
void asm_clobber_x64(const char *s, uint32_t *integer, uint32_t *vector,
                     bool *bad)
{
    static const auto ignored = std::to_array<const char *const>(
        {"memory", "cc", "flags", "dirflag", "fpsr", "unwind"});
    int r = x64_asm_register_lookup(s);

    if (r >= Xmm0) {
        *vector |= 1u << (r - Xmm0);
        return;
    }
    if (r == Rsp || r == Rbp) {
        *bad = true;
        return;
    }
    if (r >= 0) {
        *integer |= 1u << r;
        return;
    }
    for (const char *name : ignored)
        if (!strcmp(s, name))
            return;
    if (!strncmp(s, "st", 2)) /* (the x87 stack: x64_vir_asm_lower reads it) */
        return;
    for (const char *width : {"xmm", "ymm", "zmm"})
        if (auto number = asm_numbered_register(s, width, 32)) {
            *vector |= 1u << *number;
            return;
        }
    /* nothing here keeps a value in an MMX register ("y" operands are in xmm
       registers), a mask register or a tile */
    for (const char *file : {"mm", "k", "tmm"})
        if (asm_numbered_register(s, file, 8))
            return;
    /* (nor in one of APX's) */
    if (x64_asm_register_is_extended(s))
        return;
    *bad = true;
}

/* x86-64: a memory operand's address needs no register of its own (the
   lowering prints the operand as the loads and stores do), as clang does: a
   statement with a dozen of them (FFmpeg's CABAC) would run out.  A local's
   slot is addressed from the frame, `disp(%rsp)`, unless the statement names
   r12, a realigned frame's base; a symbol of this module, `name(%rip)` */
bool asm_address_is_direct(cc::Unit *c, const vir::Function &f, uint32_t value,
                           bool names_r12)
{
    const vir::Insn &address = f.insns[value];

    if (address.op == vir::Op::Slotaddr)
        return !names_r12 && !address.c && address.b < f.slot[address.a].size;
    const auto offset =
        static_cast<int64_t>(uint64_t{address.c} << 32 | address.b);
    return address.op == vir::Op::Symaddr && offset >= INT32_MIN / 2 &&
           offset <= INT32_MAX / 2 &&
           reference_kind(address.a) == CodegenReferenceSymbol &&
           !codegen_symbol_needs_got(c, address.a);
}

} // namespace

namespace gen
{

bool FunctionBuilder::asm_address_is_direct(cc::Unit *c, Value address,
                                            bool names_r12) const
{
    return codegen::asm_address_is_direct(c, *f, address.id, names_r12);
}

bool FunctionBuilder::asm_address_is_symbol(cc::Unit *c, Value address) const
{
    const vir::Insn &at = f->insns[address.id];
    return at.op == vir::Op::Symaddr &&
           reference_kind(at.a) == CodegenReferenceSymbol &&
           (at.b || at.c || !codegen_symbol_needs_got(c, at.a));
}

bool FunctionBuilder::realigns_frame() const
{
    for (uint32_t i = 0; i < f->slot_count; i++)
        if (f->slot[i].align > 16)
            return true;
    return false;
}

std::optional<uint32_t> asm_general_register(vir::Target target,
                                             const char *name)
{
    int number = -1;
    bool bad = false;
    if (target == vir::Target::X8664linux) {
        number = x64_asm_register_lookup(name);
        bad = number == Rsp || number == Rbp || number >= Xmm0;
    } else if (!vir::target_is_wasm(target)) {
        number = asm_clobber_integer(name, &bad);
    }
    if (number < 0 || bad)
        return std::nullopt;
    return static_cast<uint32_t>(number);
}

bool asm_clobber(vir::Target target, const char *name, uint32_t &integer,
                 uint32_t &vector)
{
    bool bad = false;

    if (target == vir::Target::X8664linux) {
        asm_clobber_x64(name, &integer, &vector, &bad);
        return !bad;
    }
    int r = asm_clobber_integer(name, &bad);
    if (r >= 0) {
        integer |= 1u << r;
        return !bad;
    }
    r = asm_clobber_float(name, &bad);
    if (r >= 0) {
        vector |= 1u << r;
        return !bad;
    }
    return !bad && (!strcmp(name, "memory") || !strcmp(name, "cc") ||
                    !strcmp(name, "unwind") || asm_clobber_is_unused(name));
}

uint32_t asm_stand_in_bits(vir::Target target, uint32_t reg)
{
    /* arm64: the lowering's x16 and x17, the platform's x18, fp and lr */
    uint32_t reserved = 7u << 16 | 3u << 29;

    /* (r10 is the lowering's scratch in some functions, r12 the base of a
       realigned frame) */
    if (target == vir::Target::X8664linux)
        reserved = 1u << R10 | 1u << R11 | 1u << R12;
    if (!(reserved >> reg & 1))
        return 0;
    return VIR_ASM_STAND_IN | reg << 27;
}

uint32_t asm_vector_stand_in_bits(vir::Target target, uint32_t reg)
{
    /* arm64: v8-v15, which are callee-saved, and the lowering's v31; x86-64:
       the lowering's xmm14 and xmm15 */
    uint32_t reserved = 0xffu << 8 | 1u << 31;

    if (target == vir::Target::X8664linux)
        reserved = 3u << 14;
    if (!(reserved >> reg & 1))
        return 0;
    return VIR_ASM_STAND_IN | reg << 27;
}

std::optional<uint32_t> asm_vector_register(vir::Target target,
                                            const char *name)
{
    if (target == vir::Target::X8664linux)
        return asm_numbered_register(name, "xmm", 16);
    for (const char *file : {"v", "q", "d", "s", "h", "b"})
        if (auto number = asm_numbered_register(name, file, 32))
            return number;
    return std::nullopt;
}

bool asm_immediate(vir::Target target, const char *constraint, int64_t value,
                   uint64_t bits, int64_t &printed)
{
    const bool x64 = target == vir::Target::X8664linux;
    const char *letters = asm_letters(x64).immediate;
    int64_t extended = value, zero_extended = value;

    if (bits < 64) {
        const uint64_t top = static_cast<uint64_t>(value) << (64 - bits);
        extended = static_cast<int64_t>(top) >> (64 - bits);
        zero_extended = static_cast<int64_t>(top >> (64 - bits));
    }
    for (const char *p = constraint; *p; p++) {
        if (!strchr(letters, *p) || *p == 's' || *p == 'S')
            continue;
        printed = extended;
        if (strchr("ing", *p)) {
            if (bits == 1)
                printed = zero_extended;
            return true;
        }
        if (x64) {
            /* (only K and e are ranges of signed values) */
            int64_t tested = zero_extended;
            if (*p == 'K' || *p == 'e')
                tested = extended;
            if (!x64_asm_immediate_check(*p, tested))
                continue;
            /* (true is -1 in clang, which refuses it where it can be no
               register or memory; there it is GCC's 1) */
            if (bits == 1 && strchr("IJMNO", *p) &&
                !strpbrk(constraint, asm_letters(x64).reg) &&
                !strpbrk(constraint, asm_letters(x64).mem))
                printed = zero_extended;
            return true;
        }
        if (*p != 'J')
            printed = zero_extended;
        if (codegen_constraint_immediate_fits(*p, printed))
            return true;
    }
    return false;
}

uint32_t asm_open_bits(Scalar s)
{
    uint32_t code = 0;
    if (s != Scalar::Bool)
        code = static_cast<uint32_t>(std::bit_width(scalar_size(s)));
    return VIR_ASM_OPEN | code << 26;
}

Scalar asm_open_scalar(vir::Target target, const char *constraint, Scalar s)
{
    if (s == Scalar::Bool || s == Scalar::Ptr)
        return s;
    /* (arm64's ranges but J's are of the bits without a sign) */
    const bool is_unsigned = target != vir::Target::X8664linux &&
                             !strpbrk(constraint, "inJ") &&
                             strpbrk(constraint, "IKLMN");
    switch (scalar_size(s)) {
    case 1:
        return is_unsigned ? Scalar::U8 : Scalar::I8;
    case 2:
        return is_unsigned ? Scalar::U16 : Scalar::I16;
    case 4:
        return is_unsigned ? Scalar::U32 : Scalar::I32;
    default:
        return is_unsigned ? Scalar::U64 : Scalar::I64;
    }
}

uint64_t asm_constant_bits(Scalar s)
{
    if (s == Scalar::Bool)
        return 1;
    return uint64_t{8} * scalar_size(s);
}

} // namespace gen

/* the fixed register of output k of asm instruction in */
uint8_t vir_asm_output_register(const vir::Function *f, const vir::Insn *in,
                                uint32_t k)
{
    return vir_asm_descriptor_register(f->extra[in->b + 2 + k]);
}

/* the asm's fixed operands and clobbers (the lowerings' fixed-register hooks) */
void vir_asm_fixed_get(const vir::Function *f, const vir::Insn *in,
                       vir::RegisterConstraint *x)
{
    uint32_t no = f->extra[in->b], ni = f->extra[in->b + 1];
    uint32_t clobbers = in->b + 2 + no + 2 * ni;

    x->operand_count = static_cast<uint8_t>(ni);
    for (uint32_t j = 0; j < ni; j++) {
        uint8_t r =
            vir_asm_descriptor_register(f->extra[in->b + 2 + no + 2 * j]);

        x->operands[j] = r;
        if (r == vir::VirRegisterNone &&
            !vir_asm_register_is_any(f->extra[in->b + 2 + no + 2 * j]))
            x->mem |= 1u << j; /* (an immediate or zero: in the text) */
    }
    /* (an in-out operand is the first: asm_registers_leave) */
    if (no == 1 && ni && vir_asm_register_is_any(f->extra[in->b + 2]) &&
        (f->extra[in->b + 3] & VIR_ASM_INOUT))
        x->flags |= vir::VirConstraintFlagTied;
    x->clobbered[0] = f->extra[clobbers];
    x->clobbered[1] = f->extra[clobbers + 1];
    if (no == 1)
        x->result = vir_asm_output_register(f, in, 0);
}
} // namespace codegen

} // extern "C++"
