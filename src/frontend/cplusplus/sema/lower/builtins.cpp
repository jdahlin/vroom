/*
 * builtins.cpp: [impl.clang] the calls of the builtins that are operations
 * of their own, not of the C library's functions: their code
 * (builtin-code.h) and what of the function each needs.
 */
module;

#include <utility>
#include <algorithm>
#include <array>
#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Alignment;
using codegen::gen::BitOperation;
using codegen::gen::BuiltinCode;
using codegen::gen::BuiltinOperand;
using codegen::gen::Compare;
using codegen::gen::floating_format;
using codegen::gen::FloatingFormat;
using codegen::gen::FunctionBuilder;
using codegen::gen::is_extended;
using codegen::gen::NumberClass;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* the bits of an object of `type` at byte `base` that no member or base
   class holds are left 0 in `bits`; false: a type whose bits the model does
   not tell */
static bool object_bits(const Context &context, Type type, uint64_t base,
                        OwnedArray<uint8_t> &bits)
{
    if (auto array = type.as_array()) {
        auto element = context.layout(array->element());
        if (!element || !array->has_bound())
            return false;
        for (uint64_t i = 0; i < array->bound(); i++)
            if (!object_bits(context, array->element(),
                             base + i * element->size, bits))
                return false;
        return true;
    }
    if (auto complex = type.as_complex()) {
        const Type part = complex->part();
        auto layout = context.layout(part);
        return layout && object_bits(context, part, base, bits) &&
               object_bits(context, part, base + layout->size, bits);
    }
    if (auto vector = type.as_vector()) {
        const Type lane = vector->element();
        if (lane.fundamental_type() == FundamentalType::Bool) {
            for (uint64_t i = base * 8; i < base * 8 + vector->lanes(); i++)
                bits[i / 8] = static_cast<uint8_t>(bits[i / 8] | 1U << (i % 8));
            return true;
        }
        auto element = context.layout(lane);
        if (!element)
            return false;
        for (uint32_t i = 0; i < vector->lanes(); i++)
            if (!object_bits(context, lane, base + i * element->size, bits))
                return false;
        return true;
    }
    if (is_bit_int(type.fundamental_type())) {
        const uint64_t end = base * 8 + bit_int_width(type.fundamental_type());
        for (uint64_t i = base * 8; i < end; i++)
            bits[i / 8] = static_cast<uint8_t>(bits[i / 8] | 1U << (i % 8));
        return true;
    }
    auto of = type.as_class();
    if (!of) {
        auto layout = context.layout(type);
        if (!layout)
            return false;
        uint64_t size = layout->size;
        /* (x87's: ten bytes of its sixteen) */
        if (type.is_floating_point() &&
            context.float_format(type.representation()) ==
                common::FloatFormat::X87Extended)
            size = 10;
        for (uint64_t i = 0; i < size; i++)
            bits[base + i] = 0xff;
        return true;
    }
    /* (a virtual base is placed by the complete object, which this does
       not ask) */
    if (of->has_virtual_bases())
        return false;
    if (of->is_polymorphic())
        for (uint64_t i = 0; i < 8; i++)
            bits[base + i] = 0xff;
    for (BaseClass direct : of->bases())
        if (!object_bits(context, Type::of_class(direct.base),
                         base + direct.offset, bits))
            return false;
    for (Declaration declared : of->members()) {
        auto member = declared.as_data_member();
        if (!member)
            continue;
        if (member->bit_width() == 0) {
            if (!object_bits(context, member->type(), base + member->offset(),
                             bits))
                return false;
            continue;
        }
        uint64_t first = (base + member->offset()) * 8 + member->bit_shift();
        for (uint64_t i = first; i < first + member->bit_width(); i++)
            bits[i / 8] = static_cast<uint8_t>(bits[i / 8] | 1U << (i % 8));
    }
    return true;
}

/* __builtin_clear_padding of the object of `type` at `at` */
bool Lowering::clear_padding(Type type, Value at, FunctionBuilder &b)
{
    OwnedArray<uint8_t> bits;
    bits.resize_zeroed(static_cast<size_t>(context.layout(type)->size));
    if (!object_bits(context, type, 0, bits))
        return false;
    int64_t offset = -1;
    for (uint8_t held : bits) {
        offset++;
        if (held == 0xff)
            continue;
        Place byte = {
            .address = b.offset(at, offset), .scalar = Scalar::U8, .align = 1};
        Value made = b.integer(vir::Type::I32, 0);
        if (held)
            made = b.binary(codegen::gen::Binary::And, b.load(byte),
                            b.integer(vir::Type::I32, held), false, false);
        b.store(byte, made);
    }
    return true;
}

/* a NaN of a string-literal's payload, quiet or not; another string is the
   C library's to read */
