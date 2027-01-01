/* avx.c: x86-64 assembler, family x64_i_avx: VEX-encoded instructions (AVX, AVX2), as a table of mnemonic, prefix, opcode map and operand form, encoded by x64_emit
 * through the vex fields of XForm.
 *
 * Operand order is AT&T (sources first); the vector length comes from the destination's width.
 * Returns X64_NEXT for a mnemonic it does not know (asm.c tries it after the SSE family and before
 * SSE4); a known mnemonic with operands of the wrong shape fails the assembly through
 * as_error_report.  The bytes must equal LLVM MC's: src/scripts/vas-enc.py checks them. */
module;

#include <stdio.h>
#include <utility>
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module as;

import :internal;
import :x64;

extern "C++" {

namespace as
{

static int x64_gather(as::Context *a, const char *mn, as::XOp *o, int nops);

static bool x64_is_vector(const as::XOp *o)
{
    return o->kind == as::XkReg && (o->cls == as::XrXmm || o->cls == as::XrZmm);
}

/* a vector register of that many bytes, without a writemask */
static bool x64_is_plain_vector(const as::XOp *o, int bytes)
{
    return x64_is_vector(o) && o->size == bytes && !o->mask;
}

/* o as memory, or else a plain vector register of that many bytes */
static bool x64_vector_or_memory(as::XOp *o, int bytes)
{
    if (o->kind == as::XkExpr)
        o->kind = as::XkMem;
    if (o->kind == as::XkMem)
        return !o->mask;
    return x64_is_plain_vector(o, bytes);
}

/* an FMA instruction by its name, vf[n]m{add,sub}{132,213,231}{ps,pd,ss,sd}: 66 0f38 and an opcode
   of 9x, ax or bx by the order of the operands; x is 8, two more for a subtraction, four for a
   negated product, one for a scalar */
struct X64Fused {
    uint8_t opcode;
    bool is_scalar, is_double;
};

static bool x64_fused_name(const char *mn, X64Fused *out)
{
    static constexpr auto orders =
        std::to_array<uint8_t>({1, 3, 2, 2, 1, 3, 2, 3, 1});
    if (strncmp(mn, "vf", 2) != 0)
        return false;
    const char *rest = mn + 2;
    uint8_t opcode = 0x98;

    if (*rest == 'n')
        rest++, opcode += 4;
    if (!strncmp(rest, "msub", 4))
        opcode += 2;
    else if (strncmp(rest, "madd", 4) != 0)
        return false;
    rest += 4;
    if (strlen(rest) != 5 || (rest[3] != 'p' && rest[3] != 's') ||
        (rest[4] != 's' && rest[4] != 'd'))
        return false;
    size_t order = 0;
    while (order < orders.size() && (rest[0] != '0' + orders[order] ||
                                     rest[1] != '0' + orders[order + 1] ||
                                     rest[2] != '0' + orders[order + 2]))
        order += 3;
    if (order == orders.size())
        return false;
    *out = {.opcode = static_cast<uint8_t>(opcode + 16 * (order / 3) +
                                           (rest[3] == 's')),
            .is_scalar = rest[3] == 's',
            .is_double = rest[4] == 'd'};
    return true;
}

/* ... in VEX */
static int x64_fused(as::Context *a, const char *mn, as::XOp *o, int nops)
{
    X64Fused fused = {};

    if (!x64_fused_name(mn, &fused))
        return as::X64Next;
    const auto opcode = std::to_array<uint8_t>({0x0f, 0x38, fused.opcode});
    int width = 16;
    if (nops == 3 && !fused.is_scalar && o[2].kind == as::XkReg &&
        o[2].size == 32)
        width = 32;
    if (nops != 3 || !x64_vector_or_memory(&o[0], width) ||
        !x64_is_plain_vector(&o[1], width) ||
        !x64_is_plain_vector(&o[2], width))
        return as::x64_operands_refused(a);
    return as::x64_emit_form(a, as::XForm{.w = fused.is_double,
                                          .opsz16 = 1,
                                          .op = opcode.data(),
                                          .nop = 3,
                                          .reg = o[2].reg,
                                          .rm = &o[0],
                                          .vex = 1,
                                          .vvvv = o[1].reg,
                                          .vl = width == 32});
}

/* the registers of a VEX instruction are of one width, but for shifts by the
   count in an xmm register, insertions of an xmm register, and sources that
   widen into the destination; what works on the halves of a ymm register has
   no other form */
static bool x64_vex_widths(const char *mn, const as::XOp *rm,
                           const as::XOp *source, const as::XOp *dst)
{
    static constexpr auto widening = std::to_array<const char *>(
        {"vbroadcast", "vpbroadcast", "vpmovsx", "vpmovzx", "vcvtph2ps"});
    static constexpr auto counted =
        std::to_array<const char *>({"vpsllw", "vpslld", "vpsllq", "vpsrlw",
                                     "vpsrld", "vpsrlq", "vpsraw", "vpsrad"});
    static constexpr auto across = std::to_array<const char *>(
        {"vpermd", "vpermps", "vpermq", "vpermpd", "vperm2i128", "vperm2f128",
         "vbroadcastsd", "vbroadcasti128", "vbroadcastf128"});
    static constexpr auto scalar = std::to_array<const char *>(
        {"vcmpss", "vcmpsd", "vaesimc", "vaeskeygenassist"});
    int width = dst->size, narrow = width;

    if (source && source->size != width)
        return false;
    if (source)
        for (const char *name : counted)
            if (!strcmp(mn, name))
                narrow = 16;
    for (const char *stem : widening)
        if (!strncmp(mn, stem, strlen(stem)))
            narrow = 16;
    /* (two lanes from memory only) */
    if (rm->kind == as::XkReg &&
        (!strcmp(mn, "vbroadcasti128") || !strcmp(mn, "vbroadcastf128")))
        return false;
    for (const char *name : across)
        if (!strcmp(mn, name) && width != 32)
            return false;
    for (const char *name : scalar)
        if (!strcmp(mn, name) && width != 16)
            return false;
    if (!strncmp(mn, "vinsert", 7)) {
        if (width != 32)
            return false;
        narrow = 16;
    }
    return rm->kind != as::XkReg || rm->size == narrow;
}

int x64_i_avx(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- AVX/AVX2 (VEX): [imm,] src2/mem, src1, dst; L from the destination's width ---- */
    if (mn[0] == 'v') {
        /* form 0: rm, vvvv, reg (three operands); 1: rm, reg (vvvv unused); 2: shift by imm: imm, rm, vvvv=dst
		   (/d); 3: store: reg, rm (mov to memory); w 2: WIG (W0); imm: an imm8 first */
        struct Row {
            const char *n;
            uint8_t pp, map, op, form, w, imm, d;
        };
        static const auto vx = std::to_array<Row>({
            {.n = "vpaddd",
             .pp = 1,
             .map = 1,
             .op = 0xfe,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpaddq",
             .pp = 1,
             .map = 1,
             .op = 0xd4,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpaddb",
             .pp = 1,
             .map = 1,
             .op = 0xfc,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpaddw",
             .pp = 1,
             .map = 1,
             .op = 0xfd,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsubd",
             .pp = 1,
             .map = 1,
             .op = 0xfa,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsubq",
             .pp = 1,
             .map = 1,
             .op = 0xfb,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsubb",
             .pp = 1,
             .map = 1,
             .op = 0xf8,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsubw",
             .pp = 1,
             .map = 1,
             .op = 0xf9,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpaddusb",
             .pp = 1,
             .map = 1,
             .op = 0xdc,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpaddusw",
             .pp = 1,
             .map = 1,
             .op = 0xdd,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpaddsb",
             .pp = 1,
             .map = 1,
             .op = 0xec,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpaddsw",
             .pp = 1,
             .map = 1,
             .op = 0xed,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsubusb",
             .pp = 1,
             .map = 1,
             .op = 0xd8,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsubusw",
             .pp = 1,
             .map = 1,
             .op = 0xd9,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsubsb",
             .pp = 1,
             .map = 1,
             .op = 0xe8,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsubsw",
             .pp = 1,
             .map = 1,
             .op = 0xe9,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpxor",
             .pp = 1,
             .map = 1,
             .op = 0xef,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpor",
             .pp = 1,
             .map = 1,
             .op = 0xeb,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpand",
             .pp = 1,
             .map = 1,
             .op = 0xdb,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpandn",
             .pp = 1,
             .map = 1,
             .op = 0xdf,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vxorps",
             .pp = 0,
             .map = 1,
             .op = 0x57,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vxorpd",
             .pp = 1,
             .map = 1,
             .op = 0x57,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vandps",
             .pp = 0,
             .map = 1,
             .op = 0x54,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vorps",
             .pp = 0,
             .map = 1,
             .op = 0x56,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmuludq",
             .pp = 1,
             .map = 1,
             .op = 0xf4,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmulld",
             .pp = 1,
             .map = 2,
             .op = 0x40,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpshufb",
             .pp = 1,
             .map = 2,
             .op = 0x00,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpermd",
             .pp = 1,
             .map = 2,
             .op = 0x36,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpermps",
             .pp = 1,
             .map = 2,
             .op = 0x16,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpunpcklqdq",
             .pp = 1,
             .map = 1,
             .op = 0x6c,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpunpckhqdq",
             .pp = 1,
             .map = 1,
             .op = 0x6d,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpunpckldq",
             .pp = 1,
             .map = 1,
             .op = 0x62,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpunpckhdq",
             .pp = 1,
             .map = 1,
             .op = 0x6a,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpunpcklbw",
             .pp = 1,
             .map = 1,
             .op = 0x60,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpunpckhbw",
             .pp = 1,
             .map = 1,
             .op = 0x68,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpcmpeqd",
             .pp = 1,
             .map = 1,
             .op = 0x76,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpcmpeqb",
             .pp = 1,
             .map = 1,
             .op = 0x74,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpcmpgtd",
             .pp = 1,
             .map = 1,
             .op = 0x66,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsrlvq",
             .pp = 1,
             .map = 2,
             .op = 0x45,
             .form = 0,
             .w = 1,
             .imm = 0,
             .d = 0},
            {.n = "vpmadd52luq",
             .pp = 1,
             .map = 2,
             .op = 0xb4,
             .form = 0,
             .w = 1,
             .imm = 0,
             .d = 0},
            {.n = "vpmadd52huq",
             .pp = 1,
             .map = 2,
             .op = 0xb5,
             .form = 0,
             .w = 1,
             .imm = 0,
             .d = 0},
            {.n = "vpdpbusd",
             .pp = 1,
             .map = 2,
             .op = 0x50,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpdpbusds",
             .pp = 1,
             .map = 2,
             .op = 0x51,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpdpwssd",
             .pp = 1,
             .map = 2,
             .op = 0x52,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpdpwssds",
             .pp = 1,
             .map = 2,
             .op = 0x53,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsllvq",
             .pp = 1,
             .map = 2,
             .op = 0x47,
             .form = 0,
             .w = 1,
             .imm = 0,
             .d = 0},
            {.n = "vpsrlvd",
             .pp = 1,
             .map = 2,
             .op = 0x45,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsllvd",
             .pp = 1,
             .map = 2,
             .op = 0x47,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsravd",
             .pp = 1,
             .map = 2,
             .op = 0x46,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsrld",
             .pp = 1,
             .map = 1,
             .op = 0xd2,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpslld",
             .pp = 1,
             .map = 1,
             .op = 0xf2,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsrlq",
             .pp = 1,
             .map = 1,
             .op = 0xd3,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsllq",
             .pp = 1,
             .map = 1,
             .op = 0xf3,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsrad",
             .pp = 1,
             .map = 1,
             .op = 0xe2,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vaesenc",
             .pp = 1,
             .map = 2,
             .op = 0xdc,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vaesenclast",
             .pp = 1,
             .map = 2,
             .op = 0xdd,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vaesdec",
             .pp = 1,
             .map = 2,
             .op = 0xde,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vaesdeclast",
             .pp = 1,
             .map = 2,
             .op = 0xdf,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vaesimc",
             .pp = 1,
             .map = 2,
             .op = 0xdb,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpclmulqdq",
             .pp = 1,
             .map = 3,
             .op = 0x44,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vpalignr",
             .pp = 1,
             .map = 3,
             .op = 0x0f,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vpblendd",
             .pp = 1,
             .map = 3,
             .op = 0x02,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vperm2i128",
             .pp = 1,
             .map = 3,
             .op = 0x46,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vperm2f128",
             .pp = 1,
             .map = 3,
             .op = 0x06,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vinserti128",
             .pp = 1,
             .map = 3,
             .op = 0x38,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vinsertf128",
             .pp = 1,
             .map = 3,
             .op = 0x18,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vshufps",
             .pp = 0,
             .map = 1,
             .op = 0xc6,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vpblendw",
             .pp = 1,
             .map = 3,
             .op = 0x0e,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vpshufd",
             .pp = 1,
             .map = 1,
             .op = 0x70,
             .form = 1,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vpshufhw",
             .pp = 2,
             .map = 1,
             .op = 0x70,
             .form = 1,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vpshuflw",
             .pp = 3,
             .map = 1,
             .op = 0x70,
             .form = 1,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vpermq",
             .pp = 1,
             .map = 3,
             .op = 0x00,
             .form = 1,
             .w = 1,
             .imm = 1,
             .d = 0},
            {.n = "vpermpd",
             .pp = 1,
             .map = 3,
             .op = 0x01,
             .form = 1,
             .w = 1,
             .imm = 1,
             .d = 0},
            {.n = "vaeskeygenassist",
             .pp = 1,
             .map = 3,
             .op = 0xdf,
             .form = 1,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vpbroadcastd",
             .pp = 1,
             .map = 2,
             .op = 0x58,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpbroadcastq",
             .pp = 1,
             .map = 2,
             .op = 0x59,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpbroadcastb",
             .pp = 1,
             .map = 2,
             .op = 0x78,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpbroadcastw",
             .pp = 1,
             .map = 2,
             .op = 0x79,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vbroadcastf128",
             .pp = 1,
             .map = 2,
             .op = 0x1a,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vbroadcasti128",
             .pp = 1,
             .map = 2,
             .op = 0x5a,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vbroadcastss",
             .pp = 1,
             .map = 2,
             .op = 0x18,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vbroadcastsd",
             .pp = 1,
             .map = 2,
             .op = 0x19,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmovzxbd",
             .pp = 1,
             .map = 2,
             .op = 0x31,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmovzxbq",
             .pp = 1,
             .map = 2,
             .op = 0x32,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmovzxdq",
             .pp = 1,
             .map = 2,
             .op = 0x35,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmovzxwd",
             .pp = 1,
             .map = 2,
             .op = 0x33,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmovsxwd",
             .pp = 1,
             .map = 2,
             .op = 0x23,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmovsxbd",
             .pp = 1,
             .map = 2,
             .op = 0x21,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpminub",
             .pp = 1,
             .map = 1,
             .op = 0xda,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vptest",
             .pp = 1,
             .map = 2,
             .op = 0x17,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmaddubsw",
             .pp = 1,
             .map = 2,
             .op = 0x04,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmaddwd",
             .pp = 1,
             .map = 1,
             .op = 0xf5,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmaxsw",
             .pp = 1,
             .map = 1,
             .op = 0xee,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpminsw",
             .pp = 1,
             .map = 1,
             .op = 0xea,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmulhw",
             .pp = 1,
             .map = 1,
             .op = 0xe5,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmulhuw",
             .pp = 1,
             .map = 1,
             .op = 0xe4,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmulhrsw",
             .pp = 1,
             .map = 2,
             .op = 0x0b,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmullw",
             .pp = 1,
             .map = 1,
             .op = 0xd5,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpacksswb",
             .pp = 1,
             .map = 1,
             .op = 0x63,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpackssdw",
             .pp = 1,
             .map = 1,
             .op = 0x6b,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpackuswb",
             .pp = 1,
             .map = 1,
             .op = 0x67,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpackusdw",
             .pp = 1,
             .map = 2,
             .op = 0x2b,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpcmpeqw",
             .pp = 1,
             .map = 1,
             .op = 0x75,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpcmpgtb",
             .pp = 1,
             .map = 1,
             .op = 0x64,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpcmpgtw",
             .pp = 1,
             .map = 1,
             .op = 0x65,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpunpcklwd",
             .pp = 1,
             .map = 1,
             .op = 0x61,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpunpckhwd",
             .pp = 1,
             .map = 1,
             .op = 0x69,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsraw",
             .pp = 1,
             .map = 1,
             .op = 0xe1,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsrlw",
             .pp = 1,
             .map = 1,
             .op = 0xd1,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsllw",
             .pp = 1,
             .map = 1,
             .op = 0xf1,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vaddps",
             .pp = 0,
             .map = 1,
             .op = 0x58,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vmaxps",
             .pp = 0,
             .map = 1,
             .op = 0x5f,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vminps",
             .pp = 0,
             .map = 1,
             .op = 0x5d,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vsqrtps",
             .pp = 0,
             .map = 1,
             .op = 0x51,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vsqrtpd",
             .pp = 1,
             .map = 1,
             .op = 0x51,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vcvtps2dq",
             .pp = 1,
             .map = 1,
             .op = 0x5b,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vcvtph2ps",
             .pp = 1,
             .map = 2,
             .op = 0x13,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmovzxdq",
             .pp = 1,
             .map = 2,
             .op = 0x35,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpmovsxdq",
             .pp = 1,
             .map = 2,
             .op = 0x25,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vcvtdq2ps",
             .pp = 0,
             .map = 1,
             .op = 0x5b,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vcvttps2dq",
             .pp = 2,
             .map = 1,
             .op = 0x5b,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vrcpps",
             .pp = 0,
             .map = 1,
             .op = 0x53,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vrsqrtps",
             .pp = 0,
             .map = 1,
             .op = 0x52,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vroundps",
             .pp = 1,
             .map = 3,
             .op = 0x08,
             .form = 1,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vcmpps",
             .pp = 0,
             .map = 1,
             .op = 0xc2,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vcmppd",
             .pp = 1,
             .map = 1,
             .op = 0xc2,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vcmpss",
             .pp = 2,
             .map = 1,
             .op = 0xc2,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vcmpsd",
             .pp = 3,
             .map = 1,
             .op = 0xc2,
             .form = 0,
             .w = 0,
             .imm = 1,
             .d = 0},
            {.n = "vmovddup",
             .pp = 3,
             .map = 1,
             .op = 0x12,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vmovsldup",
             .pp = 2,
             .map = 1,
             .op = 0x12,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vmovshdup",
             .pp = 2,
             .map = 1,
             .op = 0x16,
             .form = 1,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vaddpd",
             .pp = 1,
             .map = 1,
             .op = 0x58,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vmaxpd",
             .pp = 1,
             .map = 1,
             .op = 0x5f,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vminpd",
             .pp = 1,
             .map = 1,
             .op = 0x5d,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vsubps",
             .pp = 0,
             .map = 1,
             .op = 0x5c,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vsubpd",
             .pp = 1,
             .map = 1,
             .op = 0x5c,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vmulps",
             .pp = 0,
             .map = 1,
             .op = 0x59,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vmulpd",
             .pp = 1,
             .map = 1,
             .op = 0x59,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vdivps",
             .pp = 0,
             .map = 1,
             .op = 0x5e,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vdivpd",
             .pp = 1,
             .map = 1,
             .op = 0x5e,
             .form = 0,
             .w = 0,
             .imm = 0,
             .d = 0},
            {.n = "vpsraw",
             .pp = 1,
             .map = 1,
             .op = 0x71,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 4},
            {.n = "vpsrld",
             .pp = 1,
             .map = 1,
             .op = 0x72,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 2},
            {.n = "vpslld",
             .pp = 1,
             .map = 1,
             .op = 0x72,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 6},
            {.n = "vpsrad",
             .pp = 1,
             .map = 1,
             .op = 0x72,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 4},
            {.n = "vpsrlq",
             .pp = 1,
             .map = 1,
             .op = 0x73,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 2},
            {.n = "vpsllq",
             .pp = 1,
             .map = 1,
             .op = 0x73,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 6},
            {.n = "vpsrldq",
             .pp = 1,
             .map = 1,
             .op = 0x73,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 3},
            {.n = "vpslldq",
             .pp = 1,
             .map = 1,
             .op = 0x73,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 7},
            {.n = "vpsrlw",
             .pp = 1,
             .map = 1,
             .op = 0x71,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 2},
            {.n = "vpsllw",
             .pp = 1,
             .map = 1,
             .op = 0x71,
             .form = 2,
             .w = 0,
             .imm = 1,
             .d = 6},
        });
        as::XOp *dst = nullptr;
        if (nops) {
            dst = &o[nops - 1];
        } else {
            dst = nullptr;
        }

        for (size_t i = 0; dst && i < vx.size(); i++) {
            int need = (vx[i].form == 0 ? 3 : 2) + vx[i].imm;

            if (strcmp(mn, vx[i].n) || nops != need)
                continue;
            if (vx[i].imm && o[0].kind != as::XkImm)
                continue;
            {
                as::XOp *rm = &o[vx[i].imm],
                        *src1 = vx[i].form == 0 ? &o[vx[i].imm + 1] : nullptr;
                uint8_t selected = 0;
                if (vx[i].map == 2) {
                    selected = 0x38;
                } else {
                    selected = 0x3a;
                }
                std::array<uint8_t, 3> ops = {0x0f, selected, vx[i].op};
                std::array<uint8_t, 2> ops1 = {0x0f, vx[i].op};
                int64_t c = 0;
                auto f =
                    as::XForm{.w = vx[i].w == 1,
                              .opsz16 = vx[i].pp == 1,
                              .rep = vx[i].pp == 2   ? 0xf3
                                     : vx[i].pp == 3 ? 0xf2
                                                     : 0,
                              .op = vx[i].map == 1 ? ops1.data() : ops.data(),
                              .nop = vx[i].map == 1 ? 2 : 3,
                              .isz = vx[i].imm,
                              .vex = 1};

                if (rm->kind == as::XkImm ||
                    (vx[i].form == 2 && rm->kind != as::XkReg))
                    continue;
                /* no VEX form reads a general register here: vpbroadcastd
                   %edx, %ymm14 is EVEX's */
                if (rm->kind == as::XkReg && rm->cls != as::XrXmm)
                    continue;
                if (rm->kind == as::XkExpr)
                    rm->kind = as::XkMem;
                if (dst->kind != as::XkReg || dst->cls != as::XrXmm ||
                    (src1 &&
                     (src1->kind != as::XkReg || src1->cls != as::XrXmm)))
                    continue;
                if (!x64_vex_widths(mn, rm, src1, dst))
                    return as::error_report(a, "unsupported operands for '%s'",
                                            mn);
                /* (vinserti128/vperm2i128/broadcasts: L from the destination) */
                f.vl = dst->size == 32;
                if (vx[i].form == 2) { /* imm, src, dst: dst in vvvv, /d */
                    f.reg = vx[i].d, f.rm = rm, f.vvvv = dst->reg;
                } else {
                    f.reg = dst->reg, f.rm = rm, f.vvvv = src1 ? src1->reg : 0;
                    if (!src1)
                        f.vvvv = 0;
                }
                if (vx[i].form == 1)
                    f.vvvv = 0; /* (1111 after inversion) */
                if (vx[i].imm) {
                    as::x64_imm(a, &o[0], &f, &c);
                    f.imm = c;
                }
                if (vx[i].form != 0 && vx[i].form != 2)
                    f.vvvv = 0;
                return as::x64_emit(a, &f);
            }
        }
        if (!strcmp(mn, "vpmovmskb") && nops == 2 && o[0].kind == as::XkReg &&
            o[0].cls == as::XrXmm && dst->kind == as::XkReg &&
            dst->cls == as::XrGpr && dst->size == 4)
            return as::x64_emit_form(
                a, as::XForm{.opsz16 = 1,
                             .op = common::text_bytes("\x0f\xd7"),
                             .nop = 2,
                             .reg = dst->reg,
                             .rm = o,
                             .vex = 1,
                             .vl = o[0].size == 32});
        if (!strcmp(mn, "vmovmskps") && nops == 2 && o[0].kind == as::XkReg &&
            o[0].cls == as::XrXmm && dst->kind == as::XkReg &&
            dst->cls == as::XrGpr && dst->size == 4)
            return as::x64_emit_form(
                a, as::XForm{.op = common::text_bytes("\x0f\x50"),
                             .nop = 2,
                             .reg = dst->reg,
                             .rm = o,
                             .vex = 1,
                             .vl = o[0].size == 32});
        /* vcvttpd2dq/vcvtpd2dq/vcvtpd2ps to %xmm: L from the source, which in
         * memory needs an x or y behind the name */
        const std::string_view narrowing = mn;
        int source = 0;
        for (std::string_view conversion :
             {"vcvttpd2dq", "vcvtpd2dq", "vcvtpd2ps"}) {
            if (!narrowing.starts_with(conversion))
                continue;
            std::string_view suffix = narrowing;
            suffix.remove_prefix(conversion.size());
            if (narrowing.size() == conversion.size() && nops == 2)
                source = o[0].size;
            else if (suffix == "x")
                source = 16;
            else if (suffix == "y")
                source = 32;
            if (source == 0 && nops == 2 &&
                narrowing.size() == conversion.size())
                return as::x64_operands_refused(a);
        }
        if (source == 16 || source == 32) {
            if (nops != 2 || !x64_is_plain_vector(dst, 16) ||
                !x64_vector_or_memory(&o[0], source))
                return as::x64_operands_refused(a);
            uint8_t rep = 0;
            uint8_t op = 0xe6;
            bool opsz16 = false;
            if (mn[4] == 't') {
                opsz16 = true;
            } else if (mn[7] == 'd') {
                rep = 0xf2;
            } else {
                opsz16 = true;
                op = 0x5a;
            }
            std::array<uint8_t, 2> ops = {0x0f, op};
            return as::x64_emit_form(a, as::XForm{.opsz16 = opsz16,
                                                  .rep = rep,
                                                  .op = ops.data(),
                                                  .nop = 2,
                                                  .reg = dst->reg,
                                                  .rm = o,
                                                  .vex = 1,
                                                  .vl = source == 32});
        }
        /* moves past the cache: from memory, to memory */
        struct Move {
            const char *n;
            bool is_load, has_prefix;
            uint8_t op;
        };
        static constexpr auto past_cache = std::to_array<Move>({
            {.n = "vmovntdqa", .is_load = true, .has_prefix = true, .op = 0x2a},
            {.n = "vmovntdq", .is_load = false, .has_prefix = true, .op = 0xe7},
            {.n = "vmovntps",
             .is_load = false,
             .has_prefix = false,
             .op = 0x2b},
            {.n = "vmovntpd", .is_load = false, .has_prefix = true, .op = 0x2b},
        });
        for (auto entry : past_cache) {
            if (nops != 2 || strcmp(mn, entry.n))
                continue;
            as::XOp *r = &o[entry.is_load], *m = &o[!entry.is_load];
            if (m->kind == as::XkExpr)
                m->kind = as::XkMem;
            if (!x64_is_vector(r) || m->kind != as::XkMem)
                return as::x64_operands_refused(a);
            const std::array<uint8_t, 3> long_map = {0x0f, 0x38, entry.op};
            const std::array<uint8_t, 2> short_map = {0x0f, entry.op};
            const uint8_t *op = short_map.data();
            int count = 2;
            if (entry.is_load) {
                op = long_map.data();
                count = 3;
            }
            return as::x64_emit_form(a, {.opsz16 = entry.has_prefix,
                                         .op = op,
                                         .nop = count,
                                         .reg = r->reg,
                                         .rm = m,
                                         .vex = 1,
                                         .vl = r->size == 32});
        }
        /* moves: vmovdqa/vmovdqu/vmovaps/vmovups (load 6f/28/10, store 7f/29/11), vmovd/vmovq */
        if (nops == 2 && (!strcmp(mn, "vmovdqa") || !strcmp(mn, "vmovdqu") ||
                          !strcmp(mn, "vmovaps") || !strcmp(mn, "vmovups") ||
                          !strcmp(mn, "vmovapd") || !strcmp(mn, "vmovupd"))) {
            bool dq = mn[5] == 'q', al = dq ? mn[6] == 'a' : mn[4] == 'a';
            int pp = 0;
            if (dq) {
                if (al) {
                    pp = 1;
                } else {
                    pp = 2;
                }
            } else if (mn[6] == 'd') {
                pp = 1;
            } else {
                pp = 0;
            }
            bool store = o[1].kind != as::XkReg;
            as::XOp *r = store ? &o[0] : &o[1], *m = store ? &o[1] : &o[0];
            uint8_t selected_2 = 0;
            if (dq) {
                if (store) {
                    selected_2 = 0x7f;
                } else {
                    selected_2 = 0x6f;
                }
            } else if (al) {
                if (store) {
                    selected_2 = 0x29;
                } else {
                    selected_2 = 0x28;
                }
            } else if (store) {
                selected_2 = 0x11;
            } else {
                selected_2 = 0x10;
            }
            std::array<uint8_t, 2> ops = {0x0f, selected_2};

            if (!x64_is_vector(r) || !x64_vector_or_memory(m, r->size))
                return as::x64_operands_refused(a);
            /* MC: a register move whose source needs VEX.B takes the store form (2-byte VEX) */
            if (!store && m->kind == as::XkReg && (m->reg & 8) &&
                !(r->reg & 8)) {
                uint8_t selected_3 = 0;
                if (dq) {
                    selected_3 = 0x7f;
                } else if (al) {
                    selected_3 = 0x29;
                } else {
                    selected_3 = 0x11;
                }
                ops[1] = selected_3;
                return as::x64_emit_form(a, as::XForm{.opsz16 = pp == 1,
                                                      .rep = pp == 2 ? 0xf3 : 0,
                                                      .op = ops.data(),
                                                      .nop = 2,
                                                      .reg = m->reg,
                                                      .rm = r,
                                                      .vex = 1,
                                                      .vl = r->size == 32});
            }
            return as::x64_emit_form(a, as::XForm{.opsz16 = pp == 1,
                                                  .rep = pp == 2 ? 0xf3 : 0,
                                                  .op = ops.data(),
                                                  .nop = 2,
                                                  .reg = r->reg,
                                                  .rm = m,
                                                  .vex = 1,
                                                  .vl = r->size == 32});
        }
        if (nops == 2 && (!strcmp(mn, "vmovd") || !strcmp(mn, "vmovq"))) {
            bool q = mn[4] == 'q';
            bool tox = o[1].kind == as::XkReg && o[1].cls == as::XrXmm;
            as::XOp *x = tox ? &o[1] : &o[0], *g = tox ? &o[0] : &o[1];
            uint8_t selected_4 = 0;
            if (tox) {
                selected_4 = 0x6e;
            } else {
                selected_4 = 0x7e;
            }
            std::array<uint8_t, 2> ops = {0x0f, selected_4};

            if (g->kind == as::XkExpr)
                g->kind = as::XkMem;
            if (!x64_is_plain_vector(x, 16) ||
                (g->kind != as::XkMem && !x64_is_plain_vector(g, 16) &&
                 !as::x64_is_general(g, g->size)))
                return as::x64_operands_refused(a);
            /* (MC: vmovd of a 64-bit register is vmovq) */
            if (g->kind == as::XkReg && g->cls == as::XrGpr) {
                if (g->size != 8 && (q || g->size != 4))
                    return as::error_report(a, "unsupported operands for '%s'",
                                            mn);
                q = g->size == 8;
            } else if (g->kind == as::XkReg && !q) {
                return as::error_report(a, "unsupported operands for '%s'", mn);
            }
            if (q && g->kind != as::XkReg &&
                tox) { /* vmovq m64, xmm: f3 0f 7e */
                std::array<uint8_t, 2> o2 = {0x0f, 0x7e};
                return as::x64_emit_form(a, as::XForm{.rep = 0xf3,
                                                      .op = o2.data(),
                                                      .nop = 2,
                                                      .reg = x->reg,
                                                      .rm = g,
                                                      .vex = 1});
            }
            if (q && g->kind != as::XkReg &&
                !tox) { /* vmovq xmm, m64: 66 0f d6 */
                std::array<uint8_t, 2> o2 = {0x0f, 0xd6};
                return as::x64_emit_form(a, as::XForm{.opsz16 = 1,
                                                      .op = o2.data(),
                                                      .nop = 2,
                                                      .reg = x->reg,
                                                      .rm = g,
                                                      .vex = 1});
            }
            if (q && g->kind == as::XkReg &&
                g->cls == as::XrXmm) { /* vmovq xmm, xmm: f3 0f 7e */
                std::array<uint8_t, 2> o2 = {0x0f, 0x7e};
                return as::x64_emit_form(a, as::XForm{.rep = 0xf3,
                                                      .op = o2.data(),
                                                      .nop = 2,
                                                      .reg = o[1].reg,
                                                      .rm = &o[0],
                                                      .vex = 1});
            }
            return as::x64_emit_form(a, as::XForm{.w = q,
                                                  .opsz16 = 1,
                                                  .op = ops.data(),
                                                  .nop = 2,
                                                  .reg = x->reg,
                                                  .rm = g,
                                                  .vex = 1});
        }
        /* vextracti128/vextractf128 $i, ymm, xmm/m: 66 0f3a 39/19 (reg = the ymm) */
        if (nops == 3 && o[0].kind == as::XkImm &&
            (!strcmp(mn, "vextracti128") || !strcmp(mn, "vextractf128"))) {
            uint8_t selected_5 = 0;
            if (mn[8] == 'i') {
                selected_5 = 0x39;
            } else {
                selected_5 = 0x19;
            }
            std::array<uint8_t, 3> ops = {0x0f, 0x3a, selected_5};
            int64_t c = 0;
            auto f = as::XForm{.opsz16 = 1,
                               .op = ops.data(),
                               .nop = 3,
                               .reg = o[1].reg,
                               .rm = &o[2],
                               .isz = 1,
                               .vex = 1,
                               .vl = 1};

            if (!x64_is_plain_vector(&o[1], 32) ||
                !x64_vector_or_memory(&o[2], 16))
                return as::x64_operands_refused(a);
            as::x64_imm(a, &o[0], &f, &c);
            f.imm = c;
            return as::x64_emit(a, &f);
        }
        /* vpinsrq/vpinsrd $i, r/m, xmm, xmm; vpextrq/d/b $i, xmm, r/m */
        if (nops >= 3 && o[0].kind == as::XkImm &&
            (!strncmp(mn, "vpinsr", 6) || !strncmp(mn, "vpextr", 6)) && mn[6] &&
            !mn[7] && mn[6] != 'w') {
            bool ins = mn[2] == 'i';
            char k = mn[6];
            uint8_t selected_6 = 0;
            if (ins) {
                if (k == 'b') {
                    selected_6 = 0x20;
                } else {
                    selected_6 = 0x22;
                }
            } else if (k == 'b') {
                selected_6 = 0x14;
            } else {
                selected_6 = 0x16;
            }
            std::array<uint8_t, 3> ops = {0x0f, 0x3a, selected_6};
            int64_t c = 0;
            auto f = as::XForm{.w = k == 'q',
                               .opsz16 = 1,
                               .op = ops.data(),
                               .nop = 3,
                               .isz = 1,
                               .vex = 1};

            if (nops != 3 + int{ins})
                return as::x64_operands_refused(a);
            as::XOp *general = &o[2];
            const as::XOp *vector = &o[1];
            if (ins) {
                general = &o[1], vector = &o[3];
                f.vvvv = o[2].reg;
                if (!x64_is_plain_vector(&o[2], 16))
                    return as::x64_operands_refused(a);
            }
            int size = 4;
            if (k == 'q')
                size = 8;
            /* (a 64-bit register for a byte is its 32-bit one, MC) */
            if (!x64_is_plain_vector(vector, 16) ||
                (!as::x64_general_or_memory(general, size) &&
                 (k != 'b' || !as::x64_is_general(general, 8))))
                return as::x64_operands_refused(a);
            f.reg = vector->reg;
            f.rm = general;
            as::x64_imm(a, &o[0], &f, &c);
            f.imm = c;
            return as::x64_emit(a, &f);
        }
        {
            int gathered = x64_gather(a, mn, o, nops);

            if (gathered != as::X64Next)
                return gathered;
        }
        /* vcvtps2ph $imm, xmm/ymm, xmm/m: 66 0f3a 1d /r ib (reg = the source) */
        if (nops == 3 && !strcmp(mn, "vcvtps2ph") && o[0].kind == as::XkImm &&
            o[1].kind == as::XkReg && o[1].cls == as::XrXmm) {
            int64_t value = 0;
            std::array<uint8_t, 3> ops = {0x0f, 0x3a, 0x1d};
            auto f = as::XForm{.opsz16 = 1,
                               .op = ops.data(),
                               .nop = 3,
                               .reg = o[1].reg,
                               .rm = &o[2],
                               .isz = 1,
                               .vex = 1,
                               .vl = o[1].size == 32};

            if (!as::isconst(a, &o[0].v, &value))
                return as::error_report(a, "invalid operand for instruction");
            if (!x64_vector_or_memory(&o[2], 16))
                return as::x64_operands_refused(a);
            f.imm = value;
            return as::x64_emit(a, &f);
        }
        {
            const int fused = x64_fused(a, mn, o, nops);

            if (fused != as::X64Next)
                return fused;
        }
        /* vpblendvb ymm4, ymm3/m, ymm2, ymm1: 66 0f3a 4c /r is4 (vblendvps: 4a,
         * vblendvpd: 4b) */
        if (nops == 4 &&
            (!strcmp(mn, "vpblendvb") || !strcmp(mn, "vblendvps") ||
             !strcmp(mn, "vblendvpd"))) {
            std::array<uint8_t, 3> ops = {0x0f, 0x3a, 0x4c};

            if (!strcmp(mn, "vblendvps"))
                ops[2] = 0x4a;
            if (!strcmp(mn, "vblendvpd"))
                ops[2] = 0x4b;
            auto f = as::XForm{.opsz16 = 1,
                               .op = ops.data(),
                               .nop = 3,
                               .reg = o[3].reg,
                               .rm = &o[1],
                               .isz = 1,
                               .vex = 1,
                               .vvvv = o[2].reg,
                               .vl = o[3].size == 32};

            int width = o[3].size;
            if (!x64_is_plain_vector(&o[0], width) ||
                !x64_vector_or_memory(&o[1], width) ||
                !x64_is_plain_vector(&o[2], width) ||
                !x64_is_plain_vector(&o[3], width))
                return as::x64_operands_refused(a);
            f.imm = static_cast<int64_t>(o[0].reg << 4);
            return as::x64_emit(a, &f);
        }
    }
    return as::X64Next;
}

/* The EVEX instructions (AVX-512 at 128, 256 and 512 bits, writemasks,
 * xmm16-31). */
static constexpr int Load = 0, Binary = 1, Test = 2, ToMask = 3, Shift = 4,
                     Compare = 5, VectorStore = 6, /* vmovdqu64 zmm, m512 */
    Broadcast = 7,  /* the low element of an xmm register to every lane */
    MoveShift = 8,  /* shift by an immediate: the digit in `digit` */
    CountShift = 9, /* shift by the count in an xmm register */
    FromMask = 10,  /* a mask register's bits to a vector's lanes */
    BroadcastGeneral = 11, /* a 64-bit general register to every lane */
    BinaryImmediate = 12,  /* imm8, r/m, source, destination */
    UnaryImmediate = 13,   /* imm8, r/m, destination */
    Insert = 14,  /* imm8, narrow r/m, source, destination; tuple: its bytes */
    Extract = 15, /* imm8, source, narrow r/m; tuple: its bytes */
    Widen = 16,   /* narrower r/m, destination; tuple: a zmm's r/m bytes */
    Narrow = 17,  /* source, narrower r/m (vpmovdw); tuple: a zmm's r/m bytes */
    NarrowFrom = 18, /* wide r/m, half-width destination (vcvtqq2ps) */
    Compress = 19,   /* source, r/m as wide; tuple: an element's bytes */
    Expand = 20;     /* r/m, destination as wide; tuple: an element's bytes */

/* what may stand behind an instruction's operands: EVEX.b broadcasts an element
 * of 32 or 64 bits, EVEX.aaa masks lanes; without a tuple type that has them
 * the encoding is undefined */
enum class X64EvexDecorations : uint8_t {
    MaskAndBroadcast,
    MaskOnly,    /* lanes of bytes and words */
    Undecorated, /* no lanes: sums, AES rounds, whole-register byte shifts */
};

/* tuple: the bytes of a memory operand, the unit of disp8; 64 stands for the
 * whole vector.  prefix: 1 66, 2 f3, 3 f2.  least: the bytes of the narrowest
 * vector there is a form for. */
struct X64Evex {
    const char *name;
    uint8_t form, map, opcode, prefix, w, tuple, digit;
    X64EvexDecorations decorations;
    uint8_t least;
};

static const auto x64_evex_instructions = std::to_array<const struct X64Evex>({
    {.name = "vpsravd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x46,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpsravq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x46,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpsllvw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x12,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsrlvw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x10,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsravw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x11,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpminuw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x3a,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmaxuw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x3e,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpminsq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x39,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpminuq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x3b,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpmaxsq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x3d,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpmaxuq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x3f,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpminud",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x3b,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpmaxud",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x3f,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpminsd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x39,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpmaxsd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x3d,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpminsb",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x38,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmaxsb",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x3c,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpminub",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xda,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmaxub",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xde,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpermw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x8d,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpabsb",
     .form = as::Load,
     .map = 2,
     .opcode = 0x1c,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpabsw",
     .form = as::Load,
     .map = 2,
     .opcode = 0x1d,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpabsd",
     .form = as::Load,
     .map = 2,
     .opcode = 0x1e,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vsqrtpd",
     .form = as::Load,
     .map = 1,
     .opcode = 0x51,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vcvttps2udq",
     .form = as::Load,
     .map = 1,
     .opcode = 0x78,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vcvtudq2ps",
     .form = as::Load,
     .map = 1,
     .opcode = 0x7a,
     .prefix = 3,
     .w = 0,
     .tuple = 64},
    {.name = "vbroadcastss",
     .form = as::Broadcast,
     .map = 2,
     .opcode = 0x18,
     .prefix = 1,
     .w = 0,
     .tuple = 4},
    {.name = "vbroadcastsd",
     .form = as::Broadcast,
     .map = 2,
     .opcode = 0x19,
     .prefix = 1,
     .w = 1,
     .tuple = 8,
     .least = 32},
    {.name = "vpmovzxbw",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x30,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovsxbw",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x20,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovzxwd",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x33,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovsxwd",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x23,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vcvtps2pd",
     .form = as::Widen,
     .map = 1,
     .opcode = 0x5a,
     .prefix = 0,
     .w = 0,
     .tuple = 32},
    {.name = "vcvtdq2pd",
     .form = as::Widen,
     .map = 1,
     .opcode = 0xe6,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vcvtudq2pd",
     .form = as::Widen,
     .map = 1,
     .opcode = 0x7a,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vcvttpd2udq",
     .form = as::NarrowFrom,
     .map = 1,
     .opcode = 0x78,
     .prefix = 0,
     .w = 1,
     .tuple = 64},
    {.name = "vcvttpd2dq",
     .form = as::NarrowFrom,
     .map = 1,
     .opcode = 0xe6,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vcvtpd2ps",
     .form = as::NarrowFrom,
     .map = 1,
     .opcode = 0x5a,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vcvttpd2udq",
     .form = as::NarrowFrom,
     .map = 1,
     .opcode = 0x78,
     .prefix = 0,
     .w = 1,
     .tuple = 64},
    {.name = "vpaddb",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xfc,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpaddw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xfd,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpaddd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xfe,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpaddq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xd4,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpsubb",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xf8,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsubw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xf9,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpaddusb",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xdc,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpaddusw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xdd,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpaddsb",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xec,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpaddsw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xed,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsubusb",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xd8,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsubusw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xd9,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsubsb",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xe8,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsubsw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xe9,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsubd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xfa,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpsubq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xfb,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpandd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xdb,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpord",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xeb,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpxord",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xef,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpxorq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xef,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpminsw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xea,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmaxsw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xee,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmullw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xd5,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmulhw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xe5,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmulhuw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xe4,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmulhrsw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x0b,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmulld",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x40,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpmaddwd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xf5,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmaddubsw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x04,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpacksswb",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x63,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpackssdw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x6b,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpackuswb",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x67,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpackusdw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x2b,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpmadd52luq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0xb4,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpmadd52huq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0xb5,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpdpbusd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x50,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpdpbusds",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x51,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpdpwssd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x52,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpdpwssds",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x53,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vaddps",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x58,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vmaxps",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x5f,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vminps",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x5d,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vsqrtps",
     .form = as::Load,
     .map = 1,
     .opcode = 0x51,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vcvtps2dq",
     .form = as::Load,
     .map = 1,
     .opcode = 0x5b,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vcvtph2ps",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x13,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovzxdq",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x35,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovsxdq",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x25,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovdw",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x33,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovqd",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x35,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovwb",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x30,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovqw",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x34,
     .prefix = 2,
     .w = 0,
     .tuple = 16},
    {.name = "vpmovdb",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x31,
     .prefix = 2,
     .w = 0,
     .tuple = 16},
    {.name = "vcvtuqq2ps",
     .form = as::NarrowFrom,
     .map = 1,
     .opcode = 0x7a,
     .prefix = 3,
     .w = 1,
     .tuple = 64},
    {.name = "vcvtqq2ps",
     .form = as::NarrowFrom,
     .map = 1,
     .opcode = 0x5b,
     .prefix = 0,
     .w = 1,
     .tuple = 64},
    {.name = "vcvtuqq2pd",
     .form = as::Load,
     .map = 1,
     .opcode = 0x7a,
     .prefix = 2,
     .w = 1,
     .tuple = 64},
    {.name = "vcvtqq2pd",
     .form = as::Load,
     .map = 1,
     .opcode = 0xe6,
     .prefix = 2,
     .w = 1,
     .tuple = 64},
    {.name = "vpermq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x36,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .least = 32},
    {.name = "vpermq",
     .form = as::UnaryImmediate,
     .map = 3,
     .opcode = 0x00,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .least = 32},
    {.name = "vpermpd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x16,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .least = 32},
    {.name = "vpermd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x36,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .least = 32},
    {.name = "vpermps",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x16,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .least = 32},
    {.name = "vpermi2pd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x77,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vcvtps2ph",
     .form = as::Extract,
     .map = 3,
     .opcode = 0x1d,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vcvtdq2ps",
     .form = as::Load,
     .map = 1,
     .opcode = 0x5b,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vcvttps2dq",
     .form = as::Load,
     .map = 1,
     .opcode = 0x5b,
     .prefix = 2,
     .w = 0,
     .tuple = 64},
    {.name = "vblendmps",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x65,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpblendmq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x64,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpblendmb",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x66,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpblendmw",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x66,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpblendmd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x64,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vrcp14ps",
     .form = as::Load,
     .map = 2,
     .opcode = 0x4c,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vrsqrt14ps",
     .form = as::Load,
     .map = 2,
     .opcode = 0x4e,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpopcntb",
     .form = as::Load,
     .map = 2,
     .opcode = 0x54,
     .prefix = 1,
     .w = 0,
     .tuple = 64}, /* (AVX512_BITALG) */
    {.name = "vpopcntw",
     .form = as::Load,
     .map = 2,
     .opcode = 0x54,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpopcntd",
     .form = as::Load,
     .map = 2,
     .opcode = 0x55,
     .prefix = 1,
     .w = 0,
     .tuple = 64}, /* (AVX512_VPOPCNTDQ) */
    {.name = "vpopcntq",
     .form = as::Load,
     .map = 2,
     .opcode = 0x55,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vrndscaleps",
     .form = as::UnaryImmediate,
     .map = 3,
     .opcode = 0x08,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vaddpd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x58,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vmaxpd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x5f,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vminpd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x5d,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vsubps",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x5c,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vsubpd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x5c,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vmulps",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x59,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vmulpd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x59,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vdivps",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x5e,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vdivpd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x5e,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vmovdqu64",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x7f,
     .prefix = 2,
     .w = 1,
     .tuple = 64},
    {.name = "vmovdqu8",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x7f,
     .prefix = 3,
     .w = 0,
     .tuple = 64},
    {.name = "vmovdqu16",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x7f,
     .prefix = 3,
     .w = 1,
     .tuple = 64},
    {.name = "vmovdqu32",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x7f,
     .prefix = 2,
     .w = 0,
     .tuple = 64},
    {.name = "vmovdqa32",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x7f,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vmovdqa64",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x7f,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vmovntdq",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0xe7,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vmovntps",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x2b,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vmovntpd",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x2b,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vmovups",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x11,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vmovupd",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x11,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vmovaps",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x29,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vmovapd",
     .form = as::VectorStore,
     .map = 1,
     .opcode = 0x29,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpbroadcastq",
     .form = as::Broadcast,
     .map = 2,
     .opcode = 0x59,
     .prefix = 1,
     .w = 1,
     .tuple = 8},
    {.name = "vpbroadcastq",
     .form = as::BroadcastGeneral,
     .map = 2,
     .opcode = 0x7c,
     .prefix = 1,
     .w = 1,
     .tuple = 8},
    {.name = "vpbroadcastd",
     .form = as::BroadcastGeneral,
     .map = 2,
     .opcode = 0x7c,
     .prefix = 1,
     .w = 0,
     .tuple = 4},
    {.name = "vpbroadcastw",
     .form = as::BroadcastGeneral,
     .map = 2,
     .opcode = 0x7b,
     .prefix = 1,
     .w = 0,
     .tuple = 2},
    {.name = "vpbroadcastb",
     .form = as::BroadcastGeneral,
     .map = 2,
     .opcode = 0x7a,
     .prefix = 1,
     .w = 0,
     .tuple = 1},
    {.name = "vpbroadcastd",
     .form = as::Broadcast,
     .map = 2,
     .opcode = 0x58,
     .prefix = 1,
     .w = 0,
     .tuple = 4},
    {.name = "vpbroadcastw",
     .form = as::Broadcast,
     .map = 2,
     .opcode = 0x79,
     .prefix = 1,
     .w = 0,
     .tuple = 2},
    {.name = "vpbroadcastb",
     .form = as::Broadcast,
     .map = 2,
     .opcode = 0x78,
     .prefix = 1,
     .w = 0,
     .tuple = 1},
    {.name = "vpsraw",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x71,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .digit = 4,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsllw",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x71,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .digit = 6,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpslld",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x72,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .digit = 6},
    {.name = "vpsrld",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x72,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .digit = 2},
    {.name = "vpsrad",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x72,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .digit = 4},
    {.name = "vpsllq",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x73,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .digit = 6},
    {.name = "vpsrlq",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x73,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .digit = 2},
    {.name = "vpsllw",
     .form = as::CountShift,
     .map = 1,
     .opcode = 0xf1,
     .prefix = 1,
     .w = 0,
     .tuple = 16,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpslld",
     .form = as::CountShift,
     .map = 1,
     .opcode = 0xf2,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vpsllq",
     .form = as::CountShift,
     .map = 1,
     .opcode = 0xf3,
     .prefix = 1,
     .w = 1,
     .tuple = 16},
    {.name = "vpsraw",
     .form = as::CountShift,
     .map = 1,
     .opcode = 0xe1,
     .prefix = 1,
     .w = 0,
     .tuple = 16,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsrad",
     .form = as::CountShift,
     .map = 1,
     .opcode = 0xe2,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vpsrlw",
     .form = as::CountShift,
     .map = 1,
     .opcode = 0xd1,
     .prefix = 1,
     .w = 0,
     .tuple = 16,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsrld",
     .form = as::CountShift,
     .map = 1,
     .opcode = 0xd2,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vpsrlq",
     .form = as::CountShift,
     .map = 1,
     .opcode = 0xd3,
     .prefix = 1,
     .w = 1,
     .tuple = 16},
    {.name = "vmovdqu64",
     .form = as::Load,
     .map = 1,
     .opcode = 0x6f,
     .prefix = 2,
     .w = 1,
     .tuple = 64},
    {.name = "vmovdqu8",
     .form = as::Load,
     .map = 1,
     .opcode = 0x6f,
     .prefix = 3,
     .w = 0,
     .tuple = 64},
    {.name = "vmovdqu16",
     .form = as::Load,
     .map = 1,
     .opcode = 0x6f,
     .prefix = 3,
     .w = 1,
     .tuple = 64},
    {.name = "vmovdqu32",
     .form = as::Load,
     .map = 1,
     .opcode = 0x6f,
     .prefix = 2,
     .w = 0,
     .tuple = 64},
    {.name = "vmovdqa32",
     .form = as::Load,
     .map = 1,
     .opcode = 0x6f,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vmovdqa64",
     .form = as::Load,
     .map = 1,
     .opcode = 0x6f,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vmovntdqa",
     .form = as::Load,
     .map = 2,
     .opcode = 0x2a,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vmovups",
     .form = as::Load,
     .map = 1,
     .opcode = 0x10,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vmovupd",
     .form = as::Load,
     .map = 1,
     .opcode = 0x10,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vmovaps",
     .form = as::Load,
     .map = 1,
     .opcode = 0x28,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vmovapd",
     .form = as::Load,
     .map = 1,
     .opcode = 0x28,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vbroadcasti32x4",
     .form = as::Load,
     .map = 2,
     .opcode = 0x5a,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vpbroadcastb",
     .form = as::Load,
     .map = 2,
     .opcode = 0x78,
     .prefix = 1,
     .w = 0,
     .tuple = 1},
    {.name = "vpbroadcastw",
     .form = as::Load,
     .map = 2,
     .opcode = 0x79,
     .prefix = 1,
     .w = 0,
     .tuple = 2},
    {.name = "vbroadcastss",
     .form = as::Load,
     .map = 2,
     .opcode = 0x18,
     .prefix = 1,
     .w = 0,
     .tuple = 4},
    {.name = "vbroadcastsd",
     .form = as::Load,
     .map = 2,
     .opcode = 0x19,
     .prefix = 1,
     .w = 1,
     .tuple = 8,
     .least = 32},
    {.name = "vpbroadcastd",
     .form = as::Load,
     .map = 2,
     .opcode = 0x58,
     .prefix = 1,
     .w = 0,
     .tuple = 4},
    {.name = "vpbroadcastq",
     .form = as::Load,
     .map = 2,
     .opcode = 0x59,
     .prefix = 1,
     .w = 1,
     .tuple = 8},
    {.name = "vpermt2d",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x7e,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpermt2q",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x7e,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpermi2d",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x76,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpermi2q",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x76,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpunpcklbw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x60,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpunpckhbw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x68,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpunpcklwd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x61,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpunpckhwd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x69,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vunpcklps",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x14,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vunpckhps",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x15,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vunpcklpd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x14,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vunpckhpd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x15,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpavgb",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xe0,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpavgw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xe3,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsadbw",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xf6,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::Undecorated},
    {.name = "vpmuludq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xf4,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpmuldq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x28,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpermi2b",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x75,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpermi2w",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x75,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpermt2w",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x7d,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpermi2ps",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x77,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpermt2ps",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x7f,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpermt2pd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x7f,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpalignr",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x0f,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpshufhw",
     .form = as::UnaryImmediate,
     .map = 1,
     .opcode = 0x70,
     .prefix = 2,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpshuflw",
     .form = as::UnaryImmediate,
     .map = 1,
     .opcode = 0x70,
     .prefix = 3,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmovzxbd",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x31,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vpmovsxbd",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x21,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vpmovzxbq",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x32,
     .prefix = 1,
     .w = 0,
     .tuple = 8},
    {.name = "vpmovsxbq",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x22,
     .prefix = 1,
     .w = 0,
     .tuple = 8},
    {.name = "vpmovzxwq",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x34,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vpmovsxwq",
     .form = as::Widen,
     .map = 2,
     .opcode = 0x24,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vpmovqb",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x32,
     .prefix = 2,
     .w = 0,
     .tuple = 8},
    {.name = "vpmovswb",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x20,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovuswb",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x10,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovsdb",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x21,
     .prefix = 2,
     .w = 0,
     .tuple = 16},
    {.name = "vpmovusdb",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x11,
     .prefix = 2,
     .w = 0,
     .tuple = 16},
    {.name = "vpmovsqb",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x22,
     .prefix = 2,
     .w = 0,
     .tuple = 8},
    {.name = "vpmovusqb",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x12,
     .prefix = 2,
     .w = 0,
     .tuple = 8},
    {.name = "vpmovsdw",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x23,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovusdw",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x13,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovsqw",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x24,
     .prefix = 2,
     .w = 0,
     .tuple = 16},
    {.name = "vpmovusqw",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x14,
     .prefix = 2,
     .w = 0,
     .tuple = 16},
    {.name = "vpmovsqd",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x25,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vpmovusqd",
     .form = as::Narrow,
     .map = 2,
     .opcode = 0x15,
     .prefix = 2,
     .w = 0,
     .tuple = 32},
    {.name = "vpunpckldq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x62,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpunpckhdq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x6a,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpunpcklqdq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x6c,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpunpckhqdq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0x6d,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vshufps",
     .form = as::BinaryImmediate,
     .map = 1,
     .opcode = 0xc6,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vshufpd",
     .form = as::BinaryImmediate,
     .map = 1,
     .opcode = 0xc6,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpermt2b",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x7d,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpermb",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x8d,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpandq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xdb,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vporq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xeb,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpshufb",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x00,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpsrlw",
     .form = as::Shift,
     .map = 1,
     .opcode = 0x71,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vptestmb",
     .form = as::Test,
     .map = 2,
     .opcode = 0x26,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vptestmw",
     .form = as::Test,
     .map = 2,
     .opcode = 0x26,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpcmpeqb",
     .form = as::Test,
     .map = 1,
     .opcode = 0x74,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpcmpub",
     .form = as::Compare,
     .map = 3,
     .opcode = 0x3e,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpcmpb",
     .form = as::Compare,
     .map = 3,
     .opcode = 0x3f,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpcmpuw",
     .form = as::Compare,
     .map = 3,
     .opcode = 0x3e,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpcmpw",
     .form = as::Compare,
     .map = 3,
     .opcode = 0x3f,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpcmpud",
     .form = as::Compare,
     .map = 3,
     .opcode = 0x1e,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpcmpd",
     .form = as::Compare,
     .map = 3,
     .opcode = 0x1f,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpcmpuq",
     .form = as::Compare,
     .map = 3,
     .opcode = 0x1e,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpcmpq",
     .form = as::Compare,
     .map = 3,
     .opcode = 0x1f,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpmovb2m",
     .form = as::ToMask,
     .map = 2,
     .opcode = 0x29,
     .prefix = 2,
     .w = 0,
     .tuple = 64},
    {.name = "vpcmpeqw",
     .form = as::Test,
     .map = 1,
     .opcode = 0x75,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpcmpgtb",
     .form = as::Test,
     .map = 1,
     .opcode = 0x64,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpcmpgtw",
     .form = as::Test,
     .map = 1,
     .opcode = 0x65,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpcmpeqd",
     .form = as::Test,
     .map = 1,
     .opcode = 0x76,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpcmpgtd",
     .form = as::Test,
     .map = 1,
     .opcode = 0x66,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpmovm2b",
     .form = as::FromMask,
     .map = 2,
     .opcode = 0x28,
     .prefix = 2,
     .w = 0,
     .tuple = 64},
    {.name = "vpmovm2w",
     .form = as::FromMask,
     .map = 2,
     .opcode = 0x28,
     .prefix = 2,
     .w = 1,
     .tuple = 64},
    {.name = "vpmovm2d",
     .form = as::FromMask,
     .map = 2,
     .opcode = 0x38,
     .prefix = 2,
     .w = 0,
     .tuple = 64},
    {.name = "vpmovm2q",
     .form = as::FromMask,
     .map = 2,
     .opcode = 0x38,
     .prefix = 2,
     .w = 1,
     .tuple = 64},
    {.name = "vcmpps",
     .form = as::Compare,
     .map = 1,
     .opcode = 0xc2,
     .prefix = 0,
     .w = 0,
     .tuple = 64},
    {.name = "vcmppd",
     .form = as::Compare,
     .map = 1,
     .opcode = 0xc2,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vaesenc",
     .form = as::Binary,
     .map = 2,
     .opcode = 0xdc,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::Undecorated},
    {.name = "vaesenclast",
     .form = as::Binary,
     .map = 2,
     .opcode = 0xdd,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::Undecorated},
    {.name = "vaesdec",
     .form = as::Binary,
     .map = 2,
     .opcode = 0xde,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::Undecorated},
    {.name = "vaesdeclast",
     .form = as::Binary,
     .map = 2,
     .opcode = 0xdf,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::Undecorated},
    {.name = "vpandnd",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xdf,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpandnq",
     .form = as::Binary,
     .map = 1,
     .opcode = 0xdf,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpcompressb",
     .form = as::Compress,
     .map = 2,
     .opcode = 0x63,
     .prefix = 1,
     .w = 0,
     .tuple = 1},
    {.name = "vpcompressw",
     .form = as::Compress,
     .map = 2,
     .opcode = 0x63,
     .prefix = 1,
     .w = 1,
     .tuple = 2},
    {.name = "vpcompressd",
     .form = as::Compress,
     .map = 2,
     .opcode = 0x8b,
     .prefix = 1,
     .w = 0,
     .tuple = 4},
    {.name = "vpcompressq",
     .form = as::Compress,
     .map = 2,
     .opcode = 0x8b,
     .prefix = 1,
     .w = 1,
     .tuple = 8},
    {.name = "vpexpandb",
     .form = as::Expand,
     .map = 2,
     .opcode = 0x62,
     .prefix = 1,
     .w = 0,
     .tuple = 1,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpexpandw",
     .form = as::Expand,
     .map = 2,
     .opcode = 0x62,
     .prefix = 1,
     .w = 1,
     .tuple = 2,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpexpandd",
     .form = as::Expand,
     .map = 2,
     .opcode = 0x89,
     .prefix = 1,
     .w = 0,
     .tuple = 4,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpexpandq",
     .form = as::Expand,
     .map = 2,
     .opcode = 0x89,
     .prefix = 1,
     .w = 1,
     .tuple = 8,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpmovw2m",
     .form = as::ToMask,
     .map = 2,
     .opcode = 0x29,
     .prefix = 2,
     .w = 1,
     .tuple = 64},
    {.name = "vpmovd2m",
     .form = as::ToMask,
     .map = 2,
     .opcode = 0x39,
     .prefix = 2,
     .w = 0,
     .tuple = 64},
    {.name = "vpmovq2m",
     .form = as::ToMask,
     .map = 2,
     .opcode = 0x39,
     .prefix = 2,
     .w = 1,
     .tuple = 64},
    {.name = "vpmultishiftqb",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x83,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpshldw",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x70,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpshldd",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x71,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpshldq",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x71,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpshrdw",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x72,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::MaskOnly},
    {.name = "vpshrdd",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x73,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpshrdq",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x73,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpternlogd",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x25,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpternlogq",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x25,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpclmulqdq",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x44,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .decorations = as::X64EvexDecorations::Undecorated},
    {.name = "valignd",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x03,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "valignq",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x03,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vshuff32x4",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x23,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .least = 32},
    {.name = "vshuff64x2",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x23,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .least = 32},
    {.name = "vshufi32x4",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x43,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .least = 32},
    {.name = "vshufi64x2",
     .form = as::BinaryImmediate,
     .map = 3,
     .opcode = 0x43,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .least = 32},
    {.name = "vpsrlvd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x45,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpsrlvq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x45,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpsllvd",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x47,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vpsllvq",
     .form = as::Binary,
     .map = 2,
     .opcode = 0x47,
     .prefix = 1,
     .w = 1,
     .tuple = 64},
    {.name = "vpsrldq",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x73,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .digit = 3,
     .decorations = as::X64EvexDecorations::Undecorated},
    {.name = "vpslldq",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x73,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .digit = 7,
     .decorations = as::X64EvexDecorations::Undecorated},
    {.name = "vpshufd",
     .form = as::UnaryImmediate,
     .map = 1,
     .opcode = 0x70,
     .prefix = 1,
     .w = 0,
     .tuple = 64},
    {.name = "vinsertf32x4",
     .form = as::Insert,
     .map = 3,
     .opcode = 0x18,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vextractf32x4",
     .form = as::Extract,
     .map = 3,
     .opcode = 0x19,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vinsertf64x2",
     .form = as::Insert,
     .map = 3,
     .opcode = 0x18,
     .prefix = 1,
     .w = 1,
     .tuple = 16},
    {.name = "vextractf64x2",
     .form = as::Extract,
     .map = 3,
     .opcode = 0x19,
     .prefix = 1,
     .w = 1,
     .tuple = 16},
    {.name = "vinsertf32x8",
     .form = as::Insert,
     .map = 3,
     .opcode = 0x1a,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vextractf32x8",
     .form = as::Extract,
     .map = 3,
     .opcode = 0x1b,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vinsertf64x4",
     .form = as::Insert,
     .map = 3,
     .opcode = 0x1a,
     .prefix = 1,
     .w = 1,
     .tuple = 32},
    {.name = "vextractf64x4",
     .form = as::Extract,
     .map = 3,
     .opcode = 0x1b,
     .prefix = 1,
     .w = 1,
     .tuple = 32},
    {.name = "vinserti32x4",
     .form = as::Insert,
     .map = 3,
     .opcode = 0x38,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vextracti32x4",
     .form = as::Extract,
     .map = 3,
     .opcode = 0x39,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vinserti64x2",
     .form = as::Insert,
     .map = 3,
     .opcode = 0x38,
     .prefix = 1,
     .w = 1,
     .tuple = 16},
    {.name = "vextracti64x2",
     .form = as::Extract,
     .map = 3,
     .opcode = 0x39,
     .prefix = 1,
     .w = 1,
     .tuple = 16},
    {.name = "vinserti32x8",
     .form = as::Insert,
     .map = 3,
     .opcode = 0x3a,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vextracti32x8",
     .form = as::Extract,
     .map = 3,
     .opcode = 0x3b,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vinserti64x4",
     .form = as::Insert,
     .map = 3,
     .opcode = 0x3a,
     .prefix = 1,
     .w = 1,
     .tuple = 32},
    {.name = "vextracti64x4",
     .form = as::Extract,
     .map = 3,
     .opcode = 0x3b,
     .prefix = 1,
     .w = 1,
     .tuple = 32},
    {.name = "vbroadcastf32x4",
     .form = as::Load,
     .map = 2,
     .opcode = 0x1a,
     .prefix = 1,
     .w = 0,
     .tuple = 16},
    {.name = "vbroadcastf64x2",
     .form = as::Load,
     .map = 2,
     .opcode = 0x1a,
     .prefix = 1,
     .w = 1,
     .tuple = 16},
    {.name = "vbroadcasti64x2",
     .form = as::Load,
     .map = 2,
     .opcode = 0x5a,
     .prefix = 1,
     .w = 1,
     .tuple = 16},
    {.name = "vbroadcasti32x8",
     .form = as::Load,
     .map = 2,
     .opcode = 0x5b,
     .prefix = 1,
     .w = 0,
     .tuple = 32},
    {.name = "vbroadcasti64x4",
     .form = as::Load,
     .map = 2,
     .opcode = 0x5b,
     .prefix = 1,
     .w = 1,
     .tuple = 32},
    {.name = "vpsraq",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x72,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .digit = 4},
    {.name = "vprold",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x72,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .digit = 1},
    {.name = "vprolq",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x72,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .digit = 1},
    {.name = "vprord",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x72,
     .prefix = 1,
     .w = 0,
     .tuple = 64,
     .digit = 0},
    {.name = "vprorq",
     .form = as::MoveShift,
     .map = 1,
     .opcode = 0x72,
     .prefix = 1,
     .w = 1,
     .tuple = 64,
     .digit = 0},
    {.name = "vpsraq",
     .form = as::CountShift,
     .map = 1,
     .opcode = 0xe2,
     .prefix = 1,
     .w = 1,
     .tuple = 16},
});

static bool x64_is_mask(const as::XOp *o)
{
    return o->kind == as::XkReg && o->cls == as::XrMask;
}

/* the operands of one form into f; false: not this form's */
static bool x64_evex_operands(as::Context *a, const struct X64Evex *in,
                              as::XOp *o, int n, as::XForm *f)
{
    int form = in->form;
    int immediate = form == as::Shift || form == as::Compare ||
                    form == as::MoveShift || form == as::BinaryImmediate ||
                    form == as::UnaryImmediate || form == as::Insert ||
                    form == as::Extract;
    int count = 2 + immediate;

    if (form == as::Binary || form == as::Test || form == as::Compare ||
        form == as::CountShift || form == as::BinaryImmediate ||
        form == as::Insert)
        count++;
    if (n != count)
        return false;
    if (immediate) {
        int64_t value = 0;

        if (o->kind != as::XkImm || !as::isconst(a, &o->v, &value))
            return false;
        f->isz = 1;
        f->imm = value;
    }
    as::XOp *rm = &o[immediate], *dst = &o[n - 1], *source = nullptr,
            *wide = dst;

    if (count - immediate == 3)
        source = &o[immediate + 1];
    switch (form) {
    case as::Test:
    case as::Compare:
        wide = source;
        break;
    case as::ToMask:
    case as::Extract:
    case as::Narrow:
    case as::NarrowFrom:
    case as::Compress:
    case as::VectorStore:
        wide = rm;
        break;
    default:
        break;
    }
    if (!x64_is_vector(wide))
        return false;
    int bytes = wide->size;

    if (bytes < in->least ||
        (in->decorations == as::X64EvexDecorations::Undecorated &&
         (dst->mask || dst->zero)))
        return false;
    if (bytes == 32)
        f->evex_length = 1;
    if (bytes == 64)
        f->evex_length = 2;
    if (in->tuple == 64)
        f->tuple = bytes;
    /* {1toN}: one element read and copied to every lane, EVEX.b, disp8 in
       units of the element (W picks dword or qword) */
    if (rm->broadcast) {
        int element = 4;

        if (in->w)
            element = 8;
        if (in->decorations != as::X64EvexDecorations::MaskAndBroadcast ||
            in->tuple != 64 || form == as::Load || form == as::VectorStore ||
            rm->broadcast * element != bytes ||
            (rm->written && rm->written != element))
            return false;
        f->tuple = element;
        f->broadcast = 1;
    }
    for (const auto &xop : common::vspan(o, n))
        if (xop.broadcast && &xop != rm)
            return false;
    if (source && !x64_is_plain_vector(source, bytes))
        return false;
    f->mask = dst->mask;
    f->zero = dst->zero;
    f->reg = dst->reg;
    f->rm = rm;
    if (source)
        f->vvvv = source->reg;

    switch (form) {
    case as::VectorStore:
        if (dst->kind != as::XkMem && dst->kind != as::XkExpr)
            return false;
        if (dst->kind == as::XkExpr)
            dst->kind = as::XkMem;
        f->reg = rm->reg;
        f->rm = dst;
        return !dst->zero && !rm->mask;
    case as::Narrow:
        if (rm->mask)
            return false;
        f->tuple = bytes * in->tuple / 64;
        f->reg = rm->reg;
        f->rm = dst;
        if (dst->kind == as::XkExpr)
            dst->kind = as::XkMem;
        if (dst->kind == as::XkMem)
            return !dst->zero;
        return x64_is_vector(dst) && dst->size == std::max(f->tuple, 16);
    case as::Compress:
        if (rm->mask)
            return false;
        f->tuple = in->tuple;
        f->reg = rm->reg;
        f->rm = dst;
        if (dst->kind == as::XkExpr)
            dst->kind = as::XkMem;
        if (dst->kind == as::XkMem)
            return !dst->zero;
        return x64_is_vector(dst) && dst->size == bytes;
    case as::Extract:
        if (rm->mask || bytes <= in->tuple)
            return false;
        f->reg = rm->reg;
        f->rm = dst;
        if (dst->kind == as::XkExpr)
            dst->kind = as::XkMem;
        if (dst->kind == as::XkMem)
            return !dst->zero;
        return x64_is_vector(dst) && dst->size == in->tuple;
    default:
        break;
    }
    if (form == as::Test || form == as::Compare || form == as::ToMask) {
        if (!x64_is_mask(dst) || dst->zero)
            return false;
    } else if (form == as::NarrowFrom) {
        if (!x64_is_vector(dst) || dst->size * 2 != bytes)
            return false;
    } else if (!x64_is_vector(dst) || dst->size != bytes)
        return false;
    switch (form) {
    case as::FromMask:
        return x64_is_mask(rm) && !rm->mask;
    case as::ToMask:
        return x64_is_plain_vector(rm, bytes);
    case as::Broadcast:
        return x64_is_plain_vector(rm, 16);
    case as::BroadcastGeneral:
        /* b, w and d take a 32-bit register, q a 64-bit one */
        if (in->w)
            return rm->kind == as::XkReg && rm->cls == as::XrGpr &&
                   rm->size == 8;
        return rm->kind == as::XkReg && rm->cls == as::XrGpr && rm->size == 4;
    case as::CountShift:
        return x64_vector_or_memory(rm, 16);
    case as::Widen:
        f->tuple = bytes * in->tuple / 64;
        return x64_vector_or_memory(rm, std::max(f->tuple, 16));
    case as::NarrowFrom:
    case as::Expand:
        return x64_vector_or_memory(rm, bytes);
    case as::Insert:
        return bytes > in->tuple && x64_vector_or_memory(rm, in->tuple);
    case as::Load:
        /* a broadcast from memory */
        if (in->tuple != 64) {
            if (rm->kind == as::XkExpr)
                rm->kind = as::XkMem;
            return rm->kind == as::XkMem && !rm->mask && bytes > in->tuple;
        }
        return x64_vector_or_memory(rm, bytes);
    case as::Shift:
        f->reg = 2, f->vvvv = dst->reg;
        break;
    case as::MoveShift: /* $imm, src, dst: dst in vvvv */
        f->reg = in->digit, f->vvvv = dst->reg;
        break;
    default:
        break;
    }
    return x64_vector_or_memory(rm, bytes);
}

/* The VEX mask register instructions.  A size letter b, w, d or q picks the
 * prefix and W: 66.W0, np.W0, 66.W1, np.W1. */
static bool x64_mask_size(char letter, as::XForm *f)
{
    switch (letter) {
    case 'b':
        f->opsz16 = 1;
        return true;
    case 'w':
        return true;
    case 'd':
        f->opsz16 = 1, f->w = 1;
        return true;
    case 'q':
        f->w = 1;
        return true;
    default:
        return false;
    }
}

static bool x64_is_plain_mask(const as::XOp *o)
{
    return x64_is_mask(o) && !o->mask && !o->zero;
}

/* kmov: k or memory to k (90), k to memory (91), general register to k (92)
 * and back (93) */
static int x64_mask_move(as::Context *a, char letter, as::XOp *o)
{
    std::array<uint8_t, 2> opcode = {0x0f, 0x90};
    auto f = as::XForm{.op = opcode.data(), .nop = 2, .vex = 1};
    as::XOp *source = &o[0], *to = &o[1];

    if (!x64_mask_size(letter, &f))
        return as::error_report(a, "invalid instruction mnemonic");
    bool general = (source->kind == as::XkReg && source->cls == as::XrGpr) ||
                   (to->kind == as::XkReg && to->cls == as::XrGpr);

    if (general) {
        /* d and q move through f2, b through 66, w with no prefix */
        if (letter == 'd' || letter == 'q') {
            f.opsz16 = 0;
            f.rep = 0xf2;
            f.w = letter == 'q';
        }
        opcode[1] = 0x92;
        if (to->kind == as::XkReg && to->cls == as::XrGpr)
            opcode[1] = 0x93;
        as::XOp *reg = source;

        if (opcode[1] == 0x93)
            reg = to;
        else if (!x64_is_plain_mask(to))
            return as::error_report(a, "invalid operand for instruction");
        if (opcode[1] == 0x93 && !x64_is_plain_mask(source))
            return as::error_report(a, "invalid operand for instruction");
        int size = 4;
        if (letter == 'q')
            size = 8;
        if (reg->size != size)
            return as::x64_operands_refused(a);
        f.reg = to->reg;
        f.rm = source;
        return as::x64_emit(a, &f);
    }
    if (source->kind == as::XkExpr)
        source->kind = as::XkMem;
    if (to->kind == as::XkExpr)
        to->kind = as::XkMem;
    if (x64_is_plain_mask(to) &&
        (source->kind == as::XkMem || x64_is_plain_mask(source))) {
        f.reg = to->reg;
        f.rm = source;
        return as::x64_emit(a, &f);
    }
    if (x64_is_plain_mask(source) && to->kind == as::XkMem) {
        opcode[1] = 0x91;
        f.reg = source->reg;
        f.rm = to;
        return as::x64_emit(a, &f);
    }
    return as::error_report(a, "invalid operand for instruction");
}

/* kshiftl and kshiftr: imm8, mask, mask, with the size in the opcode and W */
static int x64_mask_shift(as::Context *a, const char *mn, as::XOp *o, int n)
{
    struct Shift {
        const char *name;
        uint8_t opcode, w;
    };
    static constexpr auto shifts = std::to_array<Shift>({
        {.name = "kshiftrb", .opcode = 0x30, .w = 0},
        {.name = "kshiftrw", .opcode = 0x30, .w = 1},
        {.name = "kshiftrd", .opcode = 0x31, .w = 0},
        {.name = "kshiftrq", .opcode = 0x31, .w = 1},
        {.name = "kshiftlb", .opcode = 0x32, .w = 0},
        {.name = "kshiftlw", .opcode = 0x32, .w = 1},
        {.name = "kshiftld", .opcode = 0x33, .w = 0},
        {.name = "kshiftlq", .opcode = 0x33, .w = 1},
    });
    for (const auto &shift : shifts) {
        if (strcmp(mn, shift.name))
            continue;
        if (n != 3)
            return as::error_report(a, "invalid operand count");
        if (o[0].kind != as::XkImm || !x64_is_plain_mask(&o[1]) ||
            !x64_is_plain_mask(&o[2]))
            return as::error_report(a, "invalid operand for instruction");
        const std::array<uint8_t, 3> opcode = {0x0f, 0x3a, shift.opcode};
        int64_t count = 0;
        as::XForm f = {.w = shift.w,
                       .opsz16 = 1,
                       .op = opcode.data(),
                       .nop = 3,
                       .reg = o[2].reg,
                       .rm = &o[1],
                       .isz = 1,
                       .vex = 1};
        as::x64_imm(a, &o[0], &f, &count);
        f.imm = count;
        return as::x64_emit(a, &f);
    }
    return as::X64Next;
}

static int x64_mask_instruction(as::Context *a, const char *mn, as::XOp *o,
                                int n)
{
    struct Instruction {
        const char *name;
        uint8_t opcode, operands;
    };
    static const auto instructions = std::to_array<Instruction>({
        {.name = "kand", .opcode = 0x41, .operands = 3},
        {.name = "kandn", .opcode = 0x42, .operands = 3},
        {.name = "kor", .opcode = 0x45, .operands = 3},
        {.name = "kxnor", .opcode = 0x46, .operands = 3},
        {.name = "kxor", .opcode = 0x47, .operands = 3},
        {.name = "kadd", .opcode = 0x4a, .operands = 3},
        {.name = "knot", .opcode = 0x44, .operands = 2},
        {.name = "kortest", .opcode = 0x98, .operands = 2},
        {.name = "ktest", .opcode = 0x99, .operands = 2},
    });
    struct Unpack {
        const char *name;
        char size;
    };
    static const auto unpacks =
        std::to_array<Unpack>({{.name = "kunpckbw", .size = 'b'},
                               {.name = "kunpckwd", .size = 'w'},
                               {.name = "kunpckdq", .size = 'q'}});
    size_t length = strlen(mn);

    if (*mn != 'k' || length < 4)
        return as::X64Next;
    if (n == 2 && length == 5 && !strncmp(mn, "kmov", 4))
        return x64_mask_move(a, mn[4], o);
    if (int shifted = x64_mask_shift(a, mn, o, n); shifted != as::X64Next)
        return shifted;
    std::array<uint8_t, 2> opcode = {0x0f, 0};
    auto f = as::XForm{.op = opcode.data(), .nop = 2, .vex = 1};
    int operands = 0;

    for (const auto &unpack : unpacks)
        if (!strcmp(mn, unpack.name)) {
            opcode[1] = 0x4b;
            operands = 3;
            x64_mask_size(unpack.size, &f);
        }
    for (const auto &in : instructions) {
        size_t stem = strlen(in.name);

        if (length == stem + 1 && !strncmp(mn, in.name, stem) &&
            x64_mask_size(mn[stem], &f)) {
            opcode[1] = in.opcode;
            operands = in.operands;
        }
    }
    if (!operands)
        return as::X64Next;
    if (n != operands)
        return as::error_report(a, "invalid operand count");
    for (const auto &xop : common::vspan(o, n))
        if (!x64_is_plain_mask(&xop))
            return as::error_report(a, "invalid operand for instruction");
    f.rm = &o[0];
    f.reg = o[n - 1].reg;
    if (operands == 3) {
        f.vvvv = o[1].reg;
        f.vl = 1;
    }
    return as::x64_emit(a, &f);
}

/* the gathers: vpgatherdd, vgatherdps (dwords), vpgatherdq, vgatherdpd
   (qwords) with a vector index.  VEX: mask, vsib, dst; EVEX: vsib, dst{k} */
static int x64_gather(as::Context *a, const char *mn, as::XOp *o, int nops)
{
    struct Gather {
        const char *n;
        uint8_t op, w;
    };
    static const auto gathers =
        std::to_array<Gather>({{.n = "vpgatherdd", .op = 0x90, .w = 0},
                               {.n = "vgatherdps", .op = 0x92, .w = 0},
                               {.n = "vpgatherdq", .op = 0x90, .w = 1},
                               {.n = "vgatherdpd", .op = 0x92, .w = 1}});
    auto vector_register = [](const as::XOp *r) {
        return r->kind == as::XkReg &&
               (r->cls == as::XrXmm || r->cls == as::XrZmm);
    };
    for (const auto &gather : gathers) {
        if (strcmp(mn, gather.n))
            continue;
        as::XOp *mem = nullptr, *gdst = nullptr, *mask = nullptr;

        if (nops == 3) {
            mask = &o[0], mem = &o[1], gdst = &o[2];
        } else if (nops == 2) {
            mem = &o[0], gdst = &o[1];
        } else {
            return as::error_report(a, "invalid operand for instruction");
        }
        if (mem->kind == as::XkExpr)
            mem->kind = as::XkMem;
        if (mem->kind != as::XkMem || !mem->vsib || !vector_register(gdst) ||
            (mask && !vector_register(mask)))
            return as::error_report(a, "invalid operand for instruction");
        std::array<uint8_t, 3> ops = {0x0f, 0x38, gather.op};
        auto f = as::XForm{.w = gather.w,
                           .opsz16 = 1,
                           .op = ops.data(),
                           .nop = 3,
                           .reg = gdst->reg,
                           .rm = mem,
                           .vex = 1};

        if (mask) {
            f.vvvv = mask->reg;
            f.vl = gdst->size == 32;
        } else {
            f.mask = gdst->mask;
            f.tuple = 4;
            if (gather.w)
                f.tuple = 8;
            if (gdst->size == 32)
                f.evex_length = 1;
            if (gdst->size == 64)
                f.evex_length = 2;
        }
        return as::x64_emit(a, &f);
    }
    return as::X64Next;
}

/* vmovd and vmovq between a general register or memory and an xmm register,
   vmovq between two (AVX512F, with xmm16-xmm31) */
static int x64_evex_word_move(as::Context *a, const char *mn, as::XOp *o, int n)
{
    if (n != 2 || (strcmp(mn, "vmovd") && strcmp(mn, "vmovq")))
        return as::X64Next;
    as::XOp *x = &o[1], *other = &o[0];
    uint8_t opcode = 0x6e;
    uint16_t prefix = 0;
    if (!x64_is_plain_vector(x, 16)) {
        std::swap(x, other);
        opcode = 0x7e;
    }
    if (other->kind == as::XkExpr)
        other->kind = as::XkMem;
    /* (MC: vmovd of a 64-bit register is vmovq) */
    const bool q =
        mn[4] == 'q' || (other->kind == as::XkReg && other->cls == as::XrGpr &&
                         other->size == 8);
    int width = 4;
    if (q)
        width = 8;
    const bool general = other->kind == as::XkReg && other->cls == as::XrGpr &&
                         other->size == width;
    const bool vector = q && x64_is_plain_vector(other, 16);
    if (!x64_is_plain_vector(x, 16) || other->mask ||
        (other->kind != as::XkMem && !general && !vector))
        return as::error_report(a, "unsupported operands for '%s'", mn);
    if (q && !general) { /* f3 0f 7e to a register, 66 0f d6 to memory */
        if (opcode == 0x7e) {
            opcode = 0xd6;
        } else {
            opcode = 0x7e;
            prefix = 0xf3;
        }
    }
    const std::array<uint8_t, 2> bytes = {0x0f, opcode};
    return as::x64_emit_form(a, as::XForm{.w = q,
                                          .opsz16 = !prefix,
                                          .rep = prefix,
                                          .op = bytes.data(),
                                          .nop = 2,
                                          .reg = x->reg,
                                          .rm = other,
                                          .tuple = width,
                                          .vex = 1});
}

/* vpinsr{b,w,d,q} $lane, r/m, xmm, xmm and vpextr{b,w,d,q} $lane, xmm, r/m with
   xmm16-xmm31 (AVX512BW, AVX512DQ) */
static int x64_evex_lane_move(as::Context *a, const char *mn, as::XOp *o, int n)
{
    const bool inserts = !strncmp(mn, "vpinsr", 6);
    if ((!inserts && strncmp(mn, "vpextr", 6)) || !mn[6] || mn[7])
        return as::X64Next;
    const char element = mn[6];
    if (n != 3 + int{inserts} || o[0].kind != as::XkImm)
        return as::x64_operands_refused(a);
    as::XOp *general = &o[2];
    const as::XOp *vector = &o[1];
    if (inserts)
        general = &o[1], vector = &o[3];
    int width = 4; /* the general register's */
    if (element == 'q')
        width = 8;
    /* (a 64-bit register for a byte or a word is its 32-bit one, MC) */
    const bool is_narrow = element == 'b' || element == 'w';
    if (!x64_is_plain_vector(vector, 16) ||
        (inserts && !x64_is_plain_vector(&o[2], 16)) || vector->mask ||
        (!as::x64_general_or_memory(general, width) &&
         (!is_narrow || !as::x64_is_general(general, 8))))
        return as::x64_operands_refused(a);

    std::array<uint8_t, 3> bytes = {0x0f, 0x3a, 0};
    auto f = as::XForm{.w = element == 'q',
                       .opsz16 = 1,
                       .op = bytes.data(),
                       .nop = 3,
                       .reg = vector->reg,
                       .rm = general,
                       .isz = 1,
                       .tuple = width,
                       .vex = 1};
    if (inserts)
        f.vvvv = o[2].reg;
    switch (element) {
    case 'b':
        bytes[2] = inserts ? 0x20 : 0x14;
        f.tuple = 1;
        break;
    case 'w':
        bytes[2] = 0x15;
        f.tuple = 2;
        if (inserts) {
            bytes[1] = 0xc4, f.nop = 2;
        } else if (general->kind ==
                   as::XkReg) { /* (the older form is shorter) */
            bytes[1] = 0xc5, f.nop = 2;
            f.reg = general->reg;
            f.rm = vector;
        }
        break;
    case 'd':
    case 'q':
        bytes[2] = inserts ? 0x22 : 0x16;
        break;
    default:
        return as::X64Next;
    }
    int64_t lane = 0;
    as::x64_imm(a, &o[0], &f, &lane);
    f.imm = lane;
    return as::x64_emit(a, &f);
}

/* the instruction `in` of these operands; X64Next when they are not its form's */
static int x64_evex_row(as::Context *a, const struct X64Evex &in, as::XOp *o,
                        int n)
{
    auto bytes = std::to_array<uint8_t>({0x0f, 0x38, in.opcode});
    auto f = as::XForm{.w = in.w,
                       .opsz16 = in.prefix == 1,
                       .op = bytes.data(),
                       .nop = 3,
                       .tuple = in.tuple,
                       .vex = 1};

    if (in.map == 3)
        bytes[1] = 0x3a;
    if (in.map == 1)
        bytes[1] = in.opcode, f.nop = 2;
    if (in.prefix == 2)
        f.rep = 0xf3;
    if (in.prefix == 3)
        f.rep = 0xf2;
    if (!x64_evex_operands(a, &in, o, n, &f))
        return as::X64Next;
    return as::x64_emit(a, &f);
}

/* the EVEX table's instruction mn for these operands */
static int x64_evex_table(as::Context *a, const char *mn, as::XOp *o, int n)
{
    X64Fused fused = {};

    if (x64_fused_name(mn, &fused) && !fused.is_scalar) {
        const int emitted = x64_evex_row(a,
                                         X64Evex{.name = mn,
                                                 .form = as::Binary,
                                                 .map = 2,
                                                 .opcode = fused.opcode,
                                                 .prefix = 1,
                                                 .w = fused.is_double,
                                                 .tuple = 64},
                                         o, n);
        if (emitted != as::X64Next)
            return emitted;
    }
    for (const struct X64Evex &in : x64_evex_instructions) {
        if (strcmp(mn, in.name))
            continue;
        /* one mnemonic, several forms: take the one the operands have */
        const int emitted = x64_evex_row(a, in, o, n);
        if (emitted != as::X64Next)
            return emitted;
    }
    return as::error_report(a, "unsupported operands for '%s'", mn);
}

/* MC's aliases vpcmp{eq,lt,le,neq,nlt,nle}{b,ub,w,uw,d,ud,q,uq}: vpcmp{,u}
   {b,w,d,q} with the predicate as its immediate (BLAKE3's vpcmpltud).
   vpcmpeq{b,w,d,q} are instructions of their own (TEST); X64_NEXT for a
   mnemonic that is none of these */
static int x64_compare_alias(as::Context *a, const char *mn, as::XOp *o, int n)
{
    struct Predicate {
        const char *name;
        uint8_t predicate;
    };
    static const auto predicates =
        std::to_array<Predicate>({{.name = "neq", .predicate = 4},
                                  {.name = "nlt", .predicate = 5},
                                  {.name = "nle", .predicate = 6},
                                  {.name = "eq", .predicate = 0},
                                  {.name = "lt", .predicate = 1},
                                  {.name = "le", .predicate = 2}});
    static const auto elements = std::to_array<const char *const>(
        {"ub", "uw", "ud", "uq", "b", "w", "d", "q"});
    if (strncmp(mn, "vpcmp", 5) || n != 3)
        return as::X64Next;
    const char *rest = mn + 5;
    for (auto p : predicates) {
        size_t length = strlen(p.name);
        if (strncmp(rest, p.name, length))
            continue;
        for (const char *element : elements) {
            if (strcmp(rest + length, element))
                continue;
            /* (vpcmpeqd and its kin are the TEST instructions) */
            if (!p.predicate && element[0] != 'u')
                return as::X64Next;
            std::array<char, 16> name{};
            snprintf(name.data(), sizeof name, "vpcmp%s", element);
            std::array<as::XOp, 4> operands = {};
            operands[0].kind = as::XkImm;
            operands[0].v.c = p.predicate;
            for (int i = 0; i < n; i++)
                operands[static_cast<size_t>(i + 1)] = o[i];
            return x64_evex_table(a, name.data(), operands.data(), n + 1);
        }
    }
    return as::X64Next;
}

int x64_i_avx512(as::Context *a, char *mn, as::XOp *o, int n)
{
    int mask = x64_mask_instruction(a, mn, o, n);

    if (mask != as::X64Next)
        return mask;
    mask = as::x64_i_tile(a, mn, o, n); /* (a tile's row to a zmm register) */
    if (mask != as::X64Next)
        return mask;
    mask = x64_gather(a, mn, o, n);
    if (mask != as::X64Next)
        return mask;
    mask = x64_compare_alias(a, mn, o, n);
    if (mask != as::X64Next)
        return mask;
    mask = x64_evex_word_move(a, mn, o, n);
    if (mask != as::X64Next)
        return mask;
    mask = x64_evex_lane_move(a, mn, o, n);
    if (mask != as::X64Next)
        return mask;
    return x64_evex_table(a, mn, o, n);
}

} // namespace as

} // extern "C++"
