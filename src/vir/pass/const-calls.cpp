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
#include "vir/pass.h"

namespace vir
{

namespace
{

using Direction = vir::RoundingFunction::Direction;

constexpr auto rounding_functions = std::to_array<vir::RoundingFunction>(
    {{.name = "floor",
      .function = vir::LibraryFunction::Floor,
      .direction = Direction::Down,
      .type = vir::Type::F64},
     {.name = "floorf",
      .function = vir::LibraryFunction::Floorf,
      .direction = Direction::Down,
      .type = vir::Type::F32},
     {.name = "ceil",
      .function = vir::LibraryFunction::Ceil,
      .direction = Direction::Up,
      .type = vir::Type::F64},
     {.name = "ceilf",
      .function = vir::LibraryFunction::Ceilf,
      .direction = Direction::Up,
      .type = vir::Type::F32},
     {.name = "trunc",
      .function = vir::LibraryFunction::Trunc,
      .direction = Direction::Zero,
      .type = vir::Type::F64},
     {.name = "truncf",
      .function = vir::LibraryFunction::Truncf,
      .direction = Direction::Zero,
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
    x = vir::number_round(x, r->direction);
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

double number_round(double x, vir::RoundingFunction::Direction direction)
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
    if (toward_zero == x || direction == Direction::Zero ||
        (direction == Direction::Down) != (sign != 0))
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
    return made;
}

bool const_calls_run(vir::Function *f, vir::PassContext *ctx)
{
    if (f->flags & vir::VirFunctionFlagFenv)
        return false;
    Calls calls = {.f = f, .ctx = ctx, .same = f->scratch};
    uint32_t first = f->constant_count;
    while (first < f->insn_count && !calls.is_const(first))
        first++;
    if (first == f->insn_count || !vir::cfg_build(f) ||
        !vir::dominators_build(f))
        return false;
    common::AutoFree uses = static_cast<uint8_t *>(calloc(f->insn_count, 1));
    if (!uses)
        return false;
    vir::uses_count(f, uses.get());
    calls.uses = uses.get();
    calls.holder = vir::context_get()->auxiliary;
    for (uint32_t v = 0; v < f->insn_count; v++)
        calls.same[v] = v;
    uint32_t changed = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
            if (calls.is_const(v) && calls.call_simplify(v, b))
                changed++;
    }
    if (!changed)
        return false;
    ctx->changes += changed;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[v], false);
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