Value Lowering::nan(Expression e, Value text, FunctionBuilder &b)
{
    Scalar type = *scalar_of(e.type());
    bool signaling = e.called().builtin() == BuiltinId::SignalingNan;
    auto payload = context.nan_payload(*e.arguments().begin());
    FloatingFormat format = floating_format(type);
    if (payload && signaling) {
        /* (one of no payload would be an infinity: clang sets the next
           bit) */
        uint64_t fraction = *payload & (format.quiet - 1);
        if (fraction == 0)
            fraction = format.quiet >> 1;
        return b.bitcast(
            b.integer(format.type,
                      static_cast<int64_t>(format.infinity | fraction)),
            codegen::gen::scalar_type(type));
    }
    const char *name = "nan";
    if (signaling)
        name = "nans";
    if (type == Scalar::F32) {
        name = "nanf";
        if (signaling)
            name = "nansf";
    }
    codegen::gen::Signature signature;
    signature.result(type);
    signature.parameter(Scalar::Ptr);
    Symbol library = back_end.declared_function(name, strlen(name));
    return b.call(b.symbol_address(library.reference()), signature, &text, 1,
                  type, true);
}

/* [impl.clang]: __atomic_always_lock_free, __atomic_is_lock_free and
   __c11_atomic_is_lock_free: the value the evaluator has of them, else
   libatomic's */
Value Lowering::lock_free_query(Expression e, FunctionBuilder &b)
{
    if (auto known = constant(e))
        return b.integer(vir::Type::I32, *known);
    ScratchFrame<Value> given(context.scratch);
    for (Expression argument : e.arguments())
        given.append(expression(argument, b));
    if (e.called().builtin() == BuiltinId::AlwaysLockFree)
        return b.integer(vir::Type::I32, 0);
    /* (C11's is of the size alone: a typically aligned object) */
    Value object = b.integer(vir::Type::Ptr, 0);
    if (given.size() > 1)
        object = given[1];
    std::array passed = {b.to_piece(from_word(given[0], false, b), Scalar::I64),
                         object};
    return runtime_call("__atomic_is_lock_free", {passed.data(), passed.size()},
                        Scalar::Bool, false, b);
}

/* [ext:gnu_va_arg]: the next argument of the list, read (an object of
   class type copied to `into` or a temporary: its address) */
Value Lowering::variadic_argument(Expression e, FunctionBuilder &b,
                                  Optional<Value> into)
{
    using codegen::gen::Passing;
    Type type = e.type();
    Passed passed;
    Value none = b.integer(vir::Type::I32, 0);
    if (!passed_as(type, false, passed)) {
        refuse(e.where(), "abi:calls", "lowering a va_arg of this type");
        return none;
    }
    Passing how = codegen::gen::PassingRules::unnamed(passed.passing);
    if (passed.aggregate)
        how = passing_rules().variadic(how);
    if (!passed.aggregate) {
        uint32_t size = codegen::gen::scalar_size(passed.scalar);
        if (passed.scalar == Scalar::Ptr)
            size = word_bytes();
        uint8_t register_class = vir::VirClassInt;
        if (passed.scalar == Scalar::F32)
            register_class = vir::VirClassF32;
        else if (passed.scalar == Scalar::F64)
            register_class = vir::VirClassF64;
        how = {.kind = Passing::Kind::Registers,
               .pieces = 1,
               .classes = {register_class},
               .size = size,
               .align = size};
    }
    /* (a list of class type is given by reference) */
    Expression given = *e.arguments().begin();
    Value list;
    if (given.is_prvalue())
        list = expression(given, b);
    else
        list = address(given, b);
    Value at = b.next_argument(list, how);
    if (!at) {
        refuse(e.where(), "abi:calls", "lowering a va_arg on this target");
        return none;
    }
    /* (the lists hand out whole words) */
    uint32_t align = std::min(how.align, 8U);
    if (!passed.aggregate)
        return b.load({.address = at, .scalar = passed.scalar, .align = align});
    Value object = into.value_or(Value{});
    if (!into)
        object = temporary(type, b);
    auto layout = context.layout(type);
    b.copy(object, layout->alignment, at, align, layout->size);
    return object;
}

/* FLT_ROUNDS: arm64's FPCR.RMode plus one, mod 4; x86-64's x87 control
   word's RC (nearest, down, up, zero) as 1, 3, 2, 0, as clang reads it;
   WebAssembly has the first alone, as x86-64 without x87 */
Value Lowering::rounding_mode(FunctionBuilder &b)
{
    using codegen::gen::Binary;
    if (vir::target_is_wasm(back_end.target()))
        return b.integer(vir::Type::I32, 1);
    if (back_end.target() == vir::Target::X8664linux) {
        if (building && !back_end.has_x86_feature(*building, "x87"))
            return b.integer(vir::Type::I32, 1);
        Value held = b.slot(2, 2);
        OwnedArray<BackEnd::AssemblyOperand> operands;
        operands.append({.name = {}, .constraint = {"r", 1}});
        static constexpr std::string_view text = "fnstcw (%q0)";
        uint32_t statement =
            back_end.assembly({.text = {text.data(), text.size()},
                               .volatile_ = true,
                               .extended = true,
                               .outputs = 0},
                              operands, {}, {});
        const std::array<uint32_t, 6> words = {0, 1, 0, held.id, 0, 0};
        b.inline_assembly(statement, words.data(), words.size(),
                          vir::Type::Void);
        Value word =
            b.load({.address = held, .scalar = Scalar::U16, .align = 2});
        Value rc = b.binary(
            Binary::And,
            b.binary(Binary::Shr, b.convert(word, Scalar::U16, Scalar::I32),
                     b.integer(vir::Type::I32, 10), false, false),
            b.integer(vir::Type::I32, 3), false, false);
        Value shifted =
            b.binary(Binary::Shr, b.integer(vir::Type::I32, 0x2d),
                     b.binary(Binary::Shl, rc, b.integer(vir::Type::I32, 1),
                              false, false),
                     false, false);
        return b.binary(Binary::And, shifted, b.integer(vir::Type::I32, 3),
                        false, false);
    }
    Value x =
        b.binary(Binary::Add, b.fp_control(),
                 b.integer(vir::Type::I64, int64_t{1} << 22), false, false);
    x = b.binary(Binary::Shr, x, b.integer(vir::Type::I64, 22), false, false);
    return b.binary(Binary::And, b.convert(x, Scalar::I64, Scalar::I32),
                    b.integer(vir::Type::I32, 3), false, false);
}

