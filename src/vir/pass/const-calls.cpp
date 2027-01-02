/*
 * const-calls (-O1 and up): a call whose result depends on nothing but its arguments is made once.
 *
 *     v2:f64 = call @floor(v1)                 v2:f64 = call @floor(v1) const
 *     ...                               =>     ...
 *     v5:f64 = call @floor(v1)                 (v2)
 *     v6:f64 = call @floor(-1.5)               (-2.0)
 *
 * Such are the functions that the program declares __attribute__((const)), and floor, ceil and
 * trunc of the C library, which set no errno (C11 7.12.9, F.10.6); those get the call's `const`
 * flag here, for hoist-loop-values.  One with a constant argument is the constant.  A call
 * is another's result where the other's block dominates its own; one that nothing reads goes.
 *
 *     v3:f64 = call @pow(v1, 2.0)              v3:f64 = fmul v1, v1
 *
 * pow and powf are no such functions, for errno, but with the exponent 2, 1 or 0, or of 1, they are
 * a product, their argument or 1 (C11 F.10.4.4: also of a NaN).  The product only where errno is not
 * looked at (-fno-math-errno): the function sets it when the square overflows.
 *
 *     v3:f64 = call @__powidf2(v1, 5)          v2 = fmul v1, v1;  v4 = fmul v2, v2;  v3 = fmul v1, v4
 *
 * __builtin_powi with a constant exponent is the products that the function makes, in its order, so
 * the same number (LLVM's ExpandPowI); there is no errno.  Not at -Oz.
 *
 * Not in a function that reads the floating-point environment: a rounded number raises `inexact`
 * in some libraries.  As LLVM's EarlyCSE and constant folding of llvm.floor.
 */
#include <array>
#include <bit>
#include <string.h>

#include "library-calls.h"
#include "../vir-internal.h"
#include "common/hash-table.h"
#include "common/hash.h"
#include "common/scoped-cleanup.h"
#include "../float-constants.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr auto rounding_functions = std::to_array<vir::RoundingFunction>(
    {{.name = "floor",
      .function = vir::LibraryFunction::Floor,
      .mode = vir::RoundingMode::Down,
      .type = vir::Type::F64},
     {.name = "floorf",
      .function = vir::LibraryFunction::Floorf,
      .mode = vir::RoundingMode::Down,
      .type = vir::Type::F32},
     {.name = "ceil",
      .function = vir::LibraryFunction::Ceil,
      .mode = vir::RoundingMode::Up,
      .type = vir::Type::F64},
     {.name = "ceilf",
      .function = vir::LibraryFunction::Ceilf,
      .mode = vir::RoundingMode::Up,
      .type = vir::Type::F32},
     {.name = "trunc",
      .function = vir::LibraryFunction::Trunc,
      .mode = vir::RoundingMode::Zero,
      .type = vir::Type::F64},
     {.name = "truncf",
      .function = vir::LibraryFunction::Truncf,
      .mode = vir::RoundingMode::Zero,
      .type = vir::Type::F32},
     {.name = "round",
      .function = vir::LibraryFunction::Round,
      .mode = vir::RoundingMode::Away,
      .type = vir::Type::F64},
     {.name = "roundf",
      .function = vir::LibraryFunction::Roundf,
      .mode = vir::RoundingMode::Away,
      .type = vir::Type::F32},
     {.name = "roundeven",
      .function = vir::LibraryFunction::Roundeven,
      .mode = vir::RoundingMode::Even,
      .type = vir::Type::F64},
     {.name = "roundevenf",
      .function = vir::LibraryFunction::Roundevenf,
      .mode = vir::RoundingMode::Even,
      .type = vir::Type::F32},
     {.name = "rint",
      .function = vir::LibraryFunction::Rint,
      .mode = vir::RoundingMode::Current,
      .type = vir::Type::F64},
     {.name = "rintf",
      .function = vir::LibraryFunction::Rintf,
      .mode = vir::RoundingMode::Current,
      .type = vir::Type::F32},
     {.name = "nearbyint",
      .function = vir::LibraryFunction::Nearbyint,
      .mode = vir::RoundingMode::Quiet,
      .type = vir::Type::F64},
     {.name = "nearbyintf",
      .function = vir::LibraryFunction::Nearbyintf,
      .mode = vir::RoundingMode::Quiet,
      .type = vir::Type::F32}});

