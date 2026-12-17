/*
 * vector-elements' scan (vir/pass/vector-elements.cpp), shared with a target's own pass that
 * builds the vectors only it has (arch/x64/vir/vector-elements.cpp: 256 and 512 bits): the
 * element stores of one slot in a block, and each vector load of the slot whose bytes they all
 * wrote, rebuilt from them before the load.
 */
#ifndef VCC_VIR_VECTOR_ELEMENTS_H
#define VCC_VIR_VECTOR_ELEMENTS_H

#include <array>
#include "vir/edit.h"
#include "vir/vir.h"

namespace vir::vector_elements
{

struct Elements {
    uint32_t slot;                  /* + 1; 0: none */
    std::array<uint32_t, 64> value; /* at each byte where a store begins */
    std::array<uint8_t, 64> width;  /* ... its bytes; 0: none begins here */
    uint64_t covered;               /* a bit per byte stored */
};

/* where new instructions go: before instruction `at` of the open block */
struct Builder {
    vir::Function *f{};
    vir::Editor *ed{};
    uint32_t at{};

    uint32_t insn(vir::Op op, vir::Type ty, uint32_t a, uint32_t b,
                  uint32_t c) const
    {
        uint16_t flags = 0;

        if (op == vir::Op::Ext) /* (from 32 bits, zero-extended) */
            flags = 2;
        return ed->insert(
            vir::Insn{
                .op = op, .type = ty, .flags = flags, .a = a, .b = b, .c = c},
            at);
    }

    /* (an i32's high word is 0, rule S2: a negative value's sign bits stay out of it) */
    uint32_t constant(vir::Type ty, int64_t value) const
    {
        auto bits = static_cast<uint64_t>(value);
        uint32_t high = 0;

        if (ty == vir::Type::I64)
            high = static_cast<uint32_t>(bits >> 32);
        return insn(vir::Op::Iconst, ty, 0, static_cast<uint32_t>(bits), high);
    }

    vir::Type type(uint32_t v) const
    {
        return f->insns[v].type;
    }
};

/* v as an i32: a float's bits, a wider integer's low half */
uint32_t as_i32(const Builder &builder, uint32_t v);
/* whether two values are the same one: the same instruction, or a pure conversion or constant
   made twice from the same operands */
bool same(const vir::Function *f, uint32_t x, uint32_t y);

/* what one pass builds: vectors of min_bytes to max_bytes from E's stores; 0 when it cannot */
struct Target {
    uint32_t (*build)(const Builder &w, const Elements *elements, vir::Type ty);
    uint32_t min_bytes, max_bytes;
};

/* every block of f scanned, those with a load target builds rebuilt; the loads replaced */
uint32_t blocks_build(vir::Function *f, const Target &target);

} // namespace vir::vector_elements
#endif
