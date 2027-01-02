/*
 * math-calls: calls of the C library's sqrt, fmin, fmax, fabs and abs are computed in place.
 *
 *     v1:f32 = call @sqrtf(v0)           v2:i32 = fcmp.oge v0, 0
 *                                =>      brif v2, b1, b2 likely
 *                                      b1: v3:f32 = fsqrt v0; br b3(v3)
 *                                      b2: v1:f32 = call @sqrtf(v0); br b3(v1)
 *                                      b3(v4:f32):
 *
 *     v2:f32 = call @fmaxf(v0, v1) =>  v3:f32 = select (v1 ogt v0), v1, v0
 *                                      v2:f32 = select (v0 une v0), v1, v3
 *
 * A negative argument of sqrt sets errno (C11 7.12.7.5), so the call stays for it (and a NaN), on a cold path;
 * with -fno-math-errno there is only the instruction, and at -O0 only the call, as clang.  A NaN
 * argument of fmin and fmax gives the other one (C11 F.10.9.2).  Where the target has an instruction for that
 * (number_extremes), it is `fmin v0, v1 number`.
 *
 *     v1:i64 = call @labs(v0)      =>  v2:i64 = sub 0, v0;  v3:i32 = icmp.slt v0, 0
 *                                      v1:i64 = select v3, v2, v0
 *
 * Where the target rounds floats by an instruction, floor, ceil, trunc, round, roundeven, rint and nearbyint are
 * `fround` in their mode.
 *
 * (The C front end makes that itself; the C++ one leaves __builtin_abs and std::abs calls.)
 *
 * The callee is the library's by the compiler's answer (SimplifyHost: a sqrt not defined here, not
 * -fno-builtin), in virtest by its name.  An invoke is left alone: these throw nothing, and a call
 * that the front end does not know that of is not the library's.
 */
#include <array>
#include <string.h>
#include <utility>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

namespace vir
{

namespace
{

using Operation = vir::MathFunction::Operation;

constexpr auto math_functions =
    std::to_array<vir::MathFunction>({{.name = "sqrt",
                                       .function = vir::LibraryFunction::Sqrt,
                                       .operation = Operation::SquareRoot,
                                       .type = vir::Type::F64,
                                       .arguments = 1},
                                      {.name = "sqrtf",
                                       .function = vir::LibraryFunction::Sqrtf,
                                       .operation = Operation::SquareRoot,
                                       .type = vir::Type::F32,
                                       .arguments = 1},
                                      {.name = "fmin",
                                       .function = vir::LibraryFunction::Fmin,
                                       .operation = Operation::Minimum,
                                       .type = vir::Type::F64,
                                       .arguments = 2},
                                      {.name = "fminf",
                                       .function = vir::LibraryFunction::Fminf,
                                       .operation = Operation::Minimum,
                                       .type = vir::Type::F32,
                                       .arguments = 2},
                                      {.name = "fmax",
                                       .function = vir::LibraryFunction::Fmax,
                                       .operation = Operation::Maximum,
                                       .type = vir::Type::F64,
                                       .arguments = 2},
                                      {.name = "fmaxf",
                                       .function = vir::LibraryFunction::Fmaxf,
                                       .operation = Operation::Maximum,
                                       .type = vir::Type::F32,
                                       .arguments = 2},
                                      {.name = "fabs",
                                       .function = vir::LibraryFunction::Fabs,
                                       .operation = Operation::Magnitude,
                                       .type = vir::Type::F64,
                                       .arguments = 1},
                                      {.name = "fabsf",
                                       .function = vir::LibraryFunction::Fabsf,
                                       .operation = Operation::Magnitude,
                                       .type = vir::Type::F32,
                                       .arguments = 1},
                                      {.name = "abs",
                                       .function = vir::LibraryFunction::Abs,
                                       .operation = Operation::MagnitudeOfInt,
                                       .type = vir::Type::I64,
                                       .arguments = 1},
                                      {.name = "labs",
                                       .function = vir::LibraryFunction::Labs,
                                       .operation = Operation::MagnitudeOfLong,
                                       .type = vir::Type::I64,
                                       .arguments = 1},
                                      {.name = "llabs",
                                       .function = vir::LibraryFunction::Llabs,
                                       .operation = Operation::MagnitudeOfLong,
                                       .type = vir::Type::I64,
                                       .arguments = 1}});

/* fcmp's conditions */
constexpr uint16_t UNE = 1, OLT = 2, OGT = 4, OGE = 5;
constexpr uint16_t SLT = 2; /* icmp's */

struct Rewriter {
    vir::Editor *ed = nullptr;
    bool is_sqrt_checked = false; /* errno is set for a negative argument */