struct Calls {
    vir::Function *f = nullptr;
    const vir::PassContext *ctx = nullptr;
    const uint8_t *uses = nullptr;
    uint32_t *same = nullptr;   /* per value: the one that it is */
    uint32_t *holder = nullptr; /* per call kept: its block */
    common::Owned<common::HashIndex>
        kept; /* the calls kept, by callee and arguments */

    uint64_t callee(const vir::Insn &call) const;
    bool is_const(uint32_t q) const;
    bool is_equal(const vir::Insn &x, const vir::Insn &y) const;
    bool constant_make(uint32_t q) const;
    bool is_power(uint32_t q) const;
    bool power_simplify(uint32_t q);
    bool call_simplify(uint32_t q, uint32_t b);
};

bool Calls::is_const(uint32_t q) const
{
    const vir::Insn &in = f->insns[q];

    if (in.op != vir::Op::Call || in.type == vir::Type::Void ||
        in.type == vir::Type::Multi ||
        (in.flags &
         (vir::VirInsnFlagCallMusttail | vir::VirInsnFlagCallNoreturn)))
        return false;
    return is_const_of_operands(f, in) || vir::rounding_call(f, ctx, in);
}

/* a number for what is called: the symbol, whose address may be made more than once, or the value */
uint64_t Calls::callee(const vir::Insn &call) const
{
    const vir::Insn &in = f->insns[call.a];

    if (in.op == vir::Op::Symaddr && !in.b && !in.c)
        return UINT64_C(1) << 32 | in.a;
    return same[call.a];
}

bool Calls::is_equal(const vir::Insn &x, const vir::Insn &y) const
{
    const uint32_t count = f->extra[x.c];

    if (callee(x) != callee(y) || x.type != y.type || f->extra[y.c] != count)
        return false;
    for (uint32_t i = 1; i <= count; i++)
        if (same[f->extra[x.c + i]] != same[f->extra[y.c + i]])
            return false;
    return true;
}

/* makes the call its result, if that is known */
bool Calls::constant_make(uint32_t q) const
{
    vir::Insn &in = f->insns[q];
    const vir::RoundingFunction *r = vir::rounding_call(f, ctx, in);
    double x = 0;

    if (!r || !vir::float_constant(f, same[f->extra[in.c + 1]], &x) || x != x)
        return false;
    x = vir::number_round(x, r->mode);
    auto bits = std::bit_cast<uint64_t>(x);
    if (in.type == vir::Type::F32)
        bits = std::bit_cast<uint32_t>(static_cast<float>(x));
    /* (canon puts it with the constants) */
    in = {.op = vir::Op::Fconst,
          .type = in.type,
          .b = static_cast<uint32_t>(bits),
          .c = static_cast<uint32_t>(bits >> 32)};
    return true;
}

/* q calls pow or powf */
bool Calls::is_power(uint32_t q) const
{
    const vir::Insn &in = f->insns[q];
    const vir::LibraryFunction function = library_function_called(f, ctx, in);
    vir::Type type = vir::Type::F64;

    if (function == vir::LibraryFunction::Powf)
        type = vir::Type::F32;
    else if (function != vir::LibraryFunction::Pow)
        return false;
    return in.type == type && f->extra[in.c] == 2 &&
           f->insns[f->extra[in.c + 1]].type == type &&
           f->insns[f->extra[in.c + 2]].type == type;
}

/* a power that needs no call: made in place; whether it was */
bool Calls::power_simplify(uint32_t q)
{
    vir::Insn &in = f->insns[q];
    const uint32_t x = same[f->extra[in.c + 1]], y = same[f->extra[in.c + 2]];
    double base = 0, exponent = 0;
    const bool is_of_one = vir::float_constant(f, x, &base) && base == 1;

    if (!is_of_one && !vir::float_constant(f, y, &exponent))
        return false;
    if (is_of_one || exponent == 0) {
        auto bits = std::bit_cast<uint64_t>(1.0);
        if (in.type == vir::Type::F32)
            bits = std::bit_cast<uint32_t>(1.0f);
        in = {.op = vir::Op::Fconst,
              .type = in.type,
              .b = static_cast<uint32_t>(bits),
              .c = static_cast<uint32_t>(bits >> 32)};
        return true;
    }
    if (exponent == 1) {
        same[q] = x;
        in = {.op = vir::Op::Nop, .type = vir::Type::Void};
        return true;
    }
    if (exponent != 2 || !ctx->no_math_errno)
        return false;
    in = {.op = vir::Op::Fmul, .type = in.type, .a = x, .b = x};
    return true;
}

