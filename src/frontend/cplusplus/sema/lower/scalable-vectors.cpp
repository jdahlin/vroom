/*
 * scalable-vectors.cpp: [impl.clang] the sizeless types of Arm's SVE.  An
 * object is in memory, with room for the largest vector length, and in a z or
 * p register only within an instruction's text or a call (GROUP_SCALABLE in
 * SPEC-vir.md 9.1).  Another compiler's object has the bytes of the vector
 * length alone, so one is copied through a register, never by its size.
 */
module;

#include <array>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

namespace
{
/* The text of a builtin: %0 is the result, or the address of a scalable one
   (unused where there is none), and %1... the arguments, a scalable one's its address.  An svpattern, the
   only argument of those that have one, is written at the `$`. */
struct SveBuiltin {
    std::string_view name;
    std::string_view text;
};
constexpr auto sve_builtins = std::to_array<SveBuiltin>({
    {.name = "svcntb_pat", .text = "cntb %0, #$"},
    {.name = "svcntw_pat", .text = "cntw %0, #$"},
    {.name = "svcntd_pat", .text = "cntd %0, #$"},
    {.name = "svptrue_pat_b8", .text = "ptrue p0.b, #$\n\tstr p0, [%0]"},
    {.name = "svptrue_pat_b32", .text = "ptrue p0.s, #$\n\tstr p0, [%0]"},
    {.name = "svptrue_pat_b64", .text = "ptrue p0.d, #$\n\tstr p0, [%0]"},
    {.name = "svptest_any",
     .text = "ldr p0, [%1]\n\tldr p1, [%2]\n\tptest p0, p1.b\n\t"
             "cset %w0, ne"},
    {.name = "svptest_first",
     .text = "ldr p0, [%1]\n\tldr p1, [%2]\n\tptest p0, p1.b\n\t"
             "cset %w0, mi"},
    {.name = "svbrkb_b_z",
     .text = "ldr p0, [%1]\n\tldr p1, [%2]\n\tbrkb p0.b, p0/z, p1.b\n\t"
             "str p0, [%0]"},
    {.name = "svcntp_b32",
     .text = "ldr p0, [%1]\n\tldr p1, [%2]\n\tcntp %0, p0, p1.s"},
    {.name = "svcntp_b64",
     .text = "ldr p0, [%1]\n\tldr p1, [%2]\n\tcntp %0, p0, p1.d"},
    {.name = "svwhilelt_b8_u64",
     .text = "whilelo p0.b, %1, %2\n\tstr p0, [%0]"},
    {.name = "svwhilelt_b32_u64",
     .text = "whilelo p0.s, %1, %2\n\tstr p0, [%0]"},
    {.name = "svwhilelt_b64_u64",
     .text = "whilelo p0.d, %1, %2\n\tstr p0, [%0]"},
    {.name = "svld1_u8",
     .text = "ldr p0, [%1]\n\tld1b {z31.b}, p0/z, [%2]\n\tstr z31, [%0]"},
    {.name = "svld1_u32",
     .text = "ldr p0, [%1]\n\tld1w {z31.s}, p0/z, [%2]\n\tstr z31, [%0]"},
    {.name = "svld1_u64",
     .text = "ldr p0, [%1]\n\tld1d {z31.d}, p0/z, [%2]\n\tstr z31, [%0]"},
    {.name = "svld1_f64",
     .text = "ldr p0, [%1]\n\tld1d {z31.d}, p0/z, [%2]\n\tstr z31, [%0]"},
    {.name = "svcmpeq_n_u32",
     .text = "ldr p0, [%1]\n\tldr z30, [%2]\n\tdup z31.s, %w3\n\t"
             "cmpeq p0.s, p0/z, z30.s, z31.s\n\tstr p0, [%0]"},
    {.name = "svcmpeq_n_u64",
     .text = "ldr p0, [%1]\n\tldr z30, [%2]\n\tdup z31.d, %3\n\t"
             "cmpeq p0.d, p0/z, z30.d, z31.d\n\tstr p0, [%0]"},
    {.name = "svcmpeq_n_f64",
     .text = "ldr p0, [%1]\n\tldr z30, [%2]\n\tdup z31.d, %3\n\t"
             "fcmeq p0.d, p0/z, z30.d, z31.d\n\tstr p0, [%0]"},
    /* (its 16 arguments are in memory at %1) */
    {.name = "svdupq_n_u8",
     .text = "ptrue p0.b\n\tld1rqb {z31.b}, p0/z, [%1]\n\tstr z31, [%0]"},
    {.name = "svlsr_n_u8_x",
     .text = "ldr p0, [%1]\n\tldr z30, [%2]\n\tdup z31.b, %w3\n\t"
             "lsr z30.b, p0/m, z30.b, z31.b\n\tstr z30, [%0]"},
    /* (of an inactive element any value will do) */
    {.name = "svand_n_u8_x",
     .text = "ldr z30, [%2]\n\tdup z31.b, %w3\n\t"
             "and z30.d, z30.d, z31.d\n\tstr z30, [%0]"},
    {.name = "svtbl_u8",
     .text = "ldr z30, [%1]\n\tldr z31, [%2]\n\t"
             "tbl z31.b, {z30.b}, z31.b\n\tstr z31, [%0]"},
    {.name = "svcreate2_u8",
     .text = "ldr z30, [%1]\n\tldr z31, [%2]\n\tstr z30, [%0]\n\t"
             "str z31, [%0, #1, mul vl]"},
    {.name = "svst2_u8",
     .text = "ldr p0, [%1]\n\tldr z30, [%3]\n\tldr z31, [%3, #1, mul vl]"
             "\n\tst2b {z30.b, z31.b}, p0, [%2]"},
});

/* z30 and z31, which every procedure call standard leaves to the callee; p0
   and p1 are too, and no value is in a p register */
constexpr uint32_t scratch_vectors = 3U << 30;

/* SPEC-vir.md 8.6: the inputs `given`, operand `first` and on, in x0 and on;
   a result, if any, is operand 0 in x0 */
Value instructions(BackEnd &back_end, std::string_view text, bool has_result,
                   const OwnedArray<Value> &given, FunctionBuilder &b)
{
    OwnedArray<BackEnd::AssemblyOperand> operands;
    OwnedArray<uint32_t> words;
    uint32_t first = 0;
    vir::Type type = vir::Type::Void;
    if (has_result) {
        operands.append(
            {.name = {}, .constraint = {"=r", 2}, .scalar = Scalar::U64});
        first = 1;
        type = vir::Type::I64;
    }
    words.append(first);
    words.append(given.size());
    if (has_result)
        words.append(0);
    for (uint32_t i = 0; i < given.size(); i++) {
        operands.append(
            {.name = {}, .constraint = {"r", 1}, .scalar = Scalar::U64});
        words.append((i + first) | i << 8);
        words.append(given[i].id);
    }
    words.append(first);
    words.append(scratch_vectors);
    OwnedArray<CheckedSpan<const char>> clobbers;
    clobbers.append({"cc", 2});
    clobbers.append({"memory", 6});
    uint32_t statement = back_end.assembly({.text = {text.data(), text.size()},
                                            .volatile_ = false,
                                            .extended = true,
                                            .outputs = first},
                                           operands, clobbers, {});
    return b.inline_assembly(statement, words.data(), words.size(), type);
}
} // namespace

