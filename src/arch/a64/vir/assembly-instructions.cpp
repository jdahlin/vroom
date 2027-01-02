/*
 * arm64-asm: an asm statement that is one vector instruction on registers, as the intrinsics of
 * <arm_neon.h> are, is VIR's `neon` or `neoninto`.
 *
 * An asm is text to every pass: it stays in its loop, is computed again where its value is known, and
 * keeps the loop from being unrolled.  The instruction is found by the assembler's own encoder: the
 * template with register 0 for every operand gives its word, and with registers that differ it gives
 * the field each operand is in.  What is not such an instruction stays an asm.
 *
 * Behind the inliner, as an intrinsic is a function of the header.
 */
module;

#include <array>
#include <stdint.h>
#include <string.h>

#include "arch/a64/a64.h"

module codegen;

import :internal;
import :builder;
import :a64_lowering;

extern "C++" {

namespace codegen
{

namespace
{

constexpr uint32_t OPERANDS_MAX = 4;

/* an operand of the statement: a vector register, or a number */
struct Operand {
    bool is_register = false;
    bool is_number = false;
    uint32_t value =
        0; /* VIR's; an output's: what it holds before, 0: nothing */
    int64_t number = 0;
};

/* the statement's one instruction, its operands those of the template */
struct Instruction {
    const char *name = nullptr;
    size_t name_length = 0;
    std::array<A64Op, OPERANDS_MAX> operands = {};
    /* the statement's operand that each register is, -1: a number */
    std::array<int, OPERANDS_MAX> of = {-1, -1, -1, -1};
    uint32_t count = 0;
};

constexpr bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

class Reader
{
  public:
    Reader(const char *text, const std::array<Operand, OPERANDS_MAX> &operands,
           uint32_t count)
        : at(text), operands(operands), count(count)
    {
    }

    /* the whole template as one instruction; false: it is another text */
    bool read(Instruction &made)
    {
        skip_blanks();
        made.name = at;
        while ((*at >= 'a' && *at <= 'z') || is_digit(*at))
            at++;
        made.name_length = static_cast<size_t>(at - made.name);
        if (!made.name_length || (*at != ' ' && *at != '\t'))
            return false;
        do {
            skip_blanks();
            if (made.count == OPERANDS_MAX || !operand(made))
                return false;
            made.count++;
            skip_blanks();
        } while (taken(','));
        return !*at;
    }

  private:
    const char *at;
    const std::array<Operand, OPERANDS_MAX> &operands;
    uint32_t count;

    void skip_blanks()
    {
        while (*at == ' ' || *at == '\t')
            at++;
    }

    bool taken(char c)
    {
        if (*at != c)
            return false;
        at++;
        return true;
    }

    /* the N of %N: an operand of the statement, -1: none */
    int reference()
    {
        if (!is_digit(*at) || is_digit(at[1]))
            return -1;
        const int n = *at++ - '0';
        if (static_cast<uint32_t>(n) >= count)
            return -1;
        return n;
    }

    /* a number in digits, or an operand that is one */
    bool number(int64_t &value)
    {
        if (taken('%')) {
            const int n = reference();
            if (n < 0 || !operands[static_cast<size_t>(n)].is_number)
                return false;
            value = operands[static_cast<size_t>(n)].number;
            return true;
        }
        if (!is_digit(*at))
            return false;
        value = 0;
        while (is_digit(*at) && value < 1000)
            value = value * 10 + (*at++ - '0');
        return !is_digit(*at);
    }

    bool immediate(A64Op &op)
    {
        int64_t value = 0;
        if (!number(value))
            return false;
        if (*at == '.') { /* (#0.0, of a comparison) */
            if (value || at[1] != '0' || is_digit(at[2]))
                return false;
            at += 2;
            op.kind = A64oFimm;
            return true;
        }
        op.kind = A64oImm;
        op.hash = 1;
        op.imm = value;
        op.v.c = value;
        return true;
    }

    /* .16b and the like, and .s[1] */
    bool arrangement(A64Op &op)
    {
        struct Name {
            const char *text;
            int number;
        };
        static constexpr auto names =
            std::to_array<Name>({{.text = "8b", .number = A648b},
                                 {.text = "16b", .number = A6416b},
                                 {.text = "4h", .number = A644h},
                                 {.text = "8h", .number = A648h},
                                 {.text = "2s", .number = A642s},
                                 {.text = "4s", .number = A644s},
                                 {.text = "1d", .number = A641d},
                                 {.text = "2d", .number = A642d},
                                 {.text = "1q", .number = A641q},
                                 {.text = "b", .number = A64Elb},
                                 {.text = "h", .number = A64Elh},
                                 {.text = "s", .number = A64Els},
                                 {.text = "d", .number = A64Eld},
                                 {.text = "4b", .number = A64El4b},
                                 {.text = "2h", .number = A64El2h}});
        const size_t length = strcspn(at, " \t,[}");
        for (const Name &name : names) {
            if (strlen(name.text) != length || memcmp(name.text, at, length))
                continue;
            at += length;
            op.arr = static_cast<uint8_t>(name.number);
            op.kind = A64oVreg;
            op.cls = A64V;
            if (!taken('['))
                return true;
            int64_t lane = 0;
            if (!number(lane) || lane > 15 || !taken(']'))
                return false;
            op.kind = A64oVelem;
            op.idx = static_cast<uint8_t>(lane);
            op.hasidx = 1;
            return true;
        }
        return false;
    }

    bool operand(Instruction &made)
    {
        A64Op &op = made.operands[made.count];
        if (taken('#'))
            return immediate(op);
        if (taken('{')) { /* (tbl's table, of one register) */
            if (!taken('%'))
                return false;
            const int table = reference();
            if (table < 0 ||
                !operands[static_cast<size_t>(table)].is_register ||
                !taken('.') || !arrangement(op) || op.kind != A64oVreg ||
                !taken('}'))
                return false;
            made.of[made.count] = table;
            op.kind = A64oList;
            op.nregs = 1;
            return true;
        }
        if (!taken('%'))
            return false;
        static constexpr const char *letters = "qdshb";
        static constexpr std::array<uint8_t, 5> classes = {A64Q, A64D, A64S,
                                                           A64H, A64B};
        const char *letter = nullptr;
        if (*at)
            letter = strchr(letters, *at);
        if (letter)
            at++;
        const int n = reference();
        if (n < 0 || !operands[static_cast<size_t>(n)].is_register)
            return false;
        made.of[made.count] = n;
        if (!letter)
            return taken('.') && arrangement(op);
        op.kind = A64oReg;
        op.cls = classes[static_cast<size_t>(letter - letters)];
        return true;
    }
};

/* the word of the instruction with register `number(i)` for the statement's operand i */
template <typename Number>
bool encode(Instruction made, const Number &number, uint32_t &word)
{
    for (uint32_t i = 0; i < made.count; i++)
        if (made.of[i] >= 0)
            made.operands[i].reg = static_cast<uint8_t>(number(made.of[i]));
    A64Fix fix = {};
    const char *error = nullptr;
    return !a64_asm(made.name, made.name_length, made.operands.data(),
                    static_cast<int>(made.count), &word, &fix, &error) &&
           !fix.type;
}

/* the statement's operands from the descriptors of `in` (builder.cppm); false: one is of another
   kind, or there is more to the statement than an instruction on them */
bool operands_read(const cc::Unit *c, const vir::Function *f,
                   const vir::Insn &in,
                   std::array<Operand, OPERANDS_MAX> &operands)
{
    if (in.a >> 31) /* (VIR_ASM_STENCIL) */
        return false;
    const AstAsmStatement &a = c->asms[in.a];
    const uint32_t *list = f->extra + in.b;
    if (!a.tmpl || a.vol || a.go || a.nclob || a.nlabel || a.nout != 1 ||
        a.nout + a.nin > OPERANDS_MAX || list[0] != 1)
        return false;
    /* (a register variable, and "x", v0-v15: for the allocator of an asm) */
    for (uint32_t i = 0; i < a.nout + a.nin; i++)
        if (strpbrk(c->strs[a.ops[i].constraint - 1].s, "xy&,0123456789["))
            return false;
    const uint32_t result = list[2];
    if (vir_asm_descriptor_kind(result) != A64AsmOperandVectorRegister ||
        vir_asm_descriptor_index(result) || vir_asm_has_stand_in(result))
        return false;
    operands[0].is_register = true;
    for (uint32_t k = 0; k < list[1]; k++) {
        const uint32_t d = list[3 + 2 * k], v = list[4 + 2 * k];
        Operand &made = operands[vir_asm_descriptor_index(d)];

        made.value = v;
        if (vir_asm_descriptor_kind(d) == A64AsmOperandVectorRegister) {
            if (vir_asm_has_stand_in(d) ||
                !vir::register_class(f->insns[v].type))
                return false;
            made.is_register = true;
        } else if (vir_asm_descriptor_kind(d) == A64AsmOperandImmediate &&
                   f->insns[v].op == vir::Op::Iconst) {
            made.number = a64_vir_constant_integer(&f->insns[v]);
            if (made.number < 0)
                return false;
            made.is_number = true;
        } else {
            return false;
        }
    }
    return true;
}

/* `in` as an instruction of VIR; false: it is none */
bool instruction_make(const cc::Unit *c, const vir::Function *f, vir::Insn &in)
{
    std::array<Operand, OPERANDS_MAX> operands = {};
    if (!operands_read(c, f, in, operands))
        return false;
    const AstAsmStatement &a = c->asms[in.a];
    Instruction made;
    uint32_t word = 0, numbered = 0;
    /* (the statement's operand i in register i + 1) */
    if (!Reader(c->strs[a.tmpl - 1].s, operands, a.nout + a.nin).read(made) ||
        !encode(
            made, [](int) { return 0; }, word) ||
        !encode(made, [](int i) { return i + 1; }, numbered))
        return false;
    /* (of bits 25-28, x111: vectors and floats; bit 31 is none of theirs) */
    if (word >> 31 || (word >> 25 & 7) != 7)
        return false;
    const uint32_t changed = word ^ numbered;
    const uint32_t first = changed >> 5 & 31, second = changed >> 16 & 31;
    constexpr uint32_t fields = 31u | 31u << 5 | 31u << 16;
    if ((changed & ~fields) || (changed & 31) != 1 || first < 2 ||
        second == 1 || (word & 31) || (word >> 5 & 31) ||
        (second && (word >> 16 & 31)))
        return false;
    vir::Insn insn = {.op = vir::Op::Neon,
                      .type = in.type,
                      .a = operands[first - 1].value,
                      .c = word};
    uint32_t other = 0;
    if (second)
        other = operands[second - 1].value;
    const uint32_t before = operands[0].value;
    if (!before) {
        insn.b = other;
        if (!second) {
            insn.b = insn.a;
            insn.c |= vir::NeonUnary;
        }
    } else {
        if (f->insns[before].type != in.type)
            return false;
        insn.b = insn.a;
        insn.a = before;
        insn.flags = vir::VirInsnFlagInto;
        if (second) {
            insn.op = vir::Op::Neoninto;
            insn.flags = vir::neon_into_flags(word);
            insn.c = other;
        }
    }
    in = insn;
    return true;
}

} // namespace

/* the arm64-asm row; whether it changed the function */
bool a64_vir_assembly_instructions(CodegenContext *e)
{
    vir::Function *f = &e->vir_builder->f;
    bool changed = false;

    /* (one that reads the rounding mode may not move past a change of it) */
    if (f->flags & vir::VirFunctionFlagFenv)
        return false;
    for (uint32_t i = 0; i < f->insn_count; i++)
        if (f->insns[i].op == vir::Op::Asm)
            changed |= instruction_make(e->compile_context, f, f->insns[i]);
    return changed;
}

} // namespace codegen

} // extern "C++"