/* q calls __powidf2 or __powisf2 with a constant exponent */
bool is_integer_power(const vir::Function *f, const vir::PassContext *ctx,
                      uint32_t q, int32_t *exponent)
{
    const vir::Insn &in = f->insns[q];
    const vir::LibraryFunction function = library_function_called(f, ctx, in);

    if ((function != vir::LibraryFunction::Powi &&
         function != vir::LibraryFunction::Powif) ||
        f->extra[in.c] != 2 || f->insns[f->extra[in.c + 1]].type != in.type ||
        (in.type != vir::Type::F64 && in.type != vir::Type::F32))
        return false;
    const vir::Insn &n = f->insns[f->extra[in.c + 2]];
    *exponent = static_cast<int32_t>(n.b);
    return n.op == vir::Op::Iconst;
}

/* x to the power `exponent` at the end of ed's open block, at q's source location */
uint32_t integer_power_make(vir::Editor &ed, uint32_t q, uint32_t x,
                            int32_t exponent)
{
    const vir::Type type = ed.f->insns[q].type;
    auto made = [&](vir::Op op, uint32_t a, uint32_t b) {
        return ed.insert(vir::Insn{.op = op, .type = type, .a = a, .b = b}, q);
    };
    auto one = [&] {
        auto bits = std::bit_cast<uint64_t>(1.0);
        if (type == vir::Type::F32)
            bits = std::bit_cast<uint32_t>(1.0f);
        return ed.insert(vir::Insn{.op = vir::Op::Fconst,
                                   .type = type,
                                   .b = static_cast<uint32_t>(bits),
                                   .c = static_cast<uint32_t>(bits >> 32)},
                         q);
    };
    uint32_t left = static_cast<uint32_t>(exponent), product = 0;

    if (exponent < 0)
        left = 0 - left;
    for (; left; left >>= 1) {
        if (left & 1) {
            if (product)
                product = made(vir::Op::Fmul, product, x);
            else
                product = x;
        }
        if (left > 1)
            x = made(vir::Op::Fmul, x, x);
    }
    if (!product)
        return one();
    if (exponent < 0)
        return made(vir::Op::Fdiv, one(), product);
    return product;
}

/* the powers of a constant int, without their calls; how many there were */
uint32_t integer_powers_expand(vir::Function *f, const vir::PassContext *ctx)
{
    uint32_t count = 0;
    int32_t exponent = 0;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block block = f->blocks[b];
        const uint32_t end = block.first + block.insn_count;
        const uint32_t before = count;

        for (uint32_t v = block.first; v < end; v++)
            if (is_integer_power(f, ctx, v, &exponent))
                count++;
        if (count == before)
            continue;
        ed.block_restart(b);
        for (uint32_t v = block.first; v < end; v++) {
            if (is_integer_power(f, ctx, v, &exponent))
                ed.replace(v, integer_power_make(ed, v,
                                                 f->extra[f->insns[v].c + 1],
                                                 exponent));
            else
                ed.copy(v);
        }
    }
    if (count)
        ed.finish();
    return count;
}

/* the call q of block b: nothing, a constant, an earlier one or itself, marked; whether that is a
   change */
bool Calls::call_simplify(uint32_t q, uint32_t b)
{
    vir::Insn &in = f->insns[q];

    if (!uses[q]) {
        in = {.op = vir::Op::Nop, .type = vir::Type::Void};
        return true;
    }
    if (constant_make(q))
        return true;
    uint64_t hash = callee(in);
    for (uint32_t i = 1; i <= f->extra[in.c]; i++)
        hash = common::hash_combine(hash, same[f->extra[in.c + i]]);
    const uint32_t made =
        kept.find(static_cast<uint32_t>(hash), [&](uint32_t x) {
            return is_equal(f->insns[x], in) &&
                   vir::block_dominates(f, holder[x], b);
        });
    if (made != common::no_index) {
        same[q] = made;
        in = {.op = vir::Op::Nop, .type = vir::Type::Void};
        return true;
    }
    holder[q] = b;
    kept.insert(static_cast<uint32_t>(hash), q);
    if (in.flags & vir::VirInsnFlagCallConst)
        return false;
    in.flags |= vir::VirInsnFlagCallConst;
    return true;
}

} // namespace