/* the object of type `type` at `to` made a copy of the one at `from` */
void Lowering::copy_scalable(Type type, Value to, Value from,
                             FunctionBuilder &b)
{
    OwnedArray<Value> given;
    given.append(to);
    given.append(from);
    std::string_view text = "ldr z31, [%1]\n\tstr z31, [%0]";
    if (type.is_scalable_predicate())
        text = "ldr p0, [%1]\n\tstr p0, [%0]";
    if (type.is_scalable_pair())
        text = "ldr z30, [%1]\n\tldr z31, [%1, #1, mul vl]\n\t"
               "str z30, [%0]\n\tstr z31, [%0, #1, mul vl]";
    (void)instructions(back_end, text, false, given, b);
}

bool Lowering::names_variable(Expression e)
{
    return e.kind() == ExpressionKind::Name && e.named().as_variable();
}

/* where the value of e, of a scalable type, is; `unchanged`: nothing
   evaluated before it is read writes a variable, which is then read where it
   is */
Value Lowering::scalable_operand(Expression e, bool unchanged,
                                 FunctionBuilder &b)
{
    if (unchanged && e.kind() == ExpressionKind::LvalueToRvalue &&
        names_variable(e.operand()))
        return address(e.operand(), b);
    return expression(e, b);
}

/* [impl.clang]: one of <arm_sve.h>'s, called __builtin_sve_NAME */
Value Lowering::sve_builtin(Expression e, FunctionBuilder &b,
                            Optional<Value> into)
{
    std::string_view name = e.called().builtin_descriptor()->spelling;
    name.remove_prefix(strlen("__builtin_sve_"));
    std::string_view text;
    for (const SveBuiltin &one : sve_builtins)
        if (one.name == name)
            text = one.text;
    const bool in_memory = e.type().is_scalable();
    OwnedArray<Value> given;
    /* (%0 is an operand though nothing is stored) */
    const bool has_result = !in_memory && !e.type().is_void();
    if (!in_memory && !has_result)
        given.append(b.integer(vir::Type::I64, 0));
    else if (in_memory && into)
        given.append(*into);
    else if (in_memory)
        given.append(temporary(e.type(), b));
    std::array<char, 80> written;
    if (size_t at = text.find('$'); at != std::string_view::npos) {
        int64_t pattern = constant(e.argument(0)).value_or(31);
        int size = snprintf(
            written.data(), written.size(), "%.*s%d%.*s", static_cast<int>(at),
            text.data(), static_cast<int>(pattern),
            static_cast<int>(text.size() - at - 1), text.data() + at + 1);
        text = {written.data(), static_cast<size_t>(size)};
    } else {
        /* (a call among the arguments may change a variable) */
        bool unchanged = true;
        for (Expression argument : e.arguments())
            if (!names_variable(argument.without_conversions()) &&
                !constant(argument))
                unchanged = false;
        const bool is_table = name == "svdupq_n_u8";
        Value table{};
        if (is_table) {
            table = b.slot(16, 16);
            given.append(table);
        }
        int64_t at_byte = 0;
        for (Expression argument : e.arguments()) {
            if (is_table) {
                b.store({.address = b.offset(table, at_byte++),
                         .scalar = Scalar::U8,
                         .align = 1},
                        expression(argument, b));
                continue;
            }
            if (argument.type().is_scalable()) {
                given.append(scalable_operand(argument, unchanged, b));
                continue;
            }
            Value value = expression(argument, b);
            if (scalar_of(argument.type()) == Scalar::F64)
                value = b.bitcast(value, vir::Type::I64);
            given.append(value);
        }
    }
    Value made = instructions(back_end, text, has_result, given, b);
    if (!has_result)
        return given[0];
    if (scalar_of(e.type()) != Scalar::U64)
        return b.convert(made, Scalar::U64, Scalar::I32);
    return made;
}

} // namespace cplusplus::sema

} // extern "C++"