    uint32_t insn(vir::Op op, vir::Type type, uint16_t flags, uint32_t a,
                  uint32_t b, uint32_t c, uint32_t at) const
    {
        return ed->insert(
            {.op = op, .type = type, .flags = flags, .a = a, .b = b, .c = c},
            at);
    }
    void jump(uint32_t block, uint32_t value, uint32_t at) const
    {
        insn(vir::Op::Br, vir::Type::Void, 0, block, 0,
             vir::extra_add(ed->f, &value, 1), at);
    }
    void square_root(uint32_t call, uint32_t x) const;
    void integer_magnitude(uint32_t call, uint32_t x, vir::Type type) const;
    void round(uint32_t call, vir::RoundingMode mode) const;
    void rewrite(uint32_t call, Operation operation) const;
};

/* the open block ends in the test; what follows the call goes on in the block of the result */
void Rewriter::square_root(uint32_t call, uint32_t x) const
{
    const vir::Type type = ed->f->insns[call].type;
    if (!is_sqrt_checked) {
        ed->replace(call, insn(vir::Op::Fsqrt, type, 0, x, 0, 0, call));
        return;
    }
    const uint32_t block_count = ed->f->block_count;
    const uint32_t zero = insn(vir::Op::Fconst, type, 0, 0, 0, 0, call);
    const uint32_t has_root =
        insn(vir::Op::Fcmp, vir::Type::I32, OGE, x, zero, 0, call);
    insn(vir::Op::Brif, vir::Type::Void, vir::VirInsnFlagLikely, has_root,
         block_count, block_count + 1, call);
    ed->block_add(0);
    jump(block_count + 2, insn(vir::Op::Fsqrt, type, 0, x, 0, 0, call), call);
    ed->block_add(vir::VirBlockFlagCold);
    jump(block_count + 2, ed->copy(call), call);
    ed->block_add(0);
    ed->replace(call, insn(vir::Op::Bparam, type, 0, 0, 0, 0, call));
}

/* the smallest number wraps, whose magnitude is undefined */
void Rewriter::integer_magnitude(uint32_t call, uint32_t x,
                                 vir::Type type) const
{
    if (type == vir::Type::I32)
        x = insn(vir::Op::Trunc, type, 0, x, 0, 0, call);
    const uint32_t zero = insn(vir::Op::Iconst, type, 0, 0, 0, 0, call);
    const uint32_t negated = insn(vir::Op::Sub, type, 0, zero, x, 0, call);
    const uint32_t is_negative =
        insn(vir::Op::Icmp, vir::Type::I32, SLT, x, zero, 0, call);
    uint32_t result =
        insn(vir::Op::Select, type, 0, is_negative, negated, x, call);
    if (type == vir::Type::I32)
        result = insn(vir::Op::Ext, vir::Type::I64, 2, result, 0, 0, call);
    ed->replace(call, result);
}

void Rewriter::round(uint32_t call, vir::RoundingMode mode) const
{
    const vir::Insn in = ed->f->insns[call];
    const uint32_t x = ed->resolve(ed->f->extra[in.c + 1]);
    ed->replace(call, insn(vir::Op::Fround, in.type, std::to_underlying(mode),
                           x, 0, 0, call));
}

void Rewriter::rewrite(uint32_t call, Operation operation) const
{
    const vir::Insn in = ed->f->insns[call];
    uint32_t x = ed->resolve(ed->f->extra[in.c + 1]);
    if (operation == Operation::SquareRoot) {
        square_root(call, x);
        return;
    }
    if (operation == Operation::Magnitude) {
        ed->replace(call, insn(vir::Op::Fabs, in.type, 0, x, 0, 0, call));
        return;
    }
    if (operation == Operation::MagnitudeOfInt ||
        operation == Operation::MagnitudeOfLong) {
        vir::Type type = vir::Type::I64;
        if (operation == Operation::MagnitudeOfInt)
            type = vir::Type::I32;
        integer_magnitude(call, x, type);
        return;
    }
    uint32_t y = ed->resolve(ed->f->extra[in.c + 2]);
    if (vir::target_traits(ed->f).number_extremes) {
        vir::Op op = vir::Op::Fmin;
        if (operation == Operation::Maximum)
            op = vir::Op::Fmax;
        ed->replace(call,
                    insn(op, in.type, vir::VirInsnFlagNumber, x, y, 0, call));
        return;
    }
    /* (x is what is asked whether it is a NaN: not the one that a loop carries round, or each round
       waits for the answer about the one before.  Which zero is the smaller is left open) */
    if (ed->f->insns[x].op == vir::Op::Bparam &&
        ed->f->insns[y].op != vir::Op::Bparam)
        std::swap(x, y);
    uint16_t better = OLT;
    if (operation == Operation::Maximum)
        better = OGT;
    const uint32_t is_better =
        insn(vir::Op::Fcmp, vir::Type::I32, better, y, x, 0, call);
    const uint32_t pick =
        insn(vir::Op::Select, in.type, 0, is_better, y, x, call);
    const uint32_t is_nan =
        insn(vir::Op::Fcmp, vir::Type::I32, UNE, x, x, 0, call);
    ed->replace(call, insn(vir::Op::Select, in.type, 0, is_nan, y, pick, call));
}

/* the function of the library that call q is, NULL: none of these */
const vir::MathFunction *called(const vir::Function *f,
                                const vir::PassContext *ctx, uint32_t q)
{
    const vir::Insn &in = f->insns[q];
    if (in.op != vir::Op::Call || in.flags & vir::VirInsnFlagCallMusttail)
        return nullptr;
    const vir::Insn &callee = f->insns[in.a];
    if (callee.op != vir::Op::Symaddr || callee.b || callee.c)
        return nullptr;
    const vir::MathFunction *made = nullptr;
    if (ctx->unit) {
        const char *name = ctx->unit->symbols[callee.a].name;
        made = vir::math_function_find(name, strlen(name));
    } else if (ctx->simplify_host) {
        const vir::LibraryFunction function =
            ctx->simplify_host->library_function(ctx->simplify_host->host,
                                                 &callee);
        for (const vir::MathFunction &m : math_functions)
            if (m.function == function)
                made = &m;
    }
    if (!made || !vir::math_call_fits(f, in, *made) ||
        (made->operation == Operation::SquareRoot && ctx->calls_sqrt))
        return nullptr;
    return made;
}

/* ... that call q is and that rounds, NULL: none, or the target has no instruction for it */
const vir::RoundingFunction *
rounding_called(const vir::Function *f, const vir::PassContext *ctx, uint32_t q)
{
    const vir::Insn &in = f->insns[q];
    if (in.op != vir::Op::Call || in.flags & vir::VirInsnFlagCallMusttail ||
        !vir::target_traits(f).rounds_floats)
        return nullptr;
    return vir::rounding_call(f, ctx, in);
}

} // namespace

const vir::MathFunction *math_function_find(const char *name, size_t length)
{
    /* (a VIR dump tells two symbols of one name apart by .N) */
    if (const void *dot = memchr(name, '.', length))
        length = static_cast<size_t>(static_cast<const char *>(dot) - name);
    for (const vir::MathFunction &m : math_functions)
        if (strlen(m.name) == length && !memcmp(m.name, name, length))
            return &m;
    return nullptr;
}

bool math_call_fits(const vir::Function *f, const vir::Insn &call,
                    const vir::MathFunction &m)
{
    if (call.type != m.type || f->extra[call.c] != m.arguments)
        return false;
    for (uint32_t i = 1; i <= m.arguments; i++)
        if (f->insns[f->extra[call.c + i]].type != m.type)
            return false;
    if (m.type != vir::Type::I64)
        return true;
    /* an int's magnitude is an int, a long's of 8 bytes (4 on Windows, where labs stays a call);
       the signature gives a size of at most 4 bytes */
    const bool is_int =
        m.operation == vir::MathFunction::Operation::MagnitudeOfInt;
    const uint32_t result = vir::group_size(f->extra[call.b + 2]),
                   argument = vir::group_size(f->extra[call.b + 4]);
    if (is_int)
        return result == 4 && argument == 4;
    return (!result || result > 4) && (!argument || argument > 4);
}

bool math_calls_run(vir::Function *f, vir::PassContext *ctx)
{
    if (ctx->no_vectors)
        return false;
    uint32_t q = f->constant_count;
    while (q < f->insn_count && !called(f, ctx, q) &&
           !rounding_called(f, ctx, q))
        q++;
    if (q == f->insn_count)
        return false;
    const uint32_t block_count = f->block_count;
    vir::Editor ed(f);
    const Rewriter rewriter = {.ed = &ed,
                               .is_sqrt_checked = !ctx->no_math_errno};
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        uint32_t i = old.first;
        while (i < end && !called(f, ctx, i) && !rounding_called(f, ctx, i))
            i++;
        if (i == end)
            continue;
        ed.block_restart(b);
        for (i = old.first; i < end; i++) {
            const vir::MathFunction *m = called(f, ctx, i);
            if (const vir::RoundingFunction *r = rounding_called(f, ctx, i)) {
                rewriter.round(i, r->mode);
                ctx->changes++;
                continue;
            }
            if (!m) {
                ed.copy(i);
                continue;
            }
            rewriter.rewrite(i, m->operation);
            ctx->changes++;
        }
    }
    return ed.finish();
}

} // namespace vir