/* the instruction TEXT, whose one operand is the general register it writes */
Value Lowering::register_read(const char *text, bool is_volatile,
                              vir::Type type, FunctionBuilder &b)
{
    OwnedArray<BackEnd::AssemblyOperand> operands;
    operands.append({.name = {}, .constraint = {"=r", 2}});
    uint32_t statement = back_end.assembly({.text = {text, strlen(text)},
                                            .volatile_ = is_volatile,
                                            .extended = true,
                                            .outputs = 1},
                                           operands, {}, {});
    /* one register output, x0 or rax, no inputs or clobbers */
    const std::array<uint32_t, 5> words = {1, 0, 0, 1, 0};
    return b.inline_assembly(statement, words.data(), words.size(), type);
}

/* [ext:clang_builtin_functions]: the thread pointer, TPIDR_EL0 or %fs:0 */
Value Lowering::thread_pointer(Expression e, FunctionBuilder &b)
{
    const char *text = "movq %%fs:0, %0";
    if (vir::target_is_wasm(back_end.target()))
        text = "global.get __tls_base\n\tlocal.set %0";
    else if (back_end.target() != vir::Target::X8664linux)
        text = "mrs %0, TPIDR_EL0";
    /* [impl.clang] "Target OS doesn't support __builtin_thread_pointer()":
       Windows' thread block is elsewhere */
    if (back_end.windows() && back_end.target() != vir::Target::A64Windows) {
        refuse(e.where(), "expr.call", "the thread pointer of this target");
        return b.integer(vir::Type::Ptr, 0);
    }
    return register_read(text, false, vir::Type::Ptr, b);
}

/* [ext:clang_builtin_functions]: arm64's virtual counter, as clang, and 0
   on WebAssembly; on x86-64 the rule has made it rdtsc */
Value Lowering::cycle_counter(FunctionBuilder &b)
{
    if (vir::target_is_wasm(back_end.target()))
        return b.integer(vir::Type::I64, 0);
    return register_read("mrs %0, CNTVCT_EL0", true, vir::Type::I64, b);
}

/* arm64's hints and barriers: the instruction's word, a barrier's CRm (its
   constant operand) in bits 8-11, as the C walker does */
struct ArmHint {
    std::string_view name;
    uint32_t word;
};
static constexpr std::array<ArmHint, 10> arm_hints = {
    {{.name = "__builtin_arm_nop", .word = 0xd503201f},
     {.name = "__builtin_arm_yield", .word = 0xd503203f},
     {.name = "__builtin_arm_wfe", .word = 0xd503205f},
     {.name = "__builtin_arm_wfi", .word = 0xd503207f},
     {.name = "__builtin_arm_sev", .word = 0xd503209f},
     {.name = "__builtin_arm_sevl", .word = 0xd50320bf},
     {.name = "__builtin_arm_clrex", .word = 0xd5033f5f},
     {.name = "__builtin_arm_isb", .word = 0xd50330df},
     {.name = "__builtin_arm_dmb", .word = 0xd50330bf},
     {.name = "__builtin_arm_dsb", .word = 0xd503309f}}};

/* arm64's CRC32 instructions, by the builtin's name */
struct ArmCrc32 {
    std::string_view name;
    std::string_view text;
};
static constexpr auto arm_crc32_instructions = std::to_array<ArmCrc32>({
    {.name = "__builtin_arm_crc32b", .text = "crc32b %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32h", .text = "crc32h %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32w", .text = "crc32w %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32d", .text = "crc32x %w0, %w1, %x2"},
    {.name = "__builtin_arm_crc32cb", .text = "crc32cb %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32ch", .text = "crc32ch %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32cw", .text = "crc32cw %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32cd", .text = "crc32cx %w0, %w1, %x2"},
});

Value Lowering::arm_crc32(Expression e, FunctionBuilder &b)
{
    std::array<Value, 2> given;
    uint32_t count = 0;
    for (Expression argument : e.arguments())
        given[count++] = expression(argument, b);
    std::string_view name = e.called().builtin_descriptor()->spelling;
    std::string_view text;
    for (const ArmCrc32 &one : arm_crc32_instructions)
        if (one.name == name)
            text = one.text;
    OwnedArray<BackEnd::AssemblyOperand> operands;
    operands.append(
        {.name = {}, .constraint = {"=r", 2}, .scalar = Scalar::U32});
    operands.append({.name = {}, .constraint = {"r", 1}});
    operands.append({.name = {}, .constraint = {"r", 1}});
    uint32_t statement = back_end.assembly({.text = {text.data(), text.size()},
                                            .volatile_ = false,
                                            .extended = true,
                                            .outputs = 1},
                                           operands, {}, {});
    /* SPEC-vir.md 8.6: operand 0 in w0, 1 in w0 and 2 in register 1, which
       is not clobbered */
    const std::array<uint32_t, 9> words = {
        1, 2, 0, 1, given[0].id, 2 | 1 << 8, given[1].id, 1, 0};
    return b.inline_assembly(statement, words.data(), words.size(),
                             vir::Type::I32);
}

