/*
 * vector-scalars (from -O1): a number of 4 or 8 bytes that only goes between memory and vectors
 * is a float: it is loaded into, and stored from, a vector register, not by way of an integer one.
 *
 *     v1:i64 = load.8u p                v1:f64 = load.8 p
 *     v2:i64x2 = vsplat v1       =>     v3:f64x2 = vsplat v1
 *                                       v2:i64x2 = bitcast v3
 *
 *     v2:i64 = vextract v1, 0           v3:f64x2 = bitcast v1
 *     store.8 p, v2              =>     v2:f64 = vextract v3, 0
 *                                       store.8 p, v2
 *
 * What copies of 8 bytes in and out of a vector leave (memcpy; Skia's skvx::float2::Load and
 * store): a move between the register files is an instruction and one to three cycles more.  A
 * number that is only copied from memory to memory stays an integer, and so does one that
 * anything else reads.
 *
 * And a vector of two lanes that are both inserted is made of them alone, whatever it was before:
 *
 *     v3 = vinsert v2, a, 0             v3 = vsplat a
 *     v4 = vinsert v3, b, 1      =>     v4 = vinsert v3, b, 1      (b is a: only the splat)
 *
 * As LLVM's instruction selection, which picks a register file by what reads the value.
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* what reads a value, a set of these */
constexpr uint32_t READER_VECTOR =
                       1, /* a splat, an insert, a bitcast to the float */
    READER_STORE = 2,     /* a store of all of it */
    READER_OTHER = 4;

vir::Type float_of(vir::Type type)
{
    if (type == vir::Type::I64)
        return vir::Type::F64;
    if (type == vir::Type::I32)
        return vir::Type::F32;
    return vir::Type::Void;
}

/* the 16-byte vector of floats of this size */
vir::Type floats_of(vir::Type type)
{
    if (type == vir::Type::F64)
        return vir::Type::F64x2;
    return vir::Type::F32x4;
}

bool is_two_lanes(vir::Type type)
{
    return type == vir::Type::I64x2 || type == vir::Type::F64x2;
}

/* how instruction in reads operand v */
uint32_t reader_of(const vir::Function *f, const vir::Insn &in, uint32_t v)
{
    const vir::Type type = f->insns[v].type;
    const uint32_t size = vir::type_size(type);

    switch (in.op) {
    case vir::Op::Vsplat:
        /* (lanes of 16 bits take the low half of an i32: the integer) */
        if (vir::type_size(in.type) == 16 &&
            vir::type_lane_size(in.type) == size)
            return READER_VECTOR;
        return READER_OTHER;
    case vir::Op::Vinsert:
        if (in.b == v && in.a != v && vir::type_size(in.type) == 16 &&
            vir::type_size(vir::type_element(in.type)) == size)
            return READER_VECTOR;
        return READER_OTHER;
    case vir::Op::Bitcast:
        if (in.type == float_of(type))
            return READER_VECTOR;
        return READER_OTHER;
    case vir::Op::Store:
        if (in.b == v && in.a != v && !(in.flags & vir::VirInsnFlagVol) &&
            1u << VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == size)
            return READER_STORE;
        return READER_OTHER;
    default:
        return READER_OTHER;
    }
}

/* v, read so, is a float */
bool becomes_float(const vir::Function *f, uint32_t v, uint32_t readers)
{
    const vir::Insn &in = f->insns[v];

    if (float_of(in.type) == vir::Type::Void || !readers ||
        (readers & READER_OTHER))
        return false;
    if (in.op == vir::Op::Load)
        return (readers & READER_VECTOR) && !(in.flags & vir::VirInsnFlagVol) &&
               1u << VIR_INSN_FLAG_WIDTH_LOG2(in.flags) ==
                   vir::type_size(in.type);
    return in.op == vir::Op::Vextract &&
           vir::type_size(f->insns[in.a].type) == 16 &&
           vir::type_size(vir::type_element(f->insns[in.a].type)) ==
               vir::type_size(in.type);
}

/* the insert under insert `in` of the other of two lanes, 0: none */
uint32_t other_lane(const vir::Function *f, const vir::Insn &in)
{
    if (in.op != vir::Op::Vinsert || !is_two_lanes(in.type))
        return 0;
    const vir::Insn &under = f->insns[in.a];

    if (under.op != vir::Op::Vinsert || under.type != in.type ||
        under.c == in.c)
        return 0;
    return in.a;
}

