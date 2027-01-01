/* Inline assembly on WebAssembly, as clang has it: a register operand is a
   local, whose index the template's %N is; an immediate is its number and a
   memory operand the local that has its address.  The statement leaves the
   operand stack as it found it, but for what its own text does.  The
   descriptors are those of codegen/vir/builder.cppm: an input tied to an output
   has its register, so here its local. */
module;

#include <stdint.h>
#include <string.h>

module codegen;

import :internal;
import :wasm_lowering;

extern "C++" {

namespace codegen::wasm
{
namespace
{

/* one operand in the template: a local, or a number */
struct Operand {
    uint32_t name = 0; /* [name], 0 for none */
    bool is_immediate = false, is_tied_output = false, is_known = false;
    int64_t immediate = 0;
    uint32_t local = 0;
};

/* the locals that stand for the registers the builder chose */
struct RegisterLocal {
    uint32_t kind = 0, number = 0, local = 0;
    char letter = 0;
};

/* the i32 or i64 on the stack as the other */
void integer_resize(Lowering *lowering, char from, char to)
{
    if (from == to)
        return;
    if (from == 'l' && to == 'i')
        line(lowering, "i32.wrap_i64");
    else if (from == 'i' && to == 'l')
        line(lowering, "i64.extend_i32_u");
    else
        fail(lowering, "inline assembly with an operand of two types");
}

/* the operand %N, %X N or %[name] at p names (p after the '%'), and the
   place after it */
const Operand *operand_named(Lowering *lowering, const char *&p,
                             const common::vector<Operand> &operands,
                             uint32_t outputs)
{
    auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    uint32_t index = 0;

    /* (a modifier, a letter, says how a machine register is written) */
    if (*p != '[' && !is_digit(*p) && *p)
        p++;
    if (*p == '[') {
        const char *end = strchr(p, ']');
        if (!end)
            return nullptr;
        const auto length = static_cast<uint32_t>(end - p - 1);
        for (const Operand &operand : operands)
            if (operand.name && port::intern_ents[operand.name].len == length &&
                !memcmp(port::intern_ents[operand.name].s, p + 1, length)) {
                p = end + 1;
                return &operand;
            }
        return nullptr;
    }
    if (!is_digit(*p))
        return nullptr;
    while (is_digit(*p))
        index = index * 10 + static_cast<uint32_t>(*p++ - '0');
    if (index < operands.size())
        return &operands[index];
    /* (the numbers after the operands are the inputs of the "+" outputs) */
    index -= operands.size();
    for (uint32_t k = 0; k < outputs; k++)
        if (operands[k].is_tied_output && !index--)
            return &operands[k];
    return nullptr;
}

void template_append(Lowering *lowering, const cc::AstAsmStatement *statement,
                     const common::vector<Operand> &operands)
{
    common::Buffer *out = lowering->out;
    const char *p = "";

    if (statement->tmpl)
        p = lowering->unit->strs[statement->tmpl - 1].s;
    common::vtext_char_append(out, '\t');
    while (*p) {
        if (*p != '%' || !statement->extended) {
            /* (the assembler wants a statement on a line) */
            char c = *p++;
            if (c == ';')
                c = '\n';
            common::vtext_char_append(out, c);
            continue;
        }
        p++;
        if (*p == '%') {
            common::vtext_char_append(out, *p++);
            continue;
        }
        const Operand *operand =
            operand_named(lowering, p, operands, statement->nout);
        if (!operand || !operand->is_known)
            fail(lowering, "this operand of inline assembly");
        if (operand->is_immediate)
            common::vtext_signed_append(out, operand->immediate);
        else
            common::vtext_unsigned_append(out, operand->local);
    }
    common::vtext_char_append(out, '\n');
}

/* the letter of an operand's local: an address is one of the machine's */
char operand_letter(const Lowering *lowering, vir::Type type)
{
    if (type == vir::Type::Ptr)
        return address_letter(lowering);
    return type_letter(lowering, type);
}

/* the letter of result `k` of the statement `value`, 0 when nothing reads
   it: its own type or that of the part taken */
char result_letter(const Lowering *lowering, uint32_t value, uint32_t k)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];

    if (in->type != vir::Type::Multi)
        return operand_letter(lowering, in->type);
    for (uint32_t v = value + 1; v < f->insn_count; v++)
        if (f->insns[v].op == vir::Op::Proj && f->insns[v].a == value &&
            f->insns[v].b == k)
            return operand_letter(lowering, f->insns[v].type);
    return 'i';
}

/* the call `node` of __builtin_wasm_test_function_pointer_signature, on the
   pointer `from` */
void function_test_lower(Lowering *lowering, uint32_t value, uint32_t node,
                         uint32_t from)
{
    cc::Unit *c = lowering->unit;
    const cc::Node *argument = &c->nodes[c->lists[c->nodes[node].b]];
    Signature signature;

    wasm_abi_function_signature(c, ast_type(c, argument->ty)->base,
                                &signature.parameters, &signature.result);
    address_push(lowering, from);
    /* (wasm64's table has 64-bit indexes.  clang 23 wraps the pointer to 32
       bits there, which no engine accepts) */
    line(lowering, "table.get\t__indirect_function_table");
    common::vtext_string_append(lowering->out, "\tref.test\t");
    signature_append(lowering->out, signature);
    common::vtext_char_append(lowering->out, '\n');
    value_pop(lowering, value);
    signature.parameters.release();
}

} // namespace