/* the register `units` names, appended to `written` at `size`; o0:op1:CRn:
   CRm:op2, which the rule has checked, is s<o0>_<op1>_c<CRn>_c<CRm>_<op2>;
   false: no name the assembler takes */
bool Lowering::register_name(StringUnits units, std::array<char, 80> &written,
                             size_t &size) const
{
    constexpr std::array<std::string_view, 5> before = {"s", "_", "_c", "_c",
                                                        "_"};
    bool fields = false;
    for (uint32_t i = 0; i < units.count; i++)
        fields = fields || context.code_unit(units, i) == ':';
    uint32_t field = 0;
    for (uint32_t i = 0; i < units.count; i++) {
        auto c = static_cast<char>(context.code_unit(units, i));
        if (!c)
            break;
        std::string_view prefix;
        if (fields && (i == 0 || c == ':'))
            prefix = before[field++];
        for (char p : prefix) {
            if (size + 1 >= written.size())
                return false;
            written[size++] = p;
        }
        if (c == ':')
            continue;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_') ||
            size + 1 >= written.size())
            return false;
        written[size++] = c;
    }
    return true;
}

/* [ext:clang_builtin_functions] <arm_acle.h>'s hints, barriers, trap and
   system register read */
Value Lowering::arm_builtin(Expression e, FunctionBuilder &b)
{
    Value none = b.integer(vir::Type::I32, 0);
    BuiltinId id = e.called().builtin();
    Optional<Expression> argument;
    for (Expression given : e.arguments())
        argument = given;
    if (id == BuiltinId::ArmTrap) {
        if (auto number = constant(*argument))
            b.debugtrap(static_cast<uint32_t>(*number));
        return none;
    }
    if (id == BuiltinId::ArmHint) {
        std::string_view name = e.called().builtin_descriptor()->spelling;
        for (const ArmHint &hint : arm_hints) {
            if (hint.name != name)
                continue;
            uint32_t word = hint.word;
            if (argument)
                if (auto option = constant(*argument))
                    word |= static_cast<uint32_t>(*option) << 8;
            b.hint(word);
        }
        return none;
    }
    /* (the register a string literal names, as clang's llvm.read_register) */
    Expression text = argument->without_conversions();
    std::array<char, 80> written = {"mrs %0, "};
    size_t size = strlen(written.data());
    bool named = text.kind() == ExpressionKind::StringLiteral;
    if (named)
        named = register_name(text.string_units(), written, size);
    if (!named) {
        refuse(e.where(), "expr.call", "a system register that is not a name");
        return b.integer(vir::Type::I64, 0);
    }
    OwnedArray<BackEnd::AssemblyOperand> operands;
    operands.append(
        {.name = {}, .constraint = {"=r", 2}, .scalar = Scalar::U64});
    uint32_t statement = back_end.assembly({.text = {written.data(), size},
                                            .volatile_ = true,
                                            .extended = true,
                                            .outputs = 1},
                                           operands, {}, {});
    const std::array<uint32_t, 5> words = {1, 0, 0, 1, 0};
    return b.inline_assembly(statement, words.data(), words.size(),
                             vir::Type::I64);
}

/* [ext:clang_builtin_functions] __builtin_cpu_init, _supports and _is: as
   clang, reads of the tables libgcc or compiler-rt fills */
Value Lowering::cpu_builtin(Expression e, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    Value none = b.integer(vir::Type::I32, 0);
    BuiltinId id = e.called().builtin();
    if (back_end.target() != vir::Target::X8664linux) {
        refuse(e.where(), "expr.call", "a CPU builtin of this target");
        return none;
    }
    if (id == BuiltinId::CpuInit) {
        codegen::gen::Signature signature;
        Symbol fill = back_end.declared_function("__cpu_indicator_init", 20);
        b.call(b.symbol_address(fill.reference()), signature, {}, 0,
               Scalar::Ptr, false);
        return none;
    }
    bool is = id == BuiltinId::CpuIs;
    Expression text = (*e.arguments().begin()).without_conversions();
    if (text.kind() != ExpressionKind::StringLiteral) {
        refuse(e.where(), "expr.call", "a CPU builtin's name");
        return none;
    }
    StringUnits units = text.string_units();
    /* (one with a null character in it names none) */
    std::array<char, 64> name{};
    bool fits = units.count < name.size();
    for (uint32_t i = 0; fits && i < units.count; i++) {
        name[i] = static_cast<char>(context.code_unit(units, i));
        fits = name[i] != '\0';
    }
    Optional<BackEnd::CpuQuery> query;
    if (fits)
        query = back_end.x86_cpu_query(name.data(), is);
    /* (the rule has warned of an unknown feature, which none has, and
       rejected an unknown CPU) */
    if (!query)
        return none;
    if (!query->table[0])
        return none;
    uint32_t words = 3;
    if (!strcmp(query->table, "__cpu_model"))
        words = 4;
    Symbol table = back_end.declared_bytes(query->table, strlen(query->table),
                                           uint64_t{4} * words, 4);
    Value at =
        b.offset(b.symbol_address(table.reference()), int64_t{4} * query->word);
    Value word = b.load({.address = at, .scalar = Scalar::U32, .align = 4});
    if (is)
        return b.compare(codegen::gen::Compare::Eq, word,
                         b.integer(vir::Type::I32, query->value), false);
    word = b.binary(Binary::Shr, word, b.integer(vir::Type::I32, query->value),
                    false, false);
    return b.binary(Binary::And, word, b.integer(vir::Type::I32, 1), false,
                    false);
}