struct Rewriter {
    vir::Editor &ed;
    const uint32_t *readers = nullptr;
    uint32_t at = 0;

    uint32_t insn(vir::Op op, vir::Type type, uint32_t a, uint32_t b = 0,
                  uint32_t c = 0) const
    {
        return ed.insert({.op = op, .type = type, .a = a, .b = b, .c = c}, at);
    }
    uint32_t as(uint32_t v, vir::Type type) const
    {
        if (ed.f->insns[v].type == type)
            return v;
        return insn(vir::Op::Bitcast, type, v);
    }
    /* the lanes a and b (in this order) as a vector of the type; its elements are theirs, or the
       float of the same size */
    uint32_t two_lanes(uint32_t a, uint32_t b, vir::Type type) const
    {
        vir::Type made = type;

        if (ed.f->insns[a].type == vir::Type::F64 ||
            ed.f->insns[b].type == vir::Type::F64) {
            made = vir::Type::F64x2;
            a = as(a, vir::Type::F64);
            b = as(b, vir::Type::F64);
        }
        uint32_t v = insn(vir::Op::Vsplat, made, a);
        if (a != b)
            v = insn(vir::Op::Vinsert, made, v, b, 1);
        return as(v, type);
    }
    /* what replaces instruction v, 0: it stays */
    uint32_t value(uint32_t v)
    {
        const vir::Insn in = ed.f->insns[v];

        at = v;
        if (readers[v]) {
            const vir::Type type = float_of(in.type);
            if (in.op == vir::Op::Vextract)
                return insn(vir::Op::Vextract, type,
                            as(ed.resolve(in.a), floats_of(type)), in.b);
            vir::Insn load = in;
            load.type = type;
            load.flags = static_cast<uint16_t>(
                load.flags & ~static_cast<uint32_t>(vir::VirInsnFlagMs));
            load.a = ed.resolve(in.a);
            return ed.insert(load, v);
        }
        if (const uint32_t under = other_lane(ed.f, in)) {
            uint32_t low = ed.resolve(ed.f->insns[under].b);
            uint32_t high = ed.resolve(in.b);
            if (!in.c) {
                const uint32_t swap = low;
                low = high;
                high = swap;
            }
            return two_lanes(low, high, in.type);
        }
        if (in.op == vir::Op::Bitcast && readers[in.a])
            return ed.resolve(in.a);
        if (in.op == vir::Op::Vsplat && readers[in.a]) {
            const uint32_t from = ed.resolve(in.a);
            return as(
                insn(vir::Op::Vsplat, floats_of(ed.f->insns[from].type), from),
                in.type);
        }
        if (in.op == vir::Op::Vinsert && readers[in.b]) {
            const uint32_t from = ed.resolve(in.b);
            const vir::Type made = floats_of(ed.f->insns[from].type);
            return as(insn(vir::Op::Vinsert, made, as(ed.resolve(in.a), made),
                           from, in.c),
                      in.type);
        }
        return 0;
    }
};

} // namespace

bool vector_scalars_run(vir::Function *f, vir::PassContext *ctx)
{
    /* per value what reads it, then whether it becomes a float */
    uint32_t *readers = f->scratch;
    bool any = false;

    for (uint32_t v = 0; v < f->insn_count; v++)
        readers[v] = 0;
    for (const vir::Block &b : common::vspan(f->blocks, f->block_count))
        for (uint32_t i = b.first; i < b.first + b.insn_count; i++) {
            vir::Insn in = f->insns[i];
            vir::OperandIterator it = {};

            any = any || other_lane(f, in);
            vir::operand_iterator_init(&it, f, &in, false);
            for (const uint32_t *p = nullptr;
                 (p = vir::operand_iterator_next(&it));)
                readers[*p] |= reader_of(f, in, *p);
        }
    for (uint32_t v = 0; v < f->insn_count; v++) {
        readers[v] = v >= f->constant_count && becomes_float(f, v, readers[v]);
        any = any || readers[v];
    }
    if (!any)
        return false;
    vir::Editor ed(f);
    Rewriter rewriter = {.ed = ed, .readers = readers};
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block old = f->blocks[b];

        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            const uint32_t v = rewriter.value(i);
            if (v)
                ed.replace(i, v);
            else
                ed.copy(i);
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
