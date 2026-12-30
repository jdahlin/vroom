/* What the A64 encoder's files share: enc.cpp (the mnemonic table, the encoder classes and a64_asm),
 * neon.cpp (the Advanced SIMD classes) and sve.cpp (the SVE forms).  Each file compiles alone, so a function one defines and the other calls is
 * (external). */
#pragma once
#include <stdint.h>
#include "arch/a64/a64.h"

/* functions one file defines and another calls (external: each file compiles alone) */
#ifndef VPRIV
#define VPRIV
#endif

namespace as
{

/* one instruction being encoded: its operands, where the word and the fixup go */
struct Ctx {
    const A64Op *op;
    int n;
    uint32_t *out;
    A64Fix *fix;
    const char **err;
    const char *mn;
};

inline int isreg(const A64Op *o)
{
    return o->kind == A64oReg;
}
inline int isgpr(const A64Op *o)
{
    return o->kind == A64oReg && (o->cls == A64X || o->cls == A64W);
}
inline int isx(const A64Op *o)
{
    return o->kind == A64oReg && o->cls == A64X;
}
/* a constant immediate: no symbol, no modifier */
inline int iscimm(const A64Op *o)
{
    return o->kind == A64oImm && !o->hassym && !o->mod;
}
/* register-number checks: no SP where ZR is meant and vice versa */
inline int gpr_nosp(const A64Op *o)
{
    return isgpr(o) && !o->sp;
}

/* enc.cpp.  fmov #imm: +-(16..31)/16 * 2^(-3..4) as abcdefgh; -1 when v is not one */
int fp_imm8(double v, unsigned *imm8);

/* neon.cpp.  The instruction of an Advanced SIMD form: 0, -1 with *c->err set, or 1 when the operands are of no
   form of that name; `known`: the name has one */
int neon_insn(Ctx *c, size_t n, bool *known);

/* sve.cpp.  Whether the operands or the mnemonic are SVE's, and the instruction: 0, -1 with *c->err
   set, or 1 when it is not an SVE form sve.cpp knows */
int sve_insn(const char *mn, size_t n, const A64Op *op, int nop);
int k_sve(Ctx *c, const char *mn, size_t n);

} // namespace as
