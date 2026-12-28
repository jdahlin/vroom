/*
 * x86-vector-elements: vector-elements' 256- and 512-bit vectors, x86-64's own (I64x4 and I64x8
 * are AVX2's and AVX-512's), on the shared scan (include/vir/vector-elements.h): one value in
 * every element by vsplat or a broadcast, a 256-bit one from 16-, 32- and 64-bit stores by vsplat and
 * pblendd.  A row of x86-64 alone, after vector-elements.
 */
module;

#include <array>
#include <stdint.h>

module codegen;

import :internal;
import :x64_lowering;
import :builder;

extern "C++" {

namespace codegen
{

namespace
{

using vir::vector_elements::as_i32;
using vir::vector_elements::Builder;
using vir::vector_elements::Elements;
using vir::vector_elements::same;

/* X64X86Immediate's bit: the x86 operation takes an immediate,
   in bits 16-23 of its code */
static constexpr uint32_t X86_IMMEDIATE = X64X86Immediate;

/* the x86-64 operation `name`'s code */
uint32_t x86_code(const char *name)
{
    return x64_x86_operator_code(name);
}

/* a 256-bit vector of 16-, 32- and 64-bit stores of different values: each 64 bits to every
 * lane, then blended into its own; 0 when the stores are not those.  (Built in registers: a
 * load of the slot could not be forwarded from the narrower stores.) */
uint32_t blend(const Builder &builder, const Elements *elements, vir::Type ty)
{
    std::array<uint32_t, 4> word;
    uint32_t built = 0, pblendd = x86_code("pblendd");

    if (vir::type_size(ty) != 32 || elements->covered != 0xffffffffu ||
        !pblendd)
        return 0;
    for (uint32_t q = 0; q < 4; q++) {
        uint32_t at = 8 * q, width = elements->width[at];

        if (width == 8) {
            if (builder.type(elements->value[at]) != vir::Type::I64)
                return 0;
            continue;
        }
        if (width != 4 && width != 2)
            return 0;
        for (uint32_t i = 0; i < 8; i += width) {
            vir::Type type = builder.type(elements->value[at + i]);

            /* (what as_i32 takes) */
            if (elements->width[at + i] != width ||
                (type != vir::Type::I32 && type != vir::Type::I64 &&
                 type != vir::Type::F32))
                return 0;
        }
    }
    for (uint32_t q = 0; q < 4; q++) {
        uint32_t at = 8 * q, width = elements->width[at];

        word[q] = elements->value[at];
        if (width == 8)
            continue;
        bool reused = false;

        for (uint32_t before = 0; before < q && !reused; before++) {
            bool equal = elements->width[8 * before] == width;

            for (uint32_t i = 0; i < 8 && equal; i += width)
                equal = same(builder.f, elements->value[8 * before + i],
                             elements->value[at + i]);
            if (equal) {
                word[q] = word[before]; /* (the same values) */
                reused = true;
            }
        }
        if (reused)
            continue;
        uint64_t mask = (1ull << 8 * width) - 1;

        word[q] = 0;
        for (uint32_t i = 0; i < 8; i += width) {
            uint32_t lane =
                builder.insn(vir::Op::Ext, vir::Type::I64,
                             as_i32(builder, elements->value[at + i]), 0, 0);

            /* (a 16-bit lane's value is held in 32 bits: its upper half is not the lane's) */
            if (width == 2)
                lane =
                    builder.insn(vir::Op::And, vir::Type::I64, lane,
                                 builder.constant(vir::Type::I64,
                                                  static_cast<int64_t>(mask)),
                                 0);
            if (i)
                lane = builder.insn(vir::Op::Shl, vir::Type::I64, lane,
                                    builder.constant(vir::Type::I64, 8 * i), 0);
            if (word[q])
                lane =
                    builder.insn(vir::Op::Or, vir::Type::I64, word[q], lane, 0);
            word[q] = lane;
        }
    }
    for (uint32_t q = 0; q < 4; q++) {
        if (q && word[q] == word[0])
            continue; /* (the same word: already in every lane) */
        uint32_t every = builder.insn(vir::Op::Vsplat, ty, word[q], 0, 0);

        if (q)
            every =
                builder.insn(vir::Op::X86, ty, built, every,
                             pblendd | X86_IMMEDIATE | (3u << (2 * q)) << 16);
        built = every;
    }
    return built;
}

/* the 256- or 512-bit vector of one value in every element: that value repeated to 64 bits,
 * then to every lane; 0 when E's stores are not that */
uint32_t wide(const Builder &builder, const Elements *elements, vir::Type ty)
{
    uint32_t width = elements->width[0], bytes = vir::type_size(ty);
    uint64_t all = 0xffffffffu;

    if (bytes == 64)
        all = ~0ull;
    if (elements->covered != all ||
        (width != 1 && width != 2 && width != 4 && width != 8))
        return 0;
    for (uint32_t i = 0; i < bytes; i += width)
        if (elements->width[i] != width ||
            !same(builder.f, elements->value[i], elements->value[0]))
            return 0;
    vir::Type type = builder.type(elements->value[0]);
    uint32_t word = elements->value[0];
    int64_t constant = 0;

    if (type == vir::Type::F32 && width == 4) {
        /* a float in every lane: its bits */
        if (builder.f->insns[word].op == vir::Op::Fconst) {
            word = builder.constant(vir::Type::I32,
                                    static_cast<int64_t>(static_cast<int32_t>(
                                        builder.f->insns[word].b)));
        } else {
            /* (a float not known here is broadcast: nothing is inserted without the host's
               code for that) */
            if (!x86_code("pbroadcastd"))
                return 0;
            word = as_i32(builder, word);
        }
        type = vir::Type::I32;
    }
    if (type != vir::Type::I32 && type != vir::Type::I64)
        return 0;
    /* a value of 1, 2 or 4 bytes not known here: broadcast it as it is */
    if (width < 8 &&
        !vir::alias::integer_constant(builder.f, word, &constant)) {
        const char *broadcast = "pbroadcastd";

        if (width == 2)
            broadcast = "pbroadcastw";
        else if (width == 1)
            broadcast = "pbroadcastb";
        uint32_t code = x86_code(broadcast);

        if (!code)
            return 0;
        uint32_t narrow = as_i32(builder, word);

        return builder.insn(vir::Op::X86, ty, narrow, narrow, code);
    }
    if (width < 8) {
        uint64_t mask = (1ull << 8 * width) - 1, pattern = 1;

        for (uint32_t i = width; i < 8; i += width)
            pattern |= 1ull << 8 * i;
        if (type == vir::Type::I32)
            word = builder.insn(vir::Op::Ext, vir::Type::I64, word, 0, 0);
        word = builder.insn(
            vir::Op::And, vir::Type::I64, word,
            builder.constant(vir::Type::I64, static_cast<int64_t>(mask)), 0);
        word = builder.insn(
            vir::Op::Mul, vir::Type::I64, word,
            builder.constant(vir::Type::I64, static_cast<int64_t>(pattern)), 0);
    } else if (type != vir::Type::I64) {
        return 0;
    }
    return builder.insn(vir::Op::Vsplat, ty, word, 0, 0);
}

uint32_t wide_vector(const Builder &builder, const Elements *elements,
                     vir::Type ty)
{
    uint32_t one = wide(builder, elements, ty);

    if (one)
        return one;
    return blend(builder, elements, ty);
}

} // namespace

/* the x86-vector-elements row: the loads replaced */
uint32_t x64_vir_vector_elements_build(vir::Function *f)
{
    return vir::vector_elements::blocks_build(
        f, vir::vector_elements::Target{
               .build = wide_vector, .min_bytes = 17, .max_bytes = 64});
}
} // namespace codegen

} // extern "C++"
