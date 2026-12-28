/*
 * wasm-operators: rules on VIR's WebAssembly operators (Op::Wasm, what the
 * intrinsics and the vector operators are), a target-only VIR pass
 * (doc/PLAN-vir-passes.md).  On a canonical function, after the simplifier:
 *
 *   - an operator that reads the low half of its operand (extend_low_*,
 *     convert_low_*, promote_low_*), whose operand is 8 bytes that were half
 *     of a vector and are one again: of that vector; its high half: extend_high_*;
 *   - a product of two such extensions: extmul_low_* or extmul_high_*;
 *   - x & ~y: v128.andnot x, y;
 *   - a shift by n & (the lane's bits - 1): by n, which the instruction takes
 *     so;
 *   - one byte four times in an i32, in every lane: i8x16.splat;
 *   - the low halves of f32x4.demote_f64x2_zero x and of zeros: that alone;
 *   - an insert of the constant that the lane holds already: the vector;
 *   - a test's 0 or 1 compared with 0: itself.
 *
 * What the rewrites leave unused goes through vir::dead_values_remove.
 */
#include <array>
#include <cstdint>
#include <string_view>

#include "arch/wasm/vector-operators.h"
#include "lowering-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "../../../codegen/vir/pass-table.h"

namespace codegen
{

namespace
{

/* the name without its first `count` characters, and those (substr throws,
   which needs the C++ library) */
std::string_view past(std::string_view name, size_t count)
{
    if (count > name.size())
        return {};
    name.remove_prefix(count);
    return name;
}

std::string_view first(std::string_view name, size_t count)
{
    if (count > name.size())
        return name;
    name.remove_suffix(name.size() - count);
    return name;
}

/* the name of value v's operator, "": it is none */
std::string_view operator_name(const vir::Function *f, uint32_t v)
{
    if (f->insns[v].op != vir::Op::Wasm)
        return {};
    return ::wasm::vector_operator_of(f->insns[v].c).name;
}

/* `shape`.`operation` in place of value q's instruction; false: no such one */
bool become(vir::Function *f, uint32_t q, std::string_view shape,
            std::string_view operation, uint32_t a, uint32_t b)
{
    const uint32_t at = ::wasm::vector_operator_find(shape, operation);

    if (at == ::wasm::vector_operator_none)
        return false;
    vir::Insn &in = f->insns[q];
    in.op = vir::Op::Wasm;
    in.a = a;
    in.b = b;
    in.c = ::wasm::vector_operator_code(at);
    return true;
}

uint32_t without_casts(const vir::Function *f, uint32_t v)
{
    while (f->insns[v].op == vir::Op::Bitcast)
        v = f->insns[v].a;
    return v;
}

bool is_register(const vir::Function *f, uint32_t v)
{
    const vir::Type type = f->insns[v].type;
    return vir::type_is_vector(type) && vir::type_size(type) == 16;
}

/* half of a vector: 0 the low one, 1 the high one */
struct Half {
    uint32_t vector = 0;
    uint32_t which = 0;
};

/* the 8 bytes from byte `first` of Vshuffle v, when they are half of one of
   its operands */
bool shuffled_half(const vir::Function *f, uint32_t v, uint32_t first,
                   Half *half)
{
    const vir::Insn &in = f->insns[v];
    auto choice = [&](uint32_t k) {
        return f->extra[in.c + k / 4] >> (k % 4 * 8) & 0xff;
    };
    const uint32_t from = choice(first);

    if (from >= 32 || from % 8)
        return false;
    for (uint32_t k = 1; k < 8; k++)
        if (choice(first + k) != from + k)
            return false;
    half->vector = in.a;
    if (from >= 16)
        half->vector = in.b;
    half->which = from / 8 % 2;
    return true;
}

/* where the low half of vector v comes from */
Half low_half(const vir::Function *f, uint32_t v)
{
    Half half = {.vector = v, .which = 0};

    for (uint32_t steps = 0; steps < 16; steps++) {
        const uint32_t at = without_casts(f, half.vector);
        const vir::Insn &in = f->insns[at];
        if (!is_register(f, at))
            break;
        if (in.op == vir::Op::Vshuffle) {
            if (!shuffled_half(f, at, 8 * half.which, &half))
                break;
            continue;
        }
        uint32_t bytes = 0;
        if (in.op == vir::Op::Vsplat)
            bytes = in.a;
        else if (in.op == vir::Op::Vinsert && in.c == half.which)
            bytes = in.b;
        else
            break;
        bytes = without_casts(f, bytes);
        const vir::Insn &lane = f->insns[bytes];
        if (lane.op != vir::Op::Vextract || vir::type_size(lane.type) != 8 ||
            !is_register(f, lane.a))
            break;
        half = {.vector = lane.a, .which = lane.b};
    }
    return half;
}

/* q reads the low half of its operand */
bool low_half_read(vir::Function *f, uint32_t q, std::string_view name)
{
    const std::string_view shape = first(name, 5);
    const std::string_view operation = past(name, 6);
    const bool extends = operation.starts_with("extend_low_");

    if (!extends && !operation.starts_with("convert_low_") &&
        !operation.starts_with("promote_low_"))
        return false;
    vir::Insn &in = f->insns[q];
    const Half half = low_half(f, in.a);
    if (half.vector == in.a)
        return false;
    if (!half.which) {
        in.a = in.b = half.vector;
        return true;
    }
    if (!extends)
        return false;
    /* "extend_high_" and the same lanes */
    for (const ::wasm::VectorOperator &row : ::wasm::vector_operators)
        if (row.name.starts_with(shape) &&
            past(row.name, 6).starts_with("extend_high_") &&
            past(row.name, 18) == past(operation, 11))
            return become(f, q, shape, past(row.name, 6), half.vector,
                          half.vector);
    return false;
}

/* q is a product of two extensions of the same half */
bool extended_product(vir::Function *f, uint32_t q, std::string_view name)
{
    if (f->insns[q].op == vir::Op::Mul) {
        name = "";
        if (f->insns[q].type == vir::Type::I16x8)
            name = "i16x8.mul";
        else if (f->insns[q].type == vir::Type::I32x4)
            name = "i32x4.mul";
        else if (f->insns[q].type == vir::Type::I64x2)
            name = "i64x2.mul";
    }
    if (!name.ends_with(".mul"))
        return false;
    const uint32_t x = without_casts(f, f->insns[q].a),
                   y = without_casts(f, f->insns[q].b);
    const std::string_view of = operator_name(f, x);
    if (of.empty() || of != operator_name(f, y) ||
        !of.starts_with(first(name, 5)) || !past(of, 6).starts_with("extend_"))
        return false;
    for (const ::wasm::VectorOperator &row : ::wasm::vector_operators)
        if (row.name.starts_with(first(name, 5)) &&
            past(row.name, 6).starts_with("extmul_") &&
            past(row.name, 13) == past(of, 13))
            return become(f, q, first(name, 5), past(row.name, 6),
                          f->insns[x].a, f->insns[y].a);
    return false;
}

bool and_not(vir::Function *f, uint32_t q, std::string_view name)
{
    if (name != "v128.and" &&
        (f->insns[q].op != vir::Op::And || !is_register(f, q)))
        return false;
    const vir::Insn in = f->insns[q];
    const uint32_t x = without_casts(f, in.a), y = without_casts(f, in.b);
    if (operator_name(f, y) == "v128.not")
        return become(f, q, "v128", "andnot", in.a, f->insns[y].a);
    if (operator_name(f, x) == "v128.not")
        return become(f, q, "v128", "andnot", in.b, f->insns[x].a);
    return false;
}

bool masked_count(vir::Function *f, uint32_t q, std::string_view name)
{
    const std::string_view operation = past(name, name.find('.') + 1);
    if (operation != "shl" && operation != "shr_s" && operation != "shr_u")
        return false;
    /* (the shape: i8x16, i16x8, ...) */
    int64_t bits = 0;
    for (const char digit : past(first(name, name.find('x')), 1))
        bits = 10 * bits + (digit - '0');
    /* (it takes the count's low bits alone: neither widening nor narrowing
       changes them) */
    uint32_t count = f->insns[q].b;
    const uint32_t before = count;
    for (uint32_t at = count;;) {
        const vir::Insn &in = f->insns[at];
        int64_t mask = 0;
        if (in.op != vir::Op::Ext && in.op != vir::Op::Trunc &&
            (in.op != vir::Op::And ||
             !vir::alias::integer_constant(f, in.b, &mask) ||
             (mask & (bits - 1)) != bits - 1))
            break;
        at = in.a;
        if (f->insns[at].type == vir::Type::I32)
            count = at;
    }
    f->insns[q].b = count;
    return count != before;
}

/* f32x4.demote_f64x2_zero is zero above what it makes */
bool demoted_with_zeros(vir::Function *f, uint32_t q)
{
    vir::Insn &in = f->insns[q];
    if (in.op != vir::Op::Vshuffle ||
        operator_name(f, in.a) != "f32x4.demote_f64x2_zero" ||
        operator_name(f, in.b) != "f32x4.demote_f64x2_zero")
        return false;
    Half low, high;
    const uint32_t zeros = without_casts(f, f->insns[in.b].a);
    int64_t value = 1;
    if (!shuffled_half(f, q, 0, &low) || !shuffled_half(f, q, 8, &high) ||
        low.vector != in.a || low.which || high.vector != in.b ||
        f->insns[zeros].op != vir::Op::Vsplat ||
        !vir::alias::integer_constant(f, f->insns[zeros].a, &value) || value)
        return false;
    in = {.op = vir::Op::Bitcast, .type = in.type, .a = in.a};
    return true;
}

/* v is `byte` shifted left by `count` bits */
bool shifted_byte(const vir::Function *f, uint32_t v, uint32_t byte,
                  int64_t count)
{
    const vir::Insn &in = f->insns[v];
    int64_t by = 0;
    return in.op == vir::Op::Shl && in.a == byte &&
           vir::alias::integer_constant(f, in.b, &by) && by == count;
}

/* ((b | b << 8) | b << 16) | b << 24, b a byte, in each i32 lane */
bool byte_everywhere(vir::Function *f, uint32_t q)
{
    vir::Insn &in = f->insns[q];
    if (in.op != vir::Op::Vsplat || in.type != vir::Type::I32x4)
        return false;
    uint32_t v = in.a;
    std::array<uint32_t, 3> shifts{};
    for (uint32_t k = 3; k--;) {
        if (f->insns[v].op != vir::Op::Or)
            return false;
        shifts[k] = f->insns[v].b;
        v = f->insns[v].a;
    }
    const vir::Insn &byte = f->insns[v];
    uint32_t whole = v;
    int64_t mask = 0;
    if (byte.op == vir::Op::And) {
        if (!vir::alias::integer_constant(f, byte.b, &mask) || mask != 0xff)
            return false;
        whole = byte.a;
    } else if (byte.op != vir::Op::Load ||
               VIR_INSN_FLAG_WIDTH_LOG2(byte.flags) ||
               (byte.flags & vir::VirInsnFlagMs)) {
        return false;
    }
    for (uint32_t k = 0; k < 3; k++)
        if (!shifted_byte(f, shifts[k], v, 8 * (int64_t{k} + 1)))
            return false;
    return become(f, q, "i8x16", "splat", whole, whole);
}

/* a test compared with 0: the test */
uint32_t tested_twice(const vir::Function *f, uint32_t q)
{
    const vir::Insn &in = f->insns[q];
    int64_t zero = 1;
    if (in.op != vir::Op::Icmp ||
        static_cast<vir::IntCondition>(in.flags) != vir::IntCondition::Ne ||
        !vir::alias::integer_constant(f, in.b, &zero) || zero)
        return 0;
    const std::string_view name = operator_name(f, in.a);
    if (!name.ends_with(".any_true") && !name.ends_with(".all_true"))
        return 0;
    return in.a;
}

/* an insert of the constant that the lane holds: the vector */
uint32_t inserted_twice(const vir::Function *f, uint32_t q)
{
    const vir::Insn &in = f->insns[q];
    if (in.op != vir::Op::Vinsert || in.b >= f->constant_count)
        return 0;
    uint32_t v = in.a;
    while (f->insns[v].op == vir::Op::Vinsert && f->insns[v].c != in.c)
        v = f->insns[v].a;
    const vir::Insn &from = f->insns[v];
    if (from.type != in.type ||
        (from.op == vir::Op::Vinsert && from.b != in.b) ||
        (from.op == vir::Op::Vsplat && from.a != in.b) ||
        (from.op != vir::Op::Vinsert && from.op != vir::Op::Vsplat))
        return 0;
    return in.a;
}

/* the value that q's readers read instead; 0: q */
uint32_t same_value(const vir::Function *f, uint32_t q)
{
    if (const uint32_t v = tested_twice(f, q))
        return v;
    return inserted_twice(f, q);
}

} // namespace

/* the pass (pass-table.cpp's wasm-operators row); whether it changed f */
VPRIV bool wasm_vir_operators_combine(vir::Function *f, uint64_t *changes)
{
    uint64_t changed = 0;
    bool replaces = false;

    for (uint32_t q = f->constant_count; q < f->insn_count; q++) {
        if (f->insns[q].op != vir::Op::Wasm) {
            changed += static_cast<uint64_t>(
                demoted_with_zeros(f, q) || and_not(f, q, {}) ||
                extended_product(f, q, {}) || byte_everywhere(f, q));
            replaces = replaces || same_value(f, q);
            continue;
        }
        const std::string_view name = operator_name(f, q);
        changed += static_cast<uint64_t>(
            low_half_read(f, q, name) || extended_product(f, q, name) ||
            and_not(f, q, name) || masked_count(f, q, name));
    }
    if (replaces) {
        vir::Editor ed(f);
        const uint32_t end = f->insn_count;
        for (uint32_t q = f->constant_count; q < end; q++)
            if (const uint32_t v = same_value(f, q)) {
                ed.replace(q, v);
                changed++;
            }
        if (!ed.finish())
            return true;
    }
    if (!changed)
        return false;
    *changes += changed;
    vir::dead_values_remove(f);
    return true;
}
} // namespace codegen