double number_round(double x, vir::RoundingMode mode)
{
    constexpr uint32_t FRACTION = 52, BIAS = 1023;
    const auto bits = std::bit_cast<uint64_t>(x);
    const uint64_t sign = bits & (UINT64_C(1) << 63);
    const uint32_t exponent = static_cast<uint32_t>(bits >> FRACTION) & 0x7ff;

    if (exponent >= BIAS + FRACTION)
        return x; /* (an integer already, or no number) */
    auto toward_zero = std::bit_cast<double>(sign);
    if (exponent >= BIAS)
        toward_zero = std::bit_cast<double>(
            bits & ~((UINT64_C(1) << (FRACTION - (exponent - BIAS))) - 1));
    if (toward_zero == x)
        return toward_zero;
    /* (exact, as is the half of an odd number) */
    double left = x - toward_zero, half = toward_zero / 2;
    if (sign)
        left = -left;
    bool further = false;
    switch (mode) {
    case vir::RoundingMode::Zero:
        break;
    case vir::RoundingMode::Up:
        further = !sign;
        break;
    case vir::RoundingMode::Down:
        further = sign != 0;
        break;
    case vir::RoundingMode::Away:
        further = left >= 0.5;
        break;
    default:
        further =
            left > 0.5 || (left == 0.5 &&
                           number_round(half, vir::RoundingMode::Zero) != half);
        break;
    }
    if (!further)
        return toward_zero;
    if (sign)
        return toward_zero - 1;
    return toward_zero + 1;
}

const vir::RoundingFunction *rounding_function_find(const char *name,
                                                    size_t length)
{
    /* (a VIR dump tells two symbols of one name apart by .N) */
    if (const void *dot = memchr(name, '.', length))
        length = static_cast<size_t>(static_cast<const char *>(dot) - name);
    for (const vir::RoundingFunction &r : rounding_functions)
        if (strlen(r.name) == length && !memcmp(r.name, name, length))
            return &r;
    return nullptr;
}

const vir::RoundingFunction *rounding_call(const vir::Function *f,
                                           const vir::PassContext *ctx,
                                           const vir::Insn &call)
{
    const vir::Insn &callee = f->insns[call.a];
    const vir::RoundingFunction *made = nullptr;

    if (callee.op != vir::Op::Symaddr || callee.b || callee.c)
        return nullptr;
    if (ctx->unit) {
        const char *name = ctx->unit->symbols[callee.a].name;
        made = vir::rounding_function_find(name, strlen(name));
    } else if (ctx->simplify_host) {
        const vir::LibraryFunction function =
            ctx->simplify_host->library_function(ctx->simplify_host->host,
                                                 &callee);
        for (const vir::RoundingFunction &r : rounding_functions)
            if (r.function == function)
                made = &r;
    }
    if (!made || call.type != made->type || f->extra[call.c] != 1 ||
        f->insns[f->extra[call.c + 1]].type != made->type)
        return nullptr;
    /* (the mode may be another than a program starts in) */
    if ((f->flags & vir::VirFunctionFlagFenv) &&
        (made->mode == vir::RoundingMode::Current ||
         made->mode == vir::RoundingMode::Quiet))
        return nullptr;
    return made;
}

bool const_calls_run(vir::Function *f, vir::PassContext *ctx)
{
    if (f->flags & vir::VirFunctionFlagFenv)
        return false;
    uint32_t expanded = 0;
    if (!ctx->minimum_size)
        expanded = integer_powers_expand(f, ctx);
    ctx->changes += expanded;
    if (vir::is_failed())
        return true;
    Calls calls = {.f = f, .ctx = ctx, .same = f->scratch};
    uint32_t first = f->constant_count;
    while (first < f->insn_count && !calls.is_const(first) &&
           !calls.is_power(first))
        first++;
    if (first == f->insn_count || !vir::cfg_build(f) ||
        !vir::dominators_build(f))
        return expanded != 0;
    common::AutoFree uses = static_cast<uint8_t *>(calloc(f->insn_count, 1));
    if (!uses)
        return expanded != 0;
    vir::uses_count(f, uses.get());
    calls.uses = uses.get();
    calls.holder = vir::context_get()->auxiliary;
    for (uint32_t v = 0; v < f->insn_count; v++)
        calls.same[v] = v;
    uint32_t changed = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
            if ((calls.is_const(v) && calls.call_simplify(v, b)) ||
                (calls.is_power(v) && calls.power_simplify(v)))
                changed++;
    }
    if (!changed)
        return expanded != 0;
    ctx->changes += changed;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            *o = calls.same[*o];
    }
    for (auto &d : common::vspan(f->debug_values, f->debug_value_count))
        if (d.value)
            d.value = calls.same[d.value];
    vir::canon(f);
    return true;
}

} // namespace vir
