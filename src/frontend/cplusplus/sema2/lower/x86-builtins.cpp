/*
 * x86-builtins.cpp: x86-builtins.h (ported from vir-build/x86-builtins.cpp).
 */
#include "x86-builtins.h"

#include <limits>
#include <stdio.h>

namespace cplusplus::sema2
{

using codegen::gen::scalar_type;

X86Builtins::Value X86Builtins::refuse(Expression e, const char *what)
{
    lowering.refuse(e.where(), "expr.call", what);
    return b.integer(vir::Type::I32, 0);
}

/* the object the vector a call returns is made in: apart from its operands,
   which are objects of their own */
X86Builtins::Value X86Builtins::destination(Expression e, Optional<Value> into)
{
    if (into)
        return *into;
    return lowering.temporary(e.type(), b);
}

BackEnd::InstructionType X86Builtins::type_of(Type type) const
{
    type = lowering.context.unqualified(type);
    if (type.is_void())
        return {};
    auto vector = type.as_vector();
    if (!vector)
        return {.lane = lowering.scalar_of(type)};
    /* (a half's lanes are as wide as a short's: only the size is read) */
    return {.lane = lowering.scalar_of(vector->element()).value_or(Scalar::U16),
            .lanes = vector->lanes()};
}

X86Builtins::Value X86Builtins::call(Expression e, Optional<Value> into)
{
    std::string_view name = e.called().builtin_descriptor()->spelling;
    if (name.starts_with("__builtin_ia32_crc32"))
        return checksum(name, e);
    if (name == "__builtin_ia32_addcarryx_u64")
        return add_carry(e);
    if (auto made = instruction(name, e))
        return *made;
    if (auto made = string_compare(name, e, into))
        return *made;
    if (auto made = lanes(name, e, into))
        return *made;
    if (name == "__builtin_ia32_pblendvb128") {
        Value to = destination(e, into);
        if (!blend_bytes(e, to))
            return refuse(e, "lowering this builtin");
        return to;
    }
    OwnedArray<BackEnd::InstructionOperand> operands;
    for (Expression argument : e.arguments())
        operands.append({.type = type_of(argument.type()),
                         .constant = lowering.constant(argument)});
    auto made = lowering.back_end.stencil(name.data(), type_of(e.type()),
                                          operands, *lowering.building);
    if (!made)
        return refuse(e, "lowering this builtin");
    if (made->op.kind != ::codegen::X86Operator::Kind::None)
        return machine_operator(e, made->op, into);
    return stencil(e, *made, into);
}

/* the accumulator updated with the low 1, 2, 4 or 8 bytes of the data (a
   CRC32C) */
X86Builtins::Value X86Builtins::checksum(std::string_view name, Expression e)
{
    /* (the instruction needs sse4.2: clang refuses the call without it) */
    if (!lowering.back_end.has_x86_feature(*lowering.building, "sse4.2"))
        return refuse(e, "a crc32 builtin in a function without the sse4.2 "
                         "target feature");
    uint32_t width_log2 = 0;
    if (name.ends_with("hi"))
        width_log2 = 1;
    else if (name.ends_with("si"))
        width_log2 = 2;
    else if (name.ends_with("di"))
        width_log2 = 3;
    std::array<Value, 2> wide;
    uint32_t i = 0;
    for (Expression argument : e.arguments())
        wide[i++] =
            b.convert(lowering.expression(argument, b),
                      *lowering.scalar_of(argument.type()), Scalar::U64);
    return b.convert(b.crc32c(wide[0], wide[1], width_log2), Scalar::U64,
                     *lowering.scalar_of(e.type()));
}

/* carry in, x, y, the sum's address: the carry out */
X86Builtins::Value X86Builtins::add_carry(Expression e)
{
    std::array<Value, 4> v;
    uint32_t i = 0;
    for (Expression argument : e.arguments())
        v[i++] = lowering.expression(argument, b);
    Value carry =
        b.compare(Compare::Ne, v[0], b.integer(vir::Type::I32, 0), false);
    Value sum = b.binary(Binary::Add, v[1], v[2], false, false);
    Value first = b.compare(Compare::Lt, sum, v[1], false);
    Value total =
        b.binary(Binary::Add, sum, b.convert(carry, Scalar::U32, Scalar::U64),
                 false, false);
    Value second = b.compare(Compare::Lt, total, sum, false);
    b.store({.address = v[3], .scalar = Scalar::U64, .align = 8}, total);
    return b.binary(Binary::Or, first, second, false, false);
}

Optional<X86Builtins::Value>
X86Builtins::generic(const char *name, Expression e, Optional<Value> into)
{
    if (lowering.back_end.target() != vir::Target::X8664linux)
        return none_value;
    OwnedArray<BackEnd::InstructionOperand> operands;
    for (Expression argument : e.arguments())
        operands.append(
            {.type = type_of(argument.type()), .constant = none_value});
    auto made =
        lowering.back_end.generic_stencil(name, operands, *lowering.building);
    if (!made)
        return none_value;
    return stencil(e, *made, into);
}

/* the back end's code for a builtin, which reads the operands and writes the
   result in one block: the result first, each in whole 16 bytes */
X86Builtins::Value X86Builtins::stencil(Expression e,
                                        const BackEnd::Stencil &stencil,
                                        Optional<Value> into)
{
    auto rounded = [this](Type type) {
        return (lowering.context.layout(type)->size + 15) & ~uint64_t{15};
    };
    uint64_t result_size = 0;
    if (!e.type().is_void())
        result_size = rounded(e.type());
    uint64_t size = result_size;
    uint32_t i = 0;
    for (Expression argument : e.arguments())
        if (stencil.in_block >> i++ & 1)
            size += rounded(argument.type());
    Value block = b.slot(std::max<uint64_t>(size, 16), 16);
    uint64_t at = result_size;
    i = 0;
    for (Expression argument : e.arguments()) {
        if (!(stencil.in_block >> i++ & 1))
            continue;
        Value to = b.offset(block, static_cast<int64_t>(at));
        if (argument.type().as_vector()) {
            Value held = lowering.expression(argument, b);
            auto layout = lowering.context.layout(argument.type());
            vectors.copy(to, 16, held, layout->alignment, layout->size);
        } else if (auto scalar = lowering.scalar_of(argument.type())) {
            b.store({.address = to, .scalar = *scalar, .align = 16},
                    lowering.expression(argument, b));
        } else {
            return refuse(e, "lowering a builtin's argument of this type");
        }
        at += rounded(argument.type());
    }
    b.stencil(stencil.record, block);
    if (e.type().is_void())
        return b.integer(vir::Type::I32, 0);
    if (!e.type().as_vector()) {
        auto scalar = lowering.scalar_of(e.type());
        if (!scalar)
            return refuse(e, "lowering a builtin's result of this type");
        return b.load({.address = block, .scalar = *scalar, .align = 16});
    }
    Value to = destination(e, into);
    auto layout = lowering.context.layout(e.type());
    vectors.copy(to, layout->alignment, block, 16, layout->size);
    return to;
}

/* a builtin that is one x86 operator, on the whole vectors or on each 16
   bytes of them */
X86Builtins::Value
X86Builtins::machine_operator(Expression e, const ::codegen::X86Operator &op,
                              Optional<Value> into)
{
    using Kind = ::codegen::X86Operator::Kind;
    std::array<Vector, 2> x;
    uint32_t count = op.operands;
    if (op.kind == Kind::Count)
        count = 1;
    Value amount;
    uint32_t i = 0;
    for (Expression argument : e.arguments()) {
        if (i < count) {
            auto held = vectors.operand(argument);
            if (!held)
                return refuse(e, "lowering an operator on this vector");
            x[i] = *held;
        } else if (op.kind == Kind::Count && i == 1) {
            amount = b.low_lane(lowering.expression(argument, b));
        }
        i++;
    }
    if (count == 1)
        x[1] = x[0];
    if (op.kind == Kind::Scalar) {
        vir::Type from = vectors.integer_register(x[0].size);
        if (from == vir::Type::Void)
            return refuse(e, "lowering an operator on this vector");
        Value l = b.load_vector(x[0].at, from, x[0].align);
        return b.x86(vir::Type::I32, l, l, op.code);
    }
    auto layout = lowering.context.layout(e.type());
    Value to = destination(e, into);
    vir::Type type = vectors.integer_register(layout->size);
    uint64_t step = layout->size;
    if (type == vir::Type::Void) {
        type = vir::Type::I64x2;
        step = 16;
    }
    for (uint64_t at = 0; at < layout->size; at += step) {
        auto offset = static_cast<int64_t>(at);
        uint32_t align = layout->alignment;
        if (at)
            align = std::min(align, 16U);
        auto part = [&](const Vector &of) {
            uint32_t aligned = of.align;
            if (at)
                aligned = std::min(aligned, 16U);
            return b.load_vector(b.offset(of.at, offset), type, aligned);
        };
        Value l = part(x[0]);
        Value r = l;
        if (op.kind == Kind::Count)
            r = amount;
        else if (count > 1 && x[1].at.id != x[0].at.id)
            r = part(x[1]);
        b.store_vector(b.offset(to, offset), b.x86(type, l, r, op.code), align);
    }
    return to;
}

/* an instruction on general registers: its template and the registers of
   its outputs, in order rax, rdx, rcx */
struct GeneralInstruction {
    const char *name, *text;
    uint8_t arguments, outputs;
    /* the template is given the address of the argument's value, or of the
       result's */
    bool by_address = false;
};

static constexpr std::array<GeneralInstruction, 14> general_instructions = {{
    {.name = "_mm_pause", .text = "pause", .arguments = 0, .outputs = 0},
    {.name = "_mm_lfence", .text = "lfence", .arguments = 0, .outputs = 0},
    {.name = "_mm_mfence", .text = "mfence", .arguments = 0, .outputs = 0},
    {.name = "_mm_sfence", .text = "sfence", .arguments = 0, .outputs = 0},
    {.name = "_mm_clflush",
     .text = "clflush (%q0)",
     .arguments = 1,
     .outputs = 0},
    {.name = "_m_prefetch",
     .text = "prefetcht0 (%q0)",
     .arguments = 1,
     .outputs = 0},
    {.name = "_m_prefetchw",
     .text = "prefetchw (%q0)",
     .arguments = 1,
     .outputs = 0},
    {.name = "_mm_setcsr",
     .text = "ldmxcsr (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = true},
    {.name = "_mm_getcsr",
     .text = "stmxcsr (%q0)",
     .arguments = 0,
     .outputs = 0,
     .by_address = true},
    {.name = "__rdtsc", .text = "rdtsc", .arguments = 0, .outputs = 2},
    {.name = "__builtin_ia32_pause",
     .text = "pause",
     .arguments = 0,
     .outputs = 0},
    {.name = "__builtin_ia32_rdtsc",
     .text = "rdtsc",
     .arguments = 0,
     .outputs = 2},
    {.name = "__builtin_ia32_rdtscp",
     .text = "rdtscp",
     .arguments = 1,
     .outputs = 3},
    {.name = "__rdtscp", .text = "rdtscp", .arguments = 1, .outputs = 3},
}};

/* (SPEC-vir.md 8.6's descriptor of an asm operand: 0 a general register, 4
   a vector one, 1 << 6 | number) */
static uint32_t descriptor(uint32_t operand, uint32_t reg, uint32_t kind)
{
    return operand | reg << 8 | kind << 16;
}

Optional<X86Builtins::Value> X86Builtins::instruction(std::string_view name,
                                                      Expression e)
{
    Optional<GeneralInstruction> found;
    for (GeneralInstruction known : general_instructions)
        if (name == known.name && e.arguments().size() == known.arguments)
            found = known;
    if (!found)
        return none_value;
    /* rax, rdx, then rdtscp's rcx */
    constexpr std::array<uint32_t, 3> registers = {0, 2, 1};
    constexpr std::array<const char *, 3> constraints = {"=a", "=d", "=c"};
    bool stores = found->by_address && !found->arguments;
    /* rdtscp's argument is stored to, not read by the template */
    bool input = (found->arguments && !found->outputs) || stores;
    Value held;
    Value argument;
    if (found->arguments) {
        argument = lowering.expression(*e.arguments().begin(), b);
        held = argument;
    }
    if (found->by_address) {
        held = b.slot(4, 4);
        if (!stores)
            b.store({.address = held, .scalar = Scalar::U32, .align = 4},
                    argument);
    }
    OwnedArray<BackEnd::AssemblyOperand> operands;
    for (uint32_t i = 0; i < found->outputs; i++)
        operands.append({.name = {}, .constraint = {constraints[i], 2}});
    if (input)
        operands.append({.name = {}, .constraint = {"r", 1}});
    uint32_t statement =
        lowering.back_end.assembly({.text = {found->text, strlen(found->text)},
                                    .volatile_ = true,
                                    .extended = true,
                                    .outputs = found->outputs},
                                   operands, {}, {});
    OwnedArray<uint32_t> words;
    words.append(found->outputs);
    words.append(static_cast<uint32_t>(input));
    uint32_t clobbered = 0;
    for (uint32_t i = 0; i < found->outputs; i++) {
        words.append(descriptor(i, registers[i], 0));
        clobbered |= 1U << registers[i];
    }
    if (input) {
        words.append(0);
        words.append(held.id);
    }
    words.append(clobbered);
    words.append(0);
    vir::Type type = vir::Type::Void;
    if (found->outputs)
        type = vir::Type::Multi;
    Value made = b.inline_assembly(statement, words.data(), words.size(), type);
    if (stores)
        return b.load({.address = held, .scalar = Scalar::U32, .align = 4});
    if (!found->outputs)
        return b.integer(vir::Type::I32, 0);
    std::array<Value, 3> result;
    for (uint32_t i = 0; i < found->outputs; i++)
        result[i] = b.asm_result(made, vir::Type::I32, i);
    if (found->arguments)
        b.store({.address = argument, .scalar = Scalar::U32, .align = 4},
                result[2]);
    Value low = b.convert(result[0], Scalar::U32, Scalar::U64);
    Value high = b.convert(result[1], Scalar::U32, Scalar::U64);
    return b.binary(Binary::Or, low,
                    b.binary(Binary::Shl, high, vectors.word(32), false, false),
                    false, false);
}

/* pblendvb: the second operand's byte where the third's sign bit is set */
bool X86Builtins::blend_bytes(Expression e, Value to)
{
    uint32_t greater = 0;
    if (vectors.integer_register(16) == vir::Type::Void ||
        !::codegen::x64_operator_named("pcmpgtb", -1, &greater))
        return false;
    std::array<Value, 3> v;
    uint32_t i = 0;
    for (Expression argument : e.arguments()) {
        auto x = vectors.operand(argument);
        if (!x)
            return false;
        v[i++] = b.load_vector(x->at, vir::Type::I64x2, x->align);
    }
    Value zero = b.splat(vectors.word(0));
    Value mask = b.x86(vir::Type::I64x2, zero, v[2], greater);
    b.store_vector(to, b.bit_select(vir::Type::I64x2, mask, v[1], v[0]), 16);
    return true;
}

Optional<X86Builtins::Value> X86Builtins::string_compare(std::string_view name,
                                                         Expression e,
                                                         Optional<Value> into)
{
    /* pcmp{i,e}str{i,m}128, and pcmp{i,e}stri{a,c,o,s,z}128 */
    std::string_view prefix = "__builtin_ia32_pcmp";
    if (!name.starts_with(prefix) || !name.ends_with("128"))
        return none_value;
    std::string_view tail =
        name.substr(prefix.size(), name.size() - prefix.size() - 3);
    if ((tail.size() != 5 && tail.size() != 6) || tail.substr(1, 3) != "str")
        return none_value;
    bool explicit_lengths = tail[0] == 'e';
    char result_kind = tail[tail.size() - 1];
    /* (the instruction needs sse4.2: clang refuses the call without it) */
    if (!lowering.back_end.has_x86_feature(*lowering.building, "sse4.2"))
        return refuse(e, "a string compare in a function without the sse4.2 "
                         "target feature");
    std::array<Value, 2> held;
    std::array<Value, 2> lengths;
    uint32_t vectors_read = 0;
    uint32_t lengths_read = 0;
    Optional<int64_t> control;
    uint32_t left = e.arguments().size();
    for (Expression argument : e.arguments()) {
        left--;
        if (argument.type().as_vector()) {
            auto x = vectors.operand(argument);
            if (!x)
                return refuse(e, "lowering this builtin");
            held[vectors_read++] =
                b.load_vector(x->at, vir::Type::I64x2, x->align);
        } else if (left) {
            lengths[lengths_read++] = lowering.expression(argument, b);
        } else {
            control = lowering.constant(argument);
        }
    }
    if (!control)
        return refuse(e, "a string compare of a control that is not a "
                         "constant");
    struct FlagForm {
        char kind;
        const char *text;
    };
    static constexpr std::array<FlagForm, 5> flags = {{
        {.kind = 'a', .text = "; seta %%al; movzbl %%al, %%eax"},
        {.kind = 'c', .text = "; setb %%al; movzbl %%al, %%eax"},
        {.kind = 'o', .text = "; seto %%al; movzbl %%al, %%eax"},
        {.kind = 's', .text = "; sets %%al; movzbl %%al, %%eax"},
        {.kind = 'z', .text = "; sete %%al; movzbl %%al, %%eax"},
    }};
    const char *flag = "";
    for (FlagForm form : flags)
        if (form.kind == result_kind)
            flag = form.text;
    bool mask = result_kind == 'm';
    char instruction = 'i';
    if (mask)
        instruction = 'm';
    std::array<char, 160> text = {};
    snprintf(text.data(), text.size(), "pcmp%cstr%c $%u, %%%%xmm1, %%%%xmm0%s",
             tail[0], instruction, static_cast<unsigned>(*control & 0xff),
             flag);
    /* (operand 0 is the result, a vector for the mask forms, then the
       vectors, then the lengths) */
    OwnedArray<BackEnd::AssemblyOperand> operands;
    operands.append({.name = {}, .constraint = {"=r", 2}, .vector = mask});
    for (uint32_t i = 0; i < 2; i++)
        operands.append({.name = {}, .constraint = {"r", 1}, .vector = true});
    for (uint32_t i = 0; i < lengths_read; i++)
        operands.append({.name = {}, .constraint = {"r", 1}});
    uint32_t statement =
        lowering.back_end.assembly({.text = {text.data(), strlen(text.data())},
                                    .volatile_ = true,
                                    .extended = true,
                                    .outputs = 1},
                                   operands, {}, {});
    /* (rax 0, rcx 1, rdx 2) */
    constexpr uint32_t rax = 0, rcx = 1, rdx = 2;
    constexpr uint32_t vector_register = 1U << 6, vector_kind = 4;
    uint32_t result_register = rcx;
    if (*flag)
        result_register = rax;
    OwnedArray<uint32_t> words;
    words.append(1);
    words.append(2 + lengths_read);
    if (mask)
        words.append(descriptor(0, vector_register, vector_kind));
    else
        words.append(descriptor(0, result_register, 0));
    words.append(descriptor(1, vector_register, vector_kind));
    words.append(held[0].id);
    words.append(descriptor(2, vector_register | 1, vector_kind));
    words.append(held[1].id);
    uint32_t clobbered = 1U << rax;
    uint32_t clobbered_vector = 0;
    if (explicit_lengths) {
        words.append(descriptor(3, rax, 0));
        words.append(lengths[0].id);
        words.append(descriptor(4, rdx, 0));
        words.append(lengths[1].id);
        clobbered |= 1U << rdx;
    }
    /* (the flag forms read the flag but the instruction writes ecx too) */
    if (mask)
        clobbered_vector |= 1U;
    else
        clobbered |= 1U << rcx;
    words.append(clobbered);
    words.append(clobbered_vector);
    vir::Type type = vir::Type::I32;
    if (mask)
        type = vir::Type::I64x2;
    Value made = b.inline_assembly(statement, words.data(), words.size(), type);
    if (!mask)
        return made;
    Value to = destination(e, into);
    b.store_vector(to, made, 16);
    return to;
}

/* pshufd, pshuflw, pshufhw, shufps and the shifts of the whole register by
   bytes: lanes of the operands, or of zero */
bool X86Builtins::shuffled(std::string_view name, Expression e,
                           const Vector &out,
                           const VectorLowering::Operands &from,
                           uint64_t control)
{
    OwnedArray<int64_t> lanes;
    auto picked = [control](uint32_t i) {
        return static_cast<int64_t>(control >> (2 * i) & 3);
    };
    if (name == "pshufd") {
        for (uint32_t i = 0; i < 4; i++)
            lanes.append(picked(i));
    } else if (name == "pshuflw") {
        for (uint32_t i = 0; i < 4; i++)
            lanes.append(picked(i));
        for (int64_t i = 4; i < 8; i++)
            lanes.append(i);
    } else if (name == "pshufhw") {
        for (int64_t i = 0; i < 4; i++)
            lanes.append(i);
        for (uint32_t i = 0; i < 4; i++)
            lanes.append(4 + picked(i));
    } else if (name == "shufps") {
        for (uint32_t i = 0; i < 4; i++) {
            int64_t side = 0;
            if (i >= 2)
                side = 4;
            lanes.append(side + picked(i));
        }
    } else {
        bool left = name == "pslldqi128_byteshift";
        if (!left && name != "psrldqi128_byteshift")
            return false;
        VectorLowering::Operands with_zero = from;
        with_zero[1].at = b.slot(16, 16);
        b.fill(with_zero[1].at, 16, 0, 16);
        auto by = static_cast<int64_t>(control & 0xff);
        for (int64_t i = 0; i < 16; i++) {
            int64_t lane = i + by;
            if (left)
                lane = i - by;
            if (lane < 0 || lane > 15)
                lane = 16;
            lanes.append(lane);
        }
        return vectors.shuffle(e, out, with_zero, lanes);
    }
    return vectors.shuffle(e, out, from, lanes);
}

/* psllwi128 and the like: every lane shifted by one count */
bool X86Builtins::shifted(std::string_view name, Expression e,
                          const Vector &out, const Vector &x)
{
    struct Shift {
        const char *name, *mnemonic;
        bool left = false;
        /* the lanes' type, whose sign fills a right shift */
        Scalar lane = Scalar::U16;
    };
    static constexpr std::array<Shift, 8> shifts = {{
        {.name = "psllwi128", .mnemonic = "psllw", .left = true},
        {.name = "pslldi128",
         .mnemonic = "pslld",
         .left = true,
         .lane = Scalar::U32},
        {.name = "psllqi128",
         .mnemonic = "psllq",
         .left = true,
         .lane = Scalar::U64},
        {.name = "psrlwi128", .mnemonic = "psrlw"},
        {.name = "psrldi128", .mnemonic = "psrld", .lane = Scalar::U32},
        {.name = "psrlqi128", .mnemonic = "psrlq", .lane = Scalar::U64},
        {.name = "psrawi128", .mnemonic = "psraw", .lane = Scalar::I16},
        {.name = "psradi128", .mnemonic = "psrad", .lane = Scalar::I32},
    }};
    Optional<Shift> found;
    for (Shift known : shifts)
        if (name == known.name)
            found = known;
    if (!found)
        return false;
    Expression count = *std::next(e.arguments().begin());
    /* (a count past the lane's width is one for the instruction too) */
    int constant_count = -1;
    if (auto known = lowering.constant(count)) {
        constant_count = 255;
        if (*known >= 0 && *known < 255)
            constant_count = static_cast<int>(*known);
    }
    uint32_t code = 0;
    if (vectors.integer_register(16) != vir::Type::Void &&
        ::codegen::x64_operator_named(found->mnemonic, constant_count, &code)) {
        Value v = b.load_vector(x.at, vir::Type::I64x2, x.align);
        Value second = v;
        if (constant_count < 0)
            second = b.low_lane(lowering.expression(count, b));
        b.store_vector(out.at, b.x86(vir::Type::I64x2, v, second, code),
                       out.align);
        return true;
    }
    return vectors.refuse(e, "lowering this shift of a vector");
}

/* cvttps2dq, cvttpd2dq: toward zero; a value out of range or a NaN is the
   integer indefinite value; the lanes past x's are zero */
void X86Builtins::to_integers(const Vector &out, const Vector &x)
{
    vir::Type from = scalar_type(x.lane);
    double below = -2147483904.0;
    if (x.lane == Scalar::F64)
        below = -2147483649.0;
    for (uint32_t i = 0; i < out.lanes; i++) {
        if (i >= x.lanes) {
            vectors.store(out, i, b.integer(vir::Type::I32, 0));
            continue;
        }
        Value v = vectors.load(x, i);
        Value above = b.compare(Compare::Gt, v, b.floating(from, below), true);
        Value under =
            b.compare(Compare::Lt, v, b.floating(from, 2147483648.0), true);
        Value in = b.binary(Binary::And, above, under, false, false);
        vectors.store(
            out, i,
            vectors.choose(in, b.convert(v, x.lane, Scalar::I32),
                           b.integer(vir::Type::I32,
                                     std::numeric_limits<int32_t>::min())));
    }
}

/* maxps and minps, the second operand's lane where the comparison is false
   (or with a NaN); cmpnleps, a mask */
void X86Builtins::compared(std::string_view name, const Vector &out,
                           const Vector &x, const Vector &y)
{
    Compare c = Compare::Gt;
    if (name == "minps")
        c = Compare::Lt;
    else if (name == "cmpnleps")
        c = Compare::Le;
    Vector to = out;
    to.lane = Scalar::I32;
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value p = vectors.load(x, i);
        Value q = vectors.load(y, i);
        Value truth = b.compare(c, p, q, true);
        if (name == "cmpnleps")
            vectors.store(
                to, i,
                b.binary(Binary::Xor, vectors.mask(truth, Scalar::I32),
                         b.integer(vir::Type::I32, -1), false, false));
        else
            vectors.store(to, i,
                          vectors.choose(truth, b.bitcast(p, vir::Type::I32),
                                         b.bitcast(q, vir::Type::I32)));
    }
}

Optional<X86Builtins::Value>
X86Builtins::lanes(std::string_view name, Expression e, Optional<Value> into)
{
    name.remove_prefix(std::string_view("__builtin_ia32_").size());
    /* (no code here uses the x87 registers MMX shares) */
    if (name == "emms")
        return b.integer(vir::Type::I32, 0);
    bool extract = name.starts_with("vec_ext_");
    bool insert = name.starts_with("vec_set_");
    bool shuffles = name == "pshufd" || name == "pshuflw" ||
                    name == "pshufhw" || name == "shufps" ||
                    name == "pslldqi128_byteshift" ||
                    name == "psrldqi128_byteshift";
    bool converts = name == "cvttps2dq" || name == "cvttpd2dq";
    bool shifts = name == "psllwi128" || name == "pslldi128" ||
                  name == "psllqi128" || name == "psrlwi128" ||
                  name == "psrldi128" || name == "psrlqi128" ||
                  name == "psrawi128" || name == "psradi128";
    bool compares = name == "maxps" || name == "minps" || name == "cmpnleps";
    bool undefined = name == "undef128";
    if (!extract && !insert && !shuffles && !converts && !shifts && !compares &&
        !undefined)
        return none_value;
    VectorLowering::Operands from;
    uint32_t count = 0;
    Optional<Expression> last;
    Optional<Value> inserted;
    for (Expression argument : e.arguments()) {
        if (argument.type().as_vector()) {
            auto held = vectors.operand(argument);
            if (!held)
                return refuse(e, "lowering an operator on this vector");
            from[count++] = *held;
            continue;
        }
        if (insert && !inserted)
            inserted = lowering.expression(argument, b);
        last = argument;
    }
    if (count == 1)
        from[1] = from[0];
    uint64_t control = 0;
    if (extract || insert || shuffles) {
        auto known = lowering.constant(*last);
        if (!known)
            return refuse(e, "a lane builtin whose lane is not a constant");
        control = static_cast<uint64_t>(*known);
    }
    if (extract)
        return vectors.load(from[0], control & (from[0].lanes - 1));
    Value to = destination(e, into);
    if (undefined) {
        b.fill(to, 16, 0, 16);
        return to;
    }
    auto made = vectors.vector(e.type(), to);
    if (!made)
        return refuse(e, "lowering an operator on this vector");
    const Vector &out = *made;
    if (insert) {
        vectors.copy(out.at, out.align, from[0].at, from[0].align, out.size);
        vectors.store(out, control & (out.lanes - 1), *inserted);
        return to;
    }
    if (converts)
        to_integers(out, from[0]);
    else if (compares)
        compared(name, out, from[0], from[1]);
    else if (!shuffled(name, e, out, from, control) &&
             !shifted(name, e, out, from[0]))
        return refuse(e, "lowering this builtin");
    return to;
}

} // namespace cplusplus::sema2