void assembly_lower(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];

    if (in->a & VIR_ASM_STENCIL) {
        /* (one output and one input: descriptors and the value) */
        function_test_lower(lowering, value, in->a & ~VIR_ASM_STENCIL,
                            f->extra[in->b + 4]);
        return;
    }
    lowering->has_assembly = true;
    const cc::AstAsmStatement *statement = &lowering->unit->asms[in->a];
    const uint32_t outputs = f->extra[in->b], inputs = f->extra[in->b + 1];
    common::vector<Operand> operands;
    common::vector<RegisterLocal> registers;
    auto local_of = [&](uint32_t descriptor, char letter) -> RegisterLocal & {
        const uint32_t kind = vir_asm_descriptor_kind(descriptor),
                       number = vir_asm_descriptor_register(descriptor);
        for (RegisterLocal &known : registers)
            if (known.kind == kind && known.number == number)
                return known;
        registers.push_back({.kind = kind,
                             .number = number,
                             .local = local_new(lowering, letter),
                             .letter = letter});
        return registers.back();
    };

    operands.resize(statement->nout + statement->nin);
    for (uint32_t k = 0; k < operands.size(); k++)
        operands[k] = {.name = statement->ops[k].name};
    for (uint32_t k = 0; k < outputs; k++) {
        const uint32_t descriptor = f->extra[in->b + 2 + k];
        const char letter = result_letter(lowering, value, k);

        if (!letter)
            fail(lowering, "inline assembly with a vector operand");
        Operand &operand = operands[vir_asm_descriptor_index(descriptor)];
        operand.local = local_of(descriptor, letter).local;
        operand.is_known = true;
    }
    for (uint32_t k = 0; k < inputs; k++) {
        const uint32_t descriptor = f->extra[in->b + 2 + outputs + 2 * k],
                       from = f->extra[in->b + 3 + outputs + 2 * k];
        const uint32_t kind = vir_asm_descriptor_kind(descriptor);
        const vir::Type type = f->insns[from].type;
        const char letter = operand_letter(lowering, type);
        Operand &operand = operands[vir_asm_descriptor_index(descriptor)];

        if (kind == A64AsmOperandZero || kind == A64AsmOperandImmediate) {
            operand.is_immediate = operand.is_known = true;
            if (kind == A64AsmOperandImmediate &&
                f->insns[from].op != vir::Op::Iconst)
                fail(lowering, "this constant of inline assembly");
            if (kind == A64AsmOperandImmediate)
                operand.immediate = static_cast<int64_t>(
                    f->insns[from].b | static_cast<uint64_t>(f->insns[from].c)
                                           << 32);
            continue;
        }
        if (!letter ||
            (kind != A64AsmOperandRegister && kind != A64AsmOperandMemory &&
             kind != A64AsmOperandVectorRegister))
            fail(lowering, "inline assembly with a vector operand");
        if (kind == A64AsmOperandMemory) {
            operand.local = local_new(lowering, address_letter(lowering));
            address_push(lowering, from);
        } else {
            const RegisterLocal &home = local_of(descriptor, letter);
            operand.is_tied_output = operand.is_known;
            operand.local = home.local;
            if (type == vir::Type::Ptr)
                address_push(lowering, from);
            else
                value_push(lowering, from);
            integer_resize(lowering, letter, home.letter);
        }
        operand.is_known = true;
        line_unsigned(lowering, "local.set", operand.local);
    }
    template_append(lowering, statement, operands);
    for (uint32_t k = 0; k < outputs; k++) {
        const char letter = result_letter(lowering, value, k);

        line_unsigned(lowering, "local.get",
                      local_of(f->extra[in->b + 2 + k], letter).local);
        if (in->type == vir::Type::Multi)
            wide_piece_pop(lowering, value, k, letter);
        else if (in->type == vir::Type::Ptr)
            address_widen(lowering);
        if (in->type != vir::Type::Multi)
            value_pop(lowering, value);
    }
}

} // namespace codegen::wasm

} // extern "C++"