/* a function <immintrin.h> declares and defines nowhere, an instruction;
   none: `e` calls no such function */
Optional<Value> Lowering::header_instruction(Expression e, FunctionBuilder &b)
{
    X86Operation operation = e.called().header_instruction();
    if (back_end.target() != vir::Target::X8664linux ||
        operation == X86Operation::None)
        return none_value;
    if (auto made = X86Builtins(*this, b).instruction(operation, e))
        return made;
    refuse(e.where(), "expr.call",
           "a function of the x86 headers that is an instruction");
    return b.integer(vir::Type::I32, 0);
}

static Optional<BitOperation> bit_operation(BuiltinId id)
{
    switch (id) {
    case BuiltinId::Popcount:
    case BuiltinId::Popcountg:
        return BitOperation::Popcount;
    case BuiltinId::Parity:
        return BitOperation::Parity;
    case BuiltinId::Clz:
        return BitOperation::Clz;
    case BuiltinId::Ctz:
        return BitOperation::Ctz;
    case BuiltinId::Clzg:
        return BitOperation::ClzOrWidth;
    case BuiltinId::Ctzg:
        return BitOperation::CtzOrWidth;
    case BuiltinId::Ffs:
        return BitOperation::Ffs;
    case BuiltinId::Clrsb:
        return BitOperation::Clrsb;
    case BuiltinId::Bswap:
    case BuiltinId::Bswapg:
        return BitOperation::Bswap;
    case BuiltinId::Bitreverse:
    case BuiltinId::Bitreverseg:
        return BitOperation::Bitreverse;
    default:
        return none_value;
    }
}

Optional<NumberClass> number_class(BuiltinId id)
{
    switch (id) {
    case BuiltinId::IsNan:
        return NumberClass::Nan;
    case BuiltinId::IsInf:
        return NumberClass::Infinite;
    case BuiltinId::IsFinite:
        return NumberClass::Finite;
    case BuiltinId::IsNormal:
        return NumberClass::Normal;
    case BuiltinId::IsSubnormal:
        return NumberClass::Subnormal;
    case BuiltinId::IsZero:
        return NumberClass::Zero;
    case BuiltinId::IsSignaling:
        return NumberClass::Signaling;
    case BuiltinId::IsInfSign:
        return NumberClass::InfiniteSign;
    case BuiltinId::Signbit:
        return NumberClass::Negative;
    default:
        return none_value;
    }
}

/* [ext:clang_bit_int]: a builtin function of a _BitInt's own width: the
   generic bit functions, rotations and alignments */
static bool takes_bit_precise(BuiltinId id)
{
    switch (id) {
    case BuiltinId::Popcountg:
    case BuiltinId::Clzg:
    case BuiltinId::Ctzg:
    case BuiltinId::Bswapg:
    case BuiltinId::Bitreverseg:
    case BuiltinId::AlignUp:
    case BuiltinId::AlignDown:
    case BuiltinId::IsAligned:
    case BuiltinId::StdcRotateLeft:
    case BuiltinId::StdcRotateRight:
        return true;
    default:
        return false;
    }
}

/* OPTIMIZATION: `e`, a call of __builtin_clzg or _ctzg, asks for the width of
   a zero, which the count is without a test: std::countl_zero's */
bool Lowering::counts_zero_itself(Expression e)
{
    auto of_zero = constant(e.argument(1));
    return of_zero &&
           *of_zero ==
               int64_t{context.width(e.argument(0).type().representation())};
}

/* [ext:clang_builtin_functions]: the items of an os_log() format written
   into the buffer, at any alignment; an argument in none is not evaluated */
