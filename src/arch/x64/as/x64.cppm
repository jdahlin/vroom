/*
 * The x86-64 assembler's shared part: operands, the encoding form and the
 * encoder (asm.c), used by the instruction families, one file each (sys.c,
 * gpr.c, x87.c, sse.c, avx.c).  A family's function returns X64_NEXT for an
 * instruction that is not its own; x64_as_instruction_assemble tries them in order.
 */
module;

#include <stdbool.h>
#include <string.h>
#include <string_view>
#include "as/as.h"

module as:x64;

import :internal;

extern "C++" {
#include "operand.h"

namespace as
{

/*
 * prefixes, REX, the opcode bytes, ModRM (+ SIB, displacement) for reg field
 * `reg` (a register number or /digit) and the r/m operand rm, then an
 * immediate of isz bytes.  w: REX.W; opsz16: 0x66.  gotx: 2 for mov-like
 * instructions whose GOTPCREL relaxes (REX_)GOTPCRELX, 1 for others that do.
 */
struct XForm {
    int w, opsz16, rep; /* rep: a mandatory F2/F3 prefix */
    const uint8_t *op;
    int nop;
    int reg;           /* ModRM.reg (0..15) */
    const as::XOp *rm; /* register or memory */
    int segment;       /* without rm: the segment override */
    int rex8;          /* an 8-bit register operand that needs REX (spl ...) */
    int64_t imm;
    int isz;
    as::Value immv;
    int immsym, immsgn, immmod;
    int gotx;
    int oreg; /* a register in the last opcode byte, + 1 (0: none) */
    int needs_sib; /* memory: a SIB byte also without an index (AMX) */
    int tuple, mask, zero; /* EVEX disp8 scale (0 for legacy/VEX), writemask */
    int broadcast;         /* EVEX.b: the memory operand is one element */
    int evex_length;       /* EVEX L'L: 0 128-bit, 1 256-bit, 2 512-bit */
    int vex, vvvv,
        vl; /* VEX: the second source (0..15), 256-bit; the map from op (0f, 0f 38, 0f 3a) */
};

enum { X64Next = -2 }; /* a family's answer: not one of mine */
/* mnemonic mn is `name`.  A family compares one with each of its rows: the first two letters, which
   the 'v' of the VEX forms makes of use, tell nearly all apart */
inline bool mnemonic_is(const char *mn, const char *name)
{
    return mn[0] == name[0] && (!mn[0] || mn[1] == name[1]) &&
           !strcmp(mn, name);
}

int fits8(int64_t v);
int fits32(int64_t v);
int isconst(as::Context *a, as::Value *v, int64_t *c);
int x64_rtype(int mod, int pcrel, int size, int sgn, int rexw, int gotx);
int x64_emit(as::Context *a, as::XForm *f);
inline int x64_emit_form(as::Context *a, as::XForm form)
{
    return as::x64_emit(a, &form);
}
int x64_raw(as::Context *a, const uint8_t *b, int n);
int x64_cc(const char *s);
int sfxsize(char c);
int opsize(const as::XOp *o);
/* the refusal of operands an instruction has no form for */
int x64_operands_refused(as::Context *a);
/* whether o is a general register of that many bytes */
bool x64_is_general(const as::XOp *o, int size);
/* ... or memory: o as a ModRM.rm operand (a bare expression is an address) */
bool x64_general_or_memory(as::XOp *o, int size);
/* whether o is a register of an SSE instruction: an mm register for cls XrMm,
   for XrXmm an xmm one, or a ymm one where a VEX form is derived from it */
bool x64_is_sse_register(const as::Context *a, const as::XOp *o, int cls);
/* ... or memory */
bool x64_sse_or_memory(const as::Context *a, as::XOp *o, int cls);
int x64_imm(as::Context *a, const as::XOp *o, as::XForm *f, int64_t *k);
int x64_size(as::Context *a, int sfx, const as::XOp *s, const as::XOp *d);
int rex8(const as::XOp *o);
int split_sfx(const char *mn, char *stem, int *sz);
int x64_alu(as::Context *a, int n, int sz, as::XOp *o, int nops);
int x64_branch(as::Context *a, int cc, obj::ElfVal target, int mod);
int x64_sse(as::Context *a, int pfx, int op, int w, int reg,
                  const as::XOp *rm);
int x64_x87m(as::Context *a, int op, int digit, const as::XOp *m);
int x64_x87r(as::Context *a, int op, int base, int i);
/* a register's name without its %: 0 and *o filled, -1 for none */
int x64_regname(const char *s, size_t n, as::XOp *o);
/* a register at p, after its %, "st(3)" too: its end, or null with an error */
const char *x64_reg(as::Context *a, const char *p, const char *e,
                          as::XOp *o);
/* an expression with an optional @MOD: [p, e) up to a top-level ( or , */
int x64_expr(as::Context *a, const char **pp, const char *e, as::Value *v,
                   uint8_t *mod);
/* one Intel syntax (noprefix) operand; memory_size: its "ptr" size, or 0 */
/* where the decorations at the end of an operand's text p..e begin,
   {%k1}{z} or {1to16} (Intel: {k1}{z}); e when it has none */
const char *x64_decorations_start(const char *p, const char *e);
/* those decorations, p..e, into o */
int x64_decorations(as::Context *a, const char *p, const char *e,
                          as::XOp *o);
int x64_intel_operand(as::Context *a, const char **pp, const char *e,
                            as::XOp *o, int *memory_size);
/* parsed Intel operands (destination first) as the AT&T mnemonic and order */
char x64_intel_suffix(int bytes);
bool x64_string_name(std::string_view name);
int x64_intel_memory_width(as::Context *a, char *mn, size_t capacity,
                                 common::VspanRange<const as::XOp> operands,
                                 int bytes);
int x64_intel_convert(as::Context *a, char *mn, size_t capacity,
                            as::XOp *o, int nops, int memory_size);

/* the families, in the order x64_as_instruction_assemble tries them */
int x64_i_bmi(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_crdr(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_zero(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_jump(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_setcc(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_x87(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_sse(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_avx512(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_avx(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_sse4(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_ssepk(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_bits(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_sys(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_tile(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_x87ar(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_scalar_sized(as::Context *a, const char *mn, as::XOp *o,
                           int nops);
int x64_i_int(as::Context *a, char *mn, as::XOp *o, int nops);
int x64_i_movx(as::Context *a, char *mn, as::XOp *o, int nops);

} // namespace as

} // extern "C++"