Value Lowering::os_log(Expression e, FunctionBuilder &b)
{
    ScratchFrame<Expression> arguments(context.scratch);
    for (Expression argument : e.arguments())
        arguments.append(argument);
    auto read = context.os_log_layout(arguments[1], arguments.size() - 2);
    VCHECK(read && !read->error);
    cc::OsLogLayout layout = *read;
    Value buffer = expression(arguments[0], b);
    ScratchFrame<Value> values(context.scratch);
    for (uint32_t i = 0; i < layout.count; i++) {
        cc::OsLogItem &item = layout.items[i];
        Value value;
        if (item.argument < 0) {
            vir::Type of = vir::Type::I32;
            if (item.size == 8)
                of = vir::Type::I64;
            value = b.integer(of, static_cast<int64_t>(item.value));
        } else {
            Expression argument =
                arguments[2 + static_cast<uint32_t>(item.argument)];
            auto scalar = scalar_of(argument.type());
            if (!scalar) {
                refuse(e.where(), "ext:builtins",
                       "lowering an os_log() argument of this type");
                return buffer;
            }
            value = expression(argument, b);
            item.size =
                static_cast<uint8_t>(codegen::gen::scalar_size(*scalar));
        }
        values.append(value);
    }
    int64_t at = 0;
    auto put = [&](Value value, Scalar scalar) {
        b.store({.address = b.offset(buffer, at), .scalar = scalar, .align = 1},
                value);
        at += codegen::gen::scalar_size(scalar);
    };
    auto byte = [&](uint32_t value) {
        put(b.integer(vir::Type::I32, value), Scalar::U8);
    };
    byte(layout.summary());
    byte(layout.count);
    for (uint32_t i = 0; i < layout.count; i++) {
        const cc::OsLogItem &item = layout.items[i];
        byte(item.descriptor);
        byte(item.size);
        if (item.argument >= 0) {
            Expression argument =
                arguments[2 + static_cast<uint32_t>(item.argument)];
            put(values[i], *scalar_of(argument.type()));
        } else if (item.size == 8) {
            put(values[i], Scalar::U64);
        } else if (item.size) {
            put(values[i], Scalar::U32);
        }
    }
    return buffer;
}

/* __builtin_alloca: `size` bytes that the function's end gives back */
Value Lowering::stack_space(Expression e, Value size, FunctionBuilder &b,
                            bool zeroed)
{
    /* [ext:clang_vla]: a variable length array's end gives the stack
       back, a later alloca's block with it */
    for (const LiveObject &object : live)
        if (object.kind == LiveObject::Kind::Object && !object.of)
            refuse(e.where(), "expr",
                   "lowering __builtin_alloca where a variable length "
                   "array is in scope");
    /* (the handler's end gives the stack back; cl refuses it too) */
    for (const LiveObject &object : live)
        if (object.kind == LiveObject::Kind::Handled &&
            context.microsoft_layout()) {
            refuse(e.where(), "except.handle",
                   "__builtin_alloca in a handler, by Microsoft's ABI");
            break;
        }
    Value space = zeroed ? zeroed_allocation(size, b) : b.stack_allocate(size);
    keep_stack(b);
    return space;
}

/* [impl.clang]: the operation of a builtin function's call */
Value Lowering::builtin_call(Expression e, FunctionBuilder &b,
                             Optional<Value> into)
{
    BuiltinId id = e.called().builtin();
    if (id == BuiltinId::VaArg)
        return variadic_argument(e, b, into);
    if (id == BuiltinId::X86 && vir::target_is_wasm(back_end.target()))
        return WasmBuiltins(*this, b).call(e, into);
    if (id == BuiltinId::X86)
        return X86Builtins(*this, b).call(e, into);
    if (e.called().builtin_descriptor()->atomic && id != BuiltinId::ThreadFence)
        return atomic_call(e, b, into);
    Value none = b.integer(vir::Type::I32, 0);
    if (id == BuiltinId::Assume) {
        assume(e.argument(0), b);
        return none;
    }
    switch (id) {
    case BuiltinId::FltRounds:
        return rounding_mode(b);
    case BuiltinId::ThreadPointer:
        return thread_pointer(e, b);
    case BuiltinId::CycleCounter:
        return cycle_counter(b);
    /* the stack pointer, after the prologue (as clang) */
    case BuiltinId::StackAddress:
        return b.stack_save();
    case BuiltinId::ResultAddress:
        if (result_in_memory)
            return *result_object;
        return b.integer(vir::Type::Ptr, 0);
    case BuiltinId::ArmSve:
        return sve_builtin(e, b, into);
    case BuiltinId::ArmCrc32:
        return arm_crc32(e, b);
    case BuiltinId::ArmHint:
    case BuiltinId::ArmTrap:
    case BuiltinId::ArmRsr64:
        return arm_builtin(e, b);
    case BuiltinId::OsLogFormat:
        return os_log(e, b);
    case BuiltinId::CpuInit:
    case BuiltinId::CpuIs:
    case BuiltinId::CpuSupports:
        return cpu_builtin(e, b);
    default:
        break;
    }
    if (id == BuiltinId::ObjectSize) {
        /* [ext:gnu_attributes]: the size the caller passed */
        auto asked = constant(*std::next(e.arguments().begin()));
        if (asked)
            if (auto passed = passed_size(*e.arguments().begin(),
                                          static_cast<uint64_t>(*asked), b))
                return to_word(*passed, b);
        if (auto known = constant(e))
            return to_word(b.integer(vir::Type::I64, *known), b);
        /* (an object the analysis did not find: the largest size, or the
           least of the kinds that ask for a minimum) */
        auto kind = constant(*std::next(e.arguments().begin()));
        if (!kind) {
            refuse(e.where(), "expr.call", "an object size of this kind");
            return none;
        }
        const bool least = (*kind & 2) != 0;
        /* [impl.clang]: where the function is inlined the whole object may
           be known, which is no least size of a part of it */
        if (!back_end.is_unoptimized() && *kind != 3 && !b.is_terminated())
            return to_word(
                b.object_size(expression(*e.arguments().begin(), b), least), b);
        return to_word(b.integer(vir::Type::I64, least ? 0 : -1), b);
    }
    /* (what is not known to be lock-free libatomic says) */
    if (id == BuiltinId::AlwaysLockFree || id == BuiltinId::IsLockFree)
        return lock_free_query(e, b);
    if (BigIntegerLowering::is_builtin(*this, e))
        return BigIntegerLowering(*this, b).builtin(e, into);
    if (computes_in_two_words(e))
        return two_word_builtin(e, b, into);
    if (id == BuiltinId::Powi)
        return power_of_integer(e, b, into);
    if (auto made = float_builtin(e, b, into))
        return *made;
    if ((id == BuiltinId::QuietNan || id == BuiltinId::SignalingNan) &&
        is_extended(wide_kind(e.type())))
        return wide_nan(e, expression(*e.arguments().begin(), b), b, into);
    Scalar to = Scalar::I32;
    ScratchFrame<Value> values(context.scratch);
    std::array<BuiltinOperand, 8> operands;
    uint32_t count = 0;
    bool held = true;
    if (!e.type().is_void()) {
        held = static_cast<bool>(scalar_of(e.type()));
        to = scalar_of(e.type()).value_or(to);
    }
    for (Expression argument : e.arguments()) {
        auto scalar = scalar_of(argument.type());
        /* (a va_list of class type is passed by reference) */
        if (argument.is_prvalue())
            held = held && scalar;
        if (!held) {
            refuse(e.where(), "basic.fundamental",
                   "lowering a builtin of this type");
            return none;
        }
        Value value;
        if (argument.is_prvalue())
            value = expression(argument, b);
        else
            value = address(argument, b);
        /* [ext:clang_bit_int]: of a _BitInt narrower than its holder, the
           builtins that take its own width, and the alignments */
        uint32_t width = 0;
        if (auto narrower = padded_width(argument.type().loaded_type());
            narrower && !e.called().builtin_descriptor()->atomic) {
            if (!takes_bit_precise(id)) {
                refuse(e.where(), "ext:clang_bit_int",
                       "lowering this builtin of a _BitInt");
                return none;
            }
            width = *narrower;
        }
        values.append(value);
        if (count < operands.size())
            operands[count++] = {.value = value,
                                 .scalar = scalar.value_or(Scalar::Ptr),
                                 .width = width};
    }
    if (!held) {
        refuse(e.where(), "basic.fundamental",
               "lowering a builtin of this type");
        return none;
    }
    BuiltinCode code(b, back_end.target());
    auto pointee = [&](uint32_t i) {
        for (Expression argument : e.arguments())
            if (i-- == 0)
                return argument.type().as_pointer()->pointee();
        VBUG("a builtin without its operand");
    };
    if (const auto operation = bit_operation(id)) {
        /* (of one bit, itself) */
        if ((id == BuiltinId::Bswapg || id == BuiltinId::Bitreverseg) &&
            operands[0].scalar == Scalar::Bool)
            return values[0];
        if (count == 2 && !counts_zero_itself(e))
            return code.bits_or(*operation, operands[0], values[1], to);
        return code.bits(*operation, operands[0], to);
    }
    if (const auto which = number_class(id))
        return code.classification(*which, operands[0]);
    switch (id) {
    case BuiltinId::Expect:
    case BuiltinId::Launder:
    case BuiltinId::AssumeAligned:
        return values[0];
    case BuiltinId::Discard:
        return none;
    case BuiltinId::Trap:
        b.trap();
        return none;
    case BuiltinId::Unreachable:
        b.unreachable();
        return none;
    /* [impl.clang]: libgcc's function, and nothing on x86-64, whose
       instruction cache follows what is written */
    case BuiltinId::ClearCache:
        if (back_end.target() != vir::Target::X8664linux) {
            std::array<Value, 2> range = {values[0], values[1]};
            (void)runtime_call("__clear_cache", {range.data(), range.size()},
                               none_value, false, b);
        }
        return none;
    case BuiltinId::Debugtrap:
        b.debugtrap(0xf000);
        return none;
    case BuiltinId::RotateLeft:
    case BuiltinId::StdcRotateLeft:
        return code.rotate(operands[0], operands[1], false);
    case BuiltinId::RotateRight:
    case BuiltinId::StdcRotateRight:
        return code.rotate(operands[0], operands[1], true);
    case BuiltinId::AddCarry:
    case BuiltinId::SubCarry:
        return code.carry(id == BuiltinId::SubCarry, operands[0], values[1],
                          values[2], values[3]);
    case BuiltinId::AddOverflow:
        return code.overflow(codegen::gen::Binary::Add, operands[0],
                             operands[1], values[2], *scalar_of(pointee(2)));
    case BuiltinId::SubOverflow:
        return code.overflow(codegen::gen::Binary::Sub, operands[0],
                             operands[1], values[2], *scalar_of(pointee(2)));
    case BuiltinId::MulOverflow:
        return code.overflow(codegen::gen::Binary::Mul, operands[0],
                             operands[1], values[2], *scalar_of(pointee(2)));
    case BuiltinId::IsFpClass: {
        auto classes = constant(*std::next(e.arguments().begin()));
        if (!classes)
            break;
        return code.classification(NumberClass::OneOf, operands[0],
                                   static_cast<uint64_t>(*classes));
    }
    case BuiltinId::FpClassify:
        return code.classify(
            {values[0], values[1], values[2], values[3], values[4]},
            operands[5]);
    case BuiltinId::IsGreater:
        return b.compare_quiet(Compare::Gt, values[0], values[1]);
    case BuiltinId::IsGreaterEqual:
        return b.compare_quiet(Compare::Ge, values[0], values[1]);
    case BuiltinId::IsLess:
        return b.compare_quiet(Compare::Lt, values[0], values[1]);
    case BuiltinId::IsLessEqual:
        return b.compare_quiet(Compare::Le, values[0], values[1]);
    case BuiltinId::IsLessGreater:
        return code.less_or_greater(values[0], values[1]);
    case BuiltinId::IsUnordered:
        return code.unordered(values[0], values[1]);
    case BuiltinId::AlignUp:
        return code.alignment(Alignment::Up, operands[0], operands[1]);
    case BuiltinId::AlignDown:
        return code.alignment(Alignment::Down, operands[0], operands[1]);
    case BuiltinId::IsAligned:
        return code.alignment(Alignment::Is, operands[0], operands[1]);
    case BuiltinId::QuietNan:
    case BuiltinId::SignalingNan:
        return nan(e, values[0], b);
    case BuiltinId::Fabs:
    case BuiltinId::Fabsf:
    /* (a long double that is a double) */
    case BuiltinId::Fabsl:
        return b.absolute(values[0]);
    case BuiltinId::CopySign:
        return code.copy_sign(operands[0], operands[1]);
    case BuiltinId::ReturnAddress:
    case BuiltinId::FrameAddress: {
        auto level = constant(*e.arguments().begin());
        if (!level)
            break;
        if (id == BuiltinId::ReturnAddress)
            return b.return_address(static_cast<uint32_t>(*level));
        return b.frame_address(static_cast<uint32_t>(*level));
    }
    case BuiltinId::Setjmp:
        return b.set_jump(values[0]);
    case BuiltinId::Longjmp:
        b.long_jump(values[0]);
        return none;
    case BuiltinId::ClearPadding:
        if (!clear_padding(pointee(0), values[0], b))
            break;
        return none;
    /* [abi:class-types]: the virtual table pointer is at the object's
       start */
    case BuiltinId::GetVtablePointer:
        return b.load(pointer_place(values[0]));
    case BuiltinId::TriviallyRelocate: {
        auto layout = context.layout(pointee(0));
        Value size = b.binary(
            codegen::gen::Binary::Mul, from_word(values[2], false, b),
            b.integer(vir::Type::I64, static_cast<int64_t>(layout->size)),
            false, false);
        codegen::gen::Signature signature;
        signature.result(Scalar::Ptr);
        signature.parameter(Scalar::Ptr);
        signature.parameter(Scalar::Ptr);
        signature.parameter(word_scalar());
        Symbol move = back_end.declared_function("memmove", 7);
        const std::array<Value, 3> passed = {values[0], values[1],
                                             to_word(size, b)};
        return b.call(b.symbol_address(move.reference()), signature,
                      passed.data(), 3, Scalar::Ptr, true);
    }
    case BuiltinId::VaStart:
        b.start_list(values[0]);
        return none;
    case BuiltinId::VaEnd:
        return none;
    case BuiltinId::VaCopy: {
        Type list = context.builtin_va_list(e.where());
        auto layout = context.layout(list);
        b.copy(values[0], layout->alignment, values[1], layout->alignment,
               layout->size);
        return none;
    }
    case BuiltinId::Alloca:
    case BuiltinId::AllocaUninitialized:
        return stack_space(e, from_word(values[0], false, b), b,
                           id == BuiltinId::Alloca);
    /* the stack pointer is a multiple of 16 bytes: more (the alignment is
       in bits) is rounded up in a block that much larger */
    case BuiltinId::AllocaWithAlign:
    case BuiltinId::AllocaWithAlignUninitialized: {
        auto asked = constant(e.argument(1));
        if (!asked)
            break;
        int64_t align = *asked / 8;
        Value size = from_word(values[0], false, b);
        bool zeroed = id == BuiltinId::AllocaWithAlign;
        if (align <= 16)
            return stack_space(e, size, b, zeroed);
        size = b.binary(codegen::gen::Binary::Add, size,
                        b.integer(vir::Type::I64, align - 16), false, false);
        return code.alignment(
            Alignment::Up,
            {.value = stack_space(e, size, b, zeroed), .scalar = Scalar::Ptr},
            {.value = b.integer(vir::Type::I64, align), .scalar = Scalar::I64});
    }
    case BuiltinId::CoroutineResume:
    case BuiltinId::CoroutineDestroy:
    case BuiltinId::CoroutineDone:
    case BuiltinId::CoroutinePromise:
    case BuiltinId::CoroutineNoop:
        return coroutine_builtin(e, id, values, b);
    case BuiltinId::ThreadFence:
        b.fence();
        return none;
    default:
        break;
    }
    refuse(e.where(), "expr.call", "lowering this builtin");
    return none;
}

} // namespace cplusplus::sema

} // extern "C++"
