/* sse.c: x86-64 assembler, the SSE families: x64_i_sse (SSE and SSE2 scalar and packed floating
 * point and conversions), x64_i_sse4 (SSSE3 through SSE4, AES-NI, PCLMUL, SHA, CRC32, FS/GS base:
 * the 0f 38 and 0f 3a opcode maps) and x64_i_ssepk (SSE2 packed integer forms and more SSE).
 *
 * Each returns X64_NEXT for a mnemonic that is not theirs; the order in which asm.c tries the
 * families is in x64.cppm (AVX sits between x64_i_sse and x64_i_sse4).  Most instructions are table
 * rows of mnemonic, mandatory prefix, opcode and operand shape, encoded through x64_emit.  The
 * bytes equal LLVM MC's (src/scripts/vas-enc.py); a bad operand shape fails the assembly through
 * as_error_report. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module as;

import :internal;
import :x64;

extern "C++" {

namespace as
{

int x64_i_sse(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- SSE ---- */
    {
        struct Row {
            const char *n;
            uint8_t pfx, op;
        };
        static const auto sse = std::to_array<Row>({
            {.n = "addss", .pfx = 0xf3, .op = 0x58},
            {.n = "addsd", .pfx = 0xf2, .op = 0x58},
            {.n = "subss", .pfx = 0xf3, .op = 0x5c},
            {.n = "subsd", .pfx = 0xf2, .op = 0x5c},
            {.n = "mulss", .pfx = 0xf3, .op = 0x59},
            {.n = "mulsd", .pfx = 0xf2, .op = 0x59},
            {.n = "divss", .pfx = 0xf3, .op = 0x5e},
            {.n = "divsd", .pfx = 0xf2, .op = 0x5e},
            {.n = "sqrtss", .pfx = 0xf3, .op = 0x51},
            {.n = "sqrtsd", .pfx = 0xf2, .op = 0x51},
            {.n = "rcpss", .pfx = 0xf3, .op = 0x53},
            {.n = "rsqrtss", .pfx = 0xf3, .op = 0x52},
            {.n = "minss", .pfx = 0xf3, .op = 0x5d},
            {.n = "minsd", .pfx = 0xf2, .op = 0x5d},
            {.n = "maxss", .pfx = 0xf3, .op = 0x5f},
            {.n = "maxsd", .pfx = 0xf2, .op = 0x5f},
            {.n = "xorps", .pfx = 0, .op = 0x57},
            {.n = "xorpd", .pfx = 0x66, .op = 0x57},
            {.n = "andps", .pfx = 0, .op = 0x54},
            {.n = "andpd", .pfx = 0x66, .op = 0x54},
            {.n = "orps", .pfx = 0, .op = 0x56},
            {.n = "andnps", .pfx = 0, .op = 0x55},
            {.n = "ucomiss", .pfx = 0, .op = 0x2e},
            {.n = "ucomisd", .pfx = 0x66, .op = 0x2e},
            {.n = "comiss", .pfx = 0, .op = 0x2f},
            {.n = "comisd", .pfx = 0x66, .op = 0x2f},
            {.n = "cvtss2sd", .pfx = 0xf3, .op = 0x5a},
            {.n = "cvtsd2ss", .pfx = 0xf2, .op = 0x5a},
            {.n = "unpcklps", .pfx = 0, .op = 0x14},
            {.n = "unpcklpd", .pfx = 0x66, .op = 0x14},
            {.n = "pxor", .pfx = 0x66, .op = 0xef},
            {.n = "addps", .pfx = 0, .op = 0x58},
            {.n = "mulps", .pfx = 0, .op = 0x59},
            {.n = "subps", .pfx = 0, .op = 0x5c},
            {.n = "divps", .pfx = 0, .op = 0x5e},
        });

        if (nops == 2 && o[1].kind == as::XkReg && o[1].cls == as::XrXmm)
            for (auto entry : sse)
                if (!strcmp(mn, entry.n)) {
                    if (!as::x64_sse_or_memory(a, &o[0], as::XrXmm))
                        return as::x64_operands_refused(a);
                    return as::x64_sse(a, entry.pfx, entry.op, 0, o[1].reg,
                                       &o[0]);
                }
        if (nops == 2 && (o[0].cls == as::XrMm || o[1].cls == as::XrMm)) {
            int dst = o[1].kind == as::XkReg && o[1].cls == as::XrMm;
            int selected = 0;
            if (dst) {
                selected = 0;
            } else {
                selected = 1;
            }
            as::XOp *rm = &o[selected];
            int selected_2 = 0;
            if (dst) {
                selected_2 = 1;
            } else {
                selected_2 = 0;
            }
            int reg = o[selected_2].reg;
            if (rm->kind == as::XkExpr)
                rm->kind = as::XkMem;
            if (!strcmp(mn, "movntq") && !dst && rm->kind == as::XkMem)
                return as::x64_sse(a, 0, 0xe7, 0, reg, rm);
            if (!strcmp(mn, "movq") &&
                (rm->kind == as::XkMem || rm->cls == as::XrMm)) {
                int selected_3 = 0;
                if (dst) {
                    selected_3 = 0x6f;
                } else {
                    selected_3 = 0x7f;
                }
                return as::x64_sse(a, 0, selected_3, 0, reg, rm);
            }
            int wide = !strcmp(mn, "movq");
            const bool general = rm->kind == as::XkReg && rm->cls == as::XrGpr;
            /* (MC: movd of a 64-bit register is movq) */
            if (general && rm->size == 8 && !strcmp(mn, "movd"))
                wide = 1;
            if ((!strcmp(mn, "movd") || wide) &&
                (rm->kind == as::XkMem ||
                 (general && rm->size == (wide ? 8 : 4)))) {
                int selected_4 = 0;
                if (dst) {
                    selected_4 = 0x6e;
                } else {
                    selected_4 = 0x7e;
                }
                return as::x64_sse(a, 0, selected_4, wide, reg, rm);
            }
        }
        if (nops == 2 && o[0].kind == as::XkReg && o[0].cls == as::XrXmm &&
            (o[1].kind == as::XkMem || o[1].kind == as::XkExpr)) {
            struct Move {
                const char *n;
                uint8_t pfx, op;
            };
            static constexpr auto past_cache = std::to_array<Move>({
                {.n = "movntdq", .pfx = 0x66, .op = 0xe7},
                {.n = "movntps", .pfx = 0, .op = 0x2b},
                {.n = "movntpd", .pfx = 0x66, .op = 0x2b},
                {.n = "movntss", .pfx = 0xf3, .op = 0x2b},
                {.n = "movntsd", .pfx = 0xf2, .op = 0x2b},
            });
            for (auto entry : past_cache)
                if (!strcmp(mn, entry.n))
                    return as::x64_sse(a, entry.pfx, entry.op, 0, o[0].reg,
                                       &o[1]);
        }
        /* SSE4a: extrq and insertq, of a field that a register gives or two
           immediates, the count of its bits and the first */
        const bool extracts = !strcmp(mn, "extrq");
        if (extracts || !strcmp(mn, "insertq")) {
            const auto in_xmm = [&](int i) {
                return i < nops && o[i].kind == as::XkReg &&
                       o[i].cls == as::XrXmm;
            };
            int pfx = 0xf2;
            if (extracts)
                pfx = 0x66;
            if (nops == 2 && in_xmm(0) && in_xmm(1))
                return as::x64_sse(a, pfx, 0x79, 0, o[1].reg, &o[0]);
            const int last = extracts ? 2 : 3;
            if (nops != last + 1 || o[0].kind != as::XkImm ||
                o[1].kind != as::XkImm || !in_xmm(2) || !in_xmm(last))
                return as::x64_operands_refused(a);
            std::array<uint8_t, 2> ops = {0x0f, 0x78};
            as::XForm f = {.opsz16 = extracts,
                           .rep = extracts ? 0 : pfx,
                           .op = ops.data(),
                           .nop = 2,
                           .reg = extracts ? 0 : o[last].reg,
                           .rm = &o[2],
                           .isz = 2};
            int64_t first = 0, count = 0;
            as::x64_imm(a, &o[0], &f, &first);
            as::x64_imm(a, &o[1], &f, &count);
            f.imm = (count & 0xff) | (first & 0xff) << 8;
            return as::x64_emit(a, &f);
        }
        /* moves: load (reg dest) / store forms */
        {
            struct Row {
                const char *n;
                uint8_t pfx, ld, st;
            };
            static const auto mv = std::to_array<Row>({
                {.n = "movss", .pfx = 0xf3, .ld = 0x10, .st = 0x11},
                {.n = "movsd", .pfx = 0xf2, .ld = 0x10, .st = 0x11},
                {.n = "movaps", .pfx = 0, .ld = 0x28, .st = 0x29},
                {.n = "movapd", .pfx = 0x66, .ld = 0x28, .st = 0x29},
                {.n = "movups", .pfx = 0, .ld = 0x10, .st = 0x11},
                {.n = "movupd", .pfx = 0x66, .ld = 0x10, .st = 0x11},
                {.n = "movdqa", .pfx = 0x66, .ld = 0x6f, .st = 0x7f},
                {.n = "movdqu", .pfx = 0xf3, .ld = 0x6f, .st = 0x7f},
            });

            if (nops == 2)
                for (auto entry : mv)
                    if (!strcmp(mn, entry.n)) {
                        for (auto &xop : common::vspan(o, 2))
                            if (!as::x64_sse_or_memory(a, &xop, as::XrXmm))
                                return as::x64_operands_refused(a);
                        if (o[1].kind == as::XkReg)
                            return as::x64_sse(a, entry.pfx, entry.ld, 0,
                                               o[1].reg, &o[0]);
                        if (o[0].kind == as::XkReg && o[0].cls == as::XrXmm)
                            return as::x64_sse(a, entry.pfx, entry.st, 0,
                                               o[0].reg, &o[1]);
                    }
        }
        /* movd, movq between xmm and gpr/memory */
        if ((!strcmp(mn, "movd") || !strcmp(mn, "movq")) && nops == 2 &&
            ((o[0].kind == as::XkReg && o[0].cls == as::XrXmm) ||
             (o[1].kind == as::XkReg && o[1].cls == as::XrXmm))) {
            int w = mn[3] == 'q';

            for (auto &xop : common::vspan(o, 2))
                if (xop.kind == as::XkExpr)
                    xop.kind = as::XkMem;
            /* (MC: movd of a 64-bit register is movq) */
            for (const auto &xop : common::vspan(o, 2)) {
                if (xop.kind == as::XkMem ||
                    (xop.kind == as::XkReg && xop.cls == as::XrXmm &&
                     xop.size == 16))
                    continue;
                if (xop.kind != as::XkReg || xop.cls != as::XrGpr)
                    return as::x64_operands_refused(a);
                if (xop.size != 8 && (w || xop.size != 4))
                    return as::error_report(a, "unsupported operands for '%s'",
                                            mn);
                w = xop.size == 8;
            }
            if (w && o[1].kind == as::XkReg && o[1].cls == as::XrXmm &&
                o[0].kind == as::XkReg && o[0].cls == as::XrXmm)
                return as::x64_sse(a, 0xf3, 0x7e, 0, o[1].reg,
                                   &o[0]); /* movq xmm, xmm */
            if (o[0].kind == as::XkReg && o[1].kind == as::XkReg &&
                o[0].cls == as::XrXmm && o[1].cls == as::XrXmm)
                return as::error_report(a, "unsupported operands for '%s'", mn);
            if (o[1].kind == as::XkReg && o[1].cls == as::XrXmm) {
                if (w && o[0].kind == as::XkMem)
                    return as::x64_sse(a, 0xf3, 0x7e, 0, o[1].reg, &o[0]);
                return as::x64_sse(a, 0x66, 0x6e, w, o[1].reg, &o[0]);
            }
            if (w && o[1].kind == as::XkMem)
                return as::x64_sse(a, 0x66, 0xd6, 0, o[0].reg, &o[1]);
            return as::x64_sse(a, 0x66, 0x7e, w, o[0].reg, &o[1]);
        }
        /* conversions: cvtsi2sd{l,q}, cvttsd2si{l,q} ... */
        if (!strncmp(mn, "cvt", 3) && nops == 2) {
            std::array<char, 24> t;
            size_t n = strlen(mn);
            int w = 0;
            bool integer_source = !strncmp(mn, "cvtsi", 5);
            as::XOp *general = &o[1];
            const as::XOp *vector = &o[0];

            if (integer_source)
                general = &o[0], vector = &o[1];
            memcpy(t.data(), mn, n + 1);
            if (!strncmp(t.data(), "cvtsi2s", 7) ||
                !strncmp(t.data(), "cvttss2si", 9) ||
                !strncmp(t.data(), "cvttsd2si", 9) ||
                !strncmp(t.data(), "cvtss2si", 8) ||
                !strncmp(t.data(), "cvtsd2si", 8)) {
                if (t[n - 1] == 'q' || t[n - 1] == 'l') {
                    w = t[n - 1] == 'q';
                    t[n - 1] = 0;
                } else {
                    w = static_cast<int>(as::opsize(general) == 8);
                }
                int size = 4;
                if (w)
                    size = 8;
                for (auto &xop : common::vspan(o, 2))
                    if (xop.kind == as::XkExpr)
                        xop.kind = as::XkMem;
                /* the source may be in memory, the destination not */
                if (o[1].kind != as::XkReg ||
                    !as::x64_general_or_memory(general, size) ||
                    (vector->kind != as::XkMem &&
                     (vector->size != 16 ||
                      !as::x64_is_sse_register(a, vector, as::XrXmm))))
                    return as::x64_operands_refused(a);
                if (!strcmp(t.data(), "cvtsi2sd") ||
                    !strcmp(t.data(), "cvtsi2ss")) {
                    int selected_5 = 0;
                    if (t[7] == 'd') {
                        selected_5 = 0xf2;
                    } else {
                        selected_5 = 0xf3;
                    }
                    return as::x64_sse(a, selected_5, 0x2a, w, o[1].reg, &o[0]);
                }
                if (!strcmp(t.data(), "cvttsd2si") ||
                    !strcmp(t.data(), "cvttss2si")) {
                    int selected_6 = 0;
                    if (t[5] == 'd') {
                        selected_6 = 0xf2;
                    } else {
                        selected_6 = 0xf3;
                    }
                    return as::x64_sse(a, selected_6, 0x2c, w, o[1].reg, &o[0]);
                }
                if (!strcmp(t.data(), "cvtsd2si") ||
                    !strcmp(t.data(), "cvtss2si")) {
                    int selected_7 = 0;
                    if (t[4] == 'd') {
                        selected_7 = 0xf2;
                    } else {
                        selected_7 = 0xf3;
                    }
                    return as::x64_sse(a, selected_7, 0x2d, w, o[1].reg, &o[0]);
                }
            }
        }
    }
    return as::X64Next;
}

int x64_i_sse4(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* SSE4.1 byte blend has an implicit xmm0 mask (optional in AT&T). */
    if (!strcmp(mn, "pblendvb") &&
        (nops == 2 || (nops == 3 && o[0].kind == as::XkReg &&
                       o[0].cls == as::XrXmm && o[0].reg == 0))) {
        as::XOp *src = &o[nops - 2], *dst = &o[nops - 1];
        if (src->kind == as::XkExpr)
            src->kind = as::XkMem;
        if (dst->kind == as::XkReg && dst->cls == as::XrXmm &&
            (src->kind == as::XkMem ||
             (src->kind == as::XkReg && src->cls == as::XrXmm))) {
            auto ops = std::to_array<uint8_t>({0x0f, 0x38, 0x10});
            auto f = as::XForm{.opsz16 = 1,
                               .op = ops.data(),
                               .nop = 3,
                               .reg = dst->reg,
                               .rm = src};
            return as::x64_emit(a, &f);
        }
    }
    /* SSE4.2 packed string comparisons: 66 0f 3a 60..63 /r ib. */
    if (nops == 3 && o[0].kind == as::XkImm && o[2].kind == as::XkReg &&
        o[2].cls == as::XrXmm) {
        static const auto names = std::to_array<const char *const>(
            {"pcmpestrm", "pcmpestri", "pcmpistrm", "pcmpistri"});
        for (unsigned k = 0; k < 4; k++)
            if (!strcmp(mn, names[k])) {
                if (o[1].kind == as::XkExpr)
                    o[1].kind = as::XkMem;
                if (o[1].kind != as::XkMem &&
                    !(o[1].kind == as::XkReg && o[1].cls == as::XrXmm))
                    break;
                int64_t imm = 0;
                auto ops = std::to_array<uint8_t>(
                    {0x0f, 0x3a, static_cast<uint8_t>(0x60 + k)});
                auto f = as::XForm{.opsz16 = 1,
                                   .op = ops.data(),
                                   .nop = 3,
                                   .reg = o[2].reg,
                                   .rm = &o[1],
                                   .isz = 1};
                as::x64_imm(a, &o[0], &f, &imm);
                f.imm = imm;
                return as::x64_emit(a, &f);
            }
    }
    /* ---- SSSE3/SSE4, AES-NI, PCLMUL, SHA, CRC32 (0f 38 / 0f 3a maps), FS/GS base ---- */
    {
        struct Row {
            const char *n;
            uint8_t pfx, map, op, imm;
        };
        static const auto x3 = std::to_array<Row>({
            {.n = "pshufb", .pfx = 0x66, .map = 0x38, .op = 0x00, .imm = 0},
            {.n = "phaddsw", .pfx = 0x66, .map = 0x38, .op = 0x03, .imm = 0},
            {.n = "phsubw", .pfx = 0x66, .map = 0x38, .op = 0x05, .imm = 0},
            {.n = "phsubd", .pfx = 0x66, .map = 0x38, .op = 0x06, .imm = 0},
            {.n = "phsubsw", .pfx = 0x66, .map = 0x38, .op = 0x07, .imm = 0},
            {.n = "blendvps", .pfx = 0x66, .map = 0x38, .op = 0x14, .imm = 0},
            {.n = "blendvpd", .pfx = 0x66, .map = 0x38, .op = 0x15, .imm = 0},
            {.n = "phminposuw", .pfx = 0x66, .map = 0x38, .op = 0x41, .imm = 0},
            {.n = "phaddw", .pfx = 0x66, .map = 0x38, .op = 0x01, .imm = 0},
            {.n = "phaddd", .pfx = 0x66, .map = 0x38, .op = 0x02, .imm = 0},
            {.n = "pmaddubsw", .pfx = 0x66, .map = 0x38, .op = 0x04, .imm = 0},
            {.n = "psignb", .pfx = 0x66, .map = 0x38, .op = 0x08, .imm = 0},
            {.n = "psignw", .pfx = 0x66, .map = 0x38, .op = 0x09, .imm = 0},
            {.n = "psignd", .pfx = 0x66, .map = 0x38, .op = 0x0a, .imm = 0},
            {.n = "pmulhrsw", .pfx = 0x66, .map = 0x38, .op = 0x0b, .imm = 0},
            {.n = "pabsb", .pfx = 0x66, .map = 0x38, .op = 0x1c, .imm = 0},
            {.n = "pabsw", .pfx = 0x66, .map = 0x38, .op = 0x1d, .imm = 0},
            {.n = "pabsd", .pfx = 0x66, .map = 0x38, .op = 0x1e, .imm = 0},
            {.n = "pmovzxbw", .pfx = 0x66, .map = 0x38, .op = 0x30, .imm = 0},
            {.n = "pmovzxbd", .pfx = 0x66, .map = 0x38, .op = 0x31, .imm = 0},
            {.n = "pmovzxbq", .pfx = 0x66, .map = 0x38, .op = 0x32, .imm = 0},
            {.n = "pmovzxwd", .pfx = 0x66, .map = 0x38, .op = 0x33, .imm = 0},
            {.n = "pmovzxwq", .pfx = 0x66, .map = 0x38, .op = 0x34, .imm = 0},
            {.n = "pmovzxdq", .pfx = 0x66, .map = 0x38, .op = 0x35, .imm = 0},
            {.n = "pmovsxbw", .pfx = 0x66, .map = 0x38, .op = 0x20, .imm = 0},
            {.n = "pmovsxbd", .pfx = 0x66, .map = 0x38, .op = 0x21, .imm = 0},
            {.n = "pmovsxwd", .pfx = 0x66, .map = 0x38, .op = 0x23, .imm = 0},
            {.n = "pmovsxdq", .pfx = 0x66, .map = 0x38, .op = 0x25, .imm = 0},
            {.n = "pmuldq", .pfx = 0x66, .map = 0x38, .op = 0x28, .imm = 0},
            {.n = "pcmpeqq", .pfx = 0x66, .map = 0x38, .op = 0x29, .imm = 0},
            {.n = "movntdqa", .pfx = 0x66, .map = 0x38, .op = 0x2a, .imm = 0},
            {.n = "packusdw", .pfx = 0x66, .map = 0x38, .op = 0x2b, .imm = 0},
            {.n = "pminsb", .pfx = 0x66, .map = 0x38, .op = 0x38, .imm = 0},
            {.n = "pminsd", .pfx = 0x66, .map = 0x38, .op = 0x39, .imm = 0},
            {.n = "pminuw", .pfx = 0x66, .map = 0x38, .op = 0x3a, .imm = 0},
            {.n = "pminud", .pfx = 0x66, .map = 0x38, .op = 0x3b, .imm = 0},
            {.n = "pmaxsb", .pfx = 0x66, .map = 0x38, .op = 0x3c, .imm = 0},
            {.n = "pmaxsd", .pfx = 0x66, .map = 0x38, .op = 0x3d, .imm = 0},
            {.n = "pmaxuw", .pfx = 0x66, .map = 0x38, .op = 0x3e, .imm = 0},
            {.n = "pmaxud", .pfx = 0x66, .map = 0x38, .op = 0x3f, .imm = 0},
            {.n = "pmulld", .pfx = 0x66, .map = 0x38, .op = 0x40, .imm = 0},
            {.n = "pcmpgtq", .pfx = 0x66, .map = 0x38, .op = 0x37, .imm = 0},
            {.n = "ptest", .pfx = 0x66, .map = 0x38, .op = 0x17, .imm = 0},
            {.n = "aesimc", .pfx = 0x66, .map = 0x38, .op = 0xdb, .imm = 0},
            {.n = "aesenc", .pfx = 0x66, .map = 0x38, .op = 0xdc, .imm = 0},
            {.n = "aesenclast", .pfx = 0x66, .map = 0x38, .op = 0xdd, .imm = 0},
            {.n = "aesdec", .pfx = 0x66, .map = 0x38, .op = 0xde, .imm = 0},
            {.n = "aesdeclast", .pfx = 0x66, .map = 0x38, .op = 0xdf, .imm = 0},
            {.n = "sha1nexte", .pfx = 0, .map = 0x38, .op = 0xc8, .imm = 0},
            {.n = "sha1msg1", .pfx = 0, .map = 0x38, .op = 0xc9, .imm = 0},
            {.n = "sha1msg2", .pfx = 0, .map = 0x38, .op = 0xca, .imm = 0},
            {.n = "sha256rnds2", .pfx = 0, .map = 0x38, .op = 0xcb, .imm = 0},
            {.n = "sha256msg1", .pfx = 0, .map = 0x38, .op = 0xcc, .imm = 0},
            {.n = "sha256msg2", .pfx = 0, .map = 0x38, .op = 0xcd, .imm = 0},
            {.n = "palignr", .pfx = 0x66, .map = 0x3a, .op = 0x0f, .imm = 1},
            {.n = "roundps", .pfx = 0x66, .map = 0x3a, .op = 0x08, .imm = 1},
            {.n = "roundpd", .pfx = 0x66, .map = 0x3a, .op = 0x09, .imm = 1},
            {.n = "blendpd", .pfx = 0x66, .map = 0x3a, .op = 0x0d, .imm = 1},
            {.n = "insertps", .pfx = 0x66, .map = 0x3a, .op = 0x21, .imm = 1},
            {.n = "dpps", .pfx = 0x66, .map = 0x3a, .op = 0x40, .imm = 1},
            {.n = "dppd", .pfx = 0x66, .map = 0x3a, .op = 0x41, .imm = 1},
            {.n = "mpsadbw", .pfx = 0x66, .map = 0x3a, .op = 0x42, .imm = 1},
            {.n = "pclmulqdq", .pfx = 0x66, .map = 0x3a, .op = 0x44, .imm = 1},
            {.n = "aeskeygenassist",
             .pfx = 0x66,
             .map = 0x3a,
             .op = 0xdf,
             .imm = 1},
            {.n = "sha1rnds4", .pfx = 0, .map = 0x3a, .op = 0xcc, .imm = 1},
            {.n = "pblendw", .pfx = 0x66, .map = 0x3a, .op = 0x0e, .imm = 1},
            {.n = "blendps", .pfx = 0x66, .map = 0x3a, .op = 0x0c, .imm = 1},
            {.n = "roundss", .pfx = 0x66, .map = 0x3a, .op = 0x0a, .imm = 1},
            {.n = "roundsd", .pfx = 0x66, .map = 0x3a, .op = 0x0b, .imm = 1},
            {.n = "pcmpistri", .pfx = 0x66, .map = 0x3a, .op = 0x63, .imm = 1},
        });
        as::XOp *src = nullptr, *dst = nullptr, *im = nullptr;

        /* op [imm,] xmm/m, xmm; sha256rnds2 writes its implicit %xmm0 first */
        if (nops >= 2 && o[nops - 1].kind == as::XkReg &&
            o[nops - 1].cls == as::XrXmm) {
            dst = &o[nops - 1], src = &o[nops - 2];
            if (nops == 3 && o[0].kind == as::XkImm)
                im = &o[0];
            else if (nops == 3 && !(o[0].kind == as::XkReg &&
                                    o[0].cls == as::XrXmm && o[0].reg == 0 &&
                                    (!strcmp(mn, "sha256rnds2") ||
                                     !strncmp(mn, "blendv", 6))))
                src = nullptr;
        }
        if (src && (src->kind == as::XkMem || src->kind == as::XkExpr ||
                    (src->kind == as::XkReg && src->cls == as::XrXmm)))
            for (auto entry : x3)
                if (!strcmp(mn, entry.n) && !!im == !!entry.imm) {
                    std::array<uint8_t, 3> ops = {0x0f, entry.map, entry.op};
                    int64_t c = 0;
                    auto f = as::XForm{.opsz16 = entry.pfx == 0x66,
                                       .op = ops.data(),
                                       .nop = 3,
                                       .reg = dst->reg,
                                       .rm = src,
                                       .isz = im ? 1 : 0};

                    if (src->kind == as::XkExpr)
                        src->kind = as::XkMem;
                    if (src->kind == as::XkReg && !strcmp(mn, "movntdqa"))
                        return as::x64_operands_refused(a);
                    if (im) {
                        as::x64_imm(a, im, &f, &c);
                        f.imm = c;
                    }
                    return as::x64_emit(a, &f);
                }
        /* crc32[bwlq] r/m, r32/r64: f2 (66) 0f 38 f0/f1 */
        if (!strncmp(mn, "crc32", 5) && nops == 2 && o[1].kind == as::XkReg &&
            o[1].cls == as::XrGpr) {
            int z = 0;
            /* the checksum is of 32 bits; a 64-bit register for it goes with a byte or 8 */
            int whole = o[1].size;
            if (mn[5]) {
                z = as::sfxsize(mn[5]);
            } else if (o[0].kind == as::XkReg) {
                z = static_cast<int>(o[0].size);
            } else {
                z = 0;
            }
            uint8_t selected = 0;
            if (z == 1) {
                selected = 0xf0;
            } else {
                selected = 0xf1;
            }
            std::array<uint8_t, 3> ops = {0x0f, 0x38, selected};

            if (!z || (mn[5] && mn[6]) ||
                !as::x64_general_or_memory(&o[0], z) ||
                (whole != 4 && whole != 8) ||
                (whole == 8 && z != 1 && z != 8) || (whole == 4 && z == 8))
                return as::x64_operands_refused(a);
            return as::x64_emit_form(
                a, as::XForm{.w = whole == 8,
                             .opsz16 = z == 2,
                             .rep = 0xf2,
                             .op = ops.data(),
                             .nop = 3,
                             .reg = o[1].reg,
                             .rm = &o[0],
                             .rex8 = z == 1 && o[0].kind == as::XkReg &&
                                     o[0].needrex});
        }
        /* pinsrd/pextrd/pinsrq/pextrq/pextrb/pinsrb */
        if (nops == 3 && o[0].kind == as::XkImm &&
            (!strcmp(mn, "pinsrd") || !strcmp(mn, "pinsrq") ||
             !strcmp(mn, "pinsrb") || !strcmp(mn, "pextrd") ||
             !strcmp(mn, "pextrq") || !strcmp(mn, "pextrb") ||
             /* to memory only; to a register it is 0f c5, below */
             (!strcmp(mn, "pextrw") && o[2].kind != as::XkReg))) {
            bool ins = mn[1] == 'i';
            as::XOp *x = ins ? &o[2] : &o[1], *g = ins ? &o[1] : &o[2];
            uint8_t selected_2 = 0;
            if (ins) {
                if (mn[5] == 'b') {
                    selected_2 = 0x20;
                } else {
                    selected_2 = 0x22;
                }
            } else if (mn[5] == 'b') {
                selected_2 = 0x14;
            } else {
                selected_2 = 0x16;
            }
            std::array<uint8_t, 3> ops = {0x0f, 0x3a, selected_2};
            if (mn[5] == 'w')
                ops[2] = 0x15;
            int64_t c = 0;
            auto f = as::XForm{.w = mn[5] == 'q',
                               .opsz16 = 1,
                               .op = ops.data(),
                               .nop = 3,
                               .reg = x->reg,
                               .rm = g,
                               .isz = 1};

            /* a byte is in a 32-bit register, or a 64-bit one MC takes for it */
            int size = 4;
            if (mn[5] == 'q')
                size = 8;
            if (x->size != 16 || !as::x64_is_sse_register(a, x, as::XrXmm) ||
                !(as::x64_general_or_memory(g, size) ||
                  (mn[5] == 'b' && as::x64_is_general(g, 8))))
                return as::x64_operands_refused(a);
            as::x64_imm(a, &o[0], &f, &c);
            f.imm = c;
            return as::x64_emit(a, &f);
        }
        /* rd/wr fs/gs base: f3 (rex.w) 0f ae /0../3 */
        if (nops == 1 && o[0].kind == as::XkReg && o[0].cls == as::XrGpr &&
            (o[0].size == 8 || o[0].size == 4) &&
            (!strcmp(mn, "rdfsbase") || !strcmp(mn, "rdgsbase") ||
             !strcmp(mn, "wrfsbase") || !strcmp(mn, "wrgsbase"))) {
            std::array<uint8_t, 2> ops = {0x0f, 0xae};

            return as::x64_emit_form(
                a, as::XForm{.w = o[0].size == 8,
                             .rep = 0xf3,
                             .op = ops.data(),
                             .nop = 2,
                             .reg = (mn[0] == 'w' ? 2 : 0) + (mn[2] == 'g'),
                             .rm = &o[0]});
        }
        if (nops == 0 && (!strcmp(mn, "emms") || !strcmp(mn, "fnclex") ||
                          !strcmp(mn, "mwaitx") || !strcmp(mn, "monitorx"))) {
            static constexpr auto b0 = std::to_array<uint8_t>({0x0f, 0x77});
            static constexpr auto b1 = std::to_array<uint8_t>({0xdb, 0xe2});
            static constexpr auto b2 =
                std::to_array<uint8_t>({0x0f, 0x01, 0xfb});
            static constexpr auto b3 =
                std::to_array<uint8_t>({0x0f, 0x01, 0xfa});

            if (mn[0] == 'e') {
                return as::x64_raw(a, b0.data(), 2);
            }
            if (mn[1] == 'n') {
                return as::x64_raw(a, b1.data(), 2);
            }
            if (mn[0] == 'm' && mn[1] == 'w') {
                return as::x64_raw(a, b2.data(), 3);
            }
            return as::x64_raw(a, b3.data(), 3);
        }
        if (nops == 1 && (o[0].kind == as::XkMem || o[0].kind == as::XkExpr) &&
            (!strcmp(mn, "fnsave") || !strcmp(mn, "frstor") ||
             !strcmp(mn, "fnstenv") || !strcmp(mn, "fldenv"))) {
            /* fnsave and frstor are DD /6 and DD /4, fnstenv and fldenv D9 /6 and D9 /4 (mn[2] is 's' in fnstenv too) */
            uint8_t selected_3 = 0xd9;
            if (!strcmp(mn, "fnsave") || !strcmp(mn, "frstor"))
                selected_3 = 0xdd;
            std::array<uint8_t, 1> ops = {selected_3};

            if (o[0].kind == as::XkExpr)
                o[0].kind = as::XkMem;
            return as::x64_emit_form(
                a, as::XForm{.op = ops.data(),
                             .nop = 1,
                             .reg = !strcmp(mn, "fnsave")    ? 6
                                    : !strcmp(mn, "frstor")  ? 4
                                    : !strcmp(mn, "fnstenv") ? 6
                                                             : 4,
                             .rm = &o[0]});
        }
    }
    return as::X64Next;
}

int x64_i_ssepk(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- SSE2 packed integer and more SSE (66/none 0f op /r) ---- */
    {
        struct Row {
            const char *n;
            uint8_t pfx, op;
        };
        static const auto pk = std::to_array<Row>({
            {.n = "paddb", .pfx = 0x66, .op = 0xfc},
            {.n = "paddw", .pfx = 0x66, .op = 0xfd},
            {.n = "paddd", .pfx = 0x66, .op = 0xfe},
            {.n = "paddq", .pfx = 0x66, .op = 0xd4},
            {.n = "psubb", .pfx = 0x66, .op = 0xf8},
            {.n = "psubw", .pfx = 0x66, .op = 0xf9},
            {.n = "psubd", .pfx = 0x66, .op = 0xfa},
            {.n = "psubq", .pfx = 0x66, .op = 0xfb},
            {.n = "pxor", .pfx = 0x66, .op = 0xef},
            {.n = "pand", .pfx = 0x66, .op = 0xdb},
            {.n = "pandn", .pfx = 0x66, .op = 0xdf},
            {.n = "por", .pfx = 0x66, .op = 0xeb},
            {.n = "pcmpeqb", .pfx = 0x66, .op = 0x74},
            {.n = "pcmpeqw", .pfx = 0x66, .op = 0x75},
            {.n = "pcmpeqd", .pfx = 0x66, .op = 0x76},
            {.n = "pcmpgtb", .pfx = 0x66, .op = 0x64},
            {.n = "pcmpgtw", .pfx = 0x66, .op = 0x65},
            {.n = "pcmpgtd", .pfx = 0x66, .op = 0x66},
            {.n = "punpcklbw", .pfx = 0x66, .op = 0x60},
            {.n = "punpcklwd", .pfx = 0x66, .op = 0x61},
            {.n = "punpckldq", .pfx = 0x66, .op = 0x62},
            {.n = "punpcklqdq", .pfx = 0x66, .op = 0x6c},
            {.n = "punpckhbw", .pfx = 0x66, .op = 0x68},
            {.n = "punpckhwd", .pfx = 0x66, .op = 0x69},
            {.n = "punpckhdq", .pfx = 0x66, .op = 0x6a},
            {.n = "punpckhqdq", .pfx = 0x66, .op = 0x6d},
            {.n = "packsswb", .pfx = 0x66, .op = 0x63},
            {.n = "packuswb", .pfx = 0x66, .op = 0x67},
            {.n = "packssdw", .pfx = 0x66, .op = 0x6b},
            {.n = "pmullw", .pfx = 0x66, .op = 0xd5},
            {.n = "pmuludq", .pfx = 0x66, .op = 0xf4},
            {.n = "pmaxub", .pfx = 0x66, .op = 0xde},
            {.n = "pminub", .pfx = 0x66, .op = 0xda},
            {.n = "pmaxsw", .pfx = 0x66, .op = 0xee},
            {.n = "pminsw", .pfx = 0x66, .op = 0xea},
            {.n = "pmulhw", .pfx = 0x66, .op = 0xe5},
            {.n = "pmulhuw", .pfx = 0x66, .op = 0xe4},
            {.n = "pmaddwd", .pfx = 0x66, .op = 0xf5},
            {.n = "pavgb", .pfx = 0x66, .op = 0xe0},
            {.n = "pavgw", .pfx = 0x66, .op = 0xe3},
            {.n = "psadbw", .pfx = 0x66, .op = 0xf6},
            {.n = "paddusb", .pfx = 0x66, .op = 0xdc},
            {.n = "paddusw", .pfx = 0x66, .op = 0xdd},
            {.n = "psubusb", .pfx = 0x66, .op = 0xd8},
            {.n = "psubusw", .pfx = 0x66, .op = 0xd9},
            {.n = "paddsb", .pfx = 0x66, .op = 0xec},
            {.n = "paddsw", .pfx = 0x66, .op = 0xed},
            {.n = "psubsb", .pfx = 0x66, .op = 0xe8},
            {.n = "psubsw", .pfx = 0x66, .op = 0xe9},
            {.n = "psrlw", .pfx = 0x66, .op = 0xd1},
            {.n = "psrld", .pfx = 0x66, .op = 0xd2},
            {.n = "psrlq", .pfx = 0x66, .op = 0xd3},
            {.n = "psraw", .pfx = 0x66, .op = 0xe1},
            {.n = "psrad", .pfx = 0x66, .op = 0xe2},
            {.n = "psllw", .pfx = 0x66, .op = 0xf1},
            {.n = "pslld", .pfx = 0x66, .op = 0xf2},
            {.n = "psllq", .pfx = 0x66, .op = 0xf3},
            {.n = "unpckhps", .pfx = 0, .op = 0x15},
            {.n = "unpckhpd", .pfx = 0x66, .op = 0x15},
            {.n = "andnpd", .pfx = 0x66, .op = 0x55},
            {.n = "orpd", .pfx = 0x66, .op = 0x56},
            {.n = "cvtdq2pd", .pfx = 0xf3, .op = 0xe6},
            {.n = "cvtdq2ps", .pfx = 0, .op = 0x5b},
            {.n = "cvttps2dq", .pfx = 0xf3, .op = 0x5b},
            {.n = "cvtps2dq", .pfx = 0x66, .op = 0x5b},
            {.n = "cvtps2pd", .pfx = 0, .op = 0x5a},
            {.n = "cvtpd2ps", .pfx = 0x66, .op = 0x5a},
            {.n = "cvttpd2dq", .pfx = 0x66, .op = 0xe6},
            {.n = "cvtpd2dq", .pfx = 0xf2, .op = 0xe6},
            {.n = "addpd", .pfx = 0x66, .op = 0x58},
            {.n = "mulpd", .pfx = 0x66, .op = 0x59},
            {.n = "subpd", .pfx = 0x66, .op = 0x5c},
            {.n = "divpd", .pfx = 0x66, .op = 0x5e},
            {.n = "maxps", .pfx = 0, .op = 0x5f},
            {.n = "minps", .pfx = 0, .op = 0x5d},
            {.n = "maxpd", .pfx = 0x66, .op = 0x5f},
            {.n = "minpd", .pfx = 0x66, .op = 0x5d},
            {.n = "sqrtps", .pfx = 0, .op = 0x51},
            {.n = "sqrtpd", .pfx = 0x66, .op = 0x51},
            {.n = "rcpps", .pfx = 0, .op = 0x53},
            {.n = "rsqrtps", .pfx = 0, .op = 0x52},
            {.n = "movhlps", .pfx = 0, .op = 0x12},
            {.n = "movlhps", .pfx = 0, .op = 0x16},
            {.n = "movddup", .pfx = 0xf2, .op = 0x12},
            {.n = "movsldup", .pfx = 0xf3, .op = 0x12},
            {.n = "movshdup", .pfx = 0xf3, .op = 0x16},
            {.n = "addsubps", .pfx = 0xf2, .op = 0xd0},
            {.n = "addsubpd", .pfx = 0x66, .op = 0xd0},
            {.n = "haddps", .pfx = 0xf2, .op = 0x7c},
            {.n = "haddpd", .pfx = 0x66, .op = 0x7c},
            {.n = "hsubps", .pfx = 0xf2, .op = 0x7d},
            {.n = "hsubpd", .pfx = 0x66, .op = 0x7d},
            {.n = "lddqu", .pfx = 0xf2, .op = 0xf0},
        });
        struct ImmediateRow {
            const char *n;
            uint8_t op, d;
        };
        static const auto pki = std::to_array<ImmediateRow>({
            /* shift by an immediate: 66 0f op /d ib */
            {.n = "psrlw", .op = 0x71, .d = 2},
            {.n = "psraw", .op = 0x71, .d = 4},
            {.n = "psllw", .op = 0x71, .d = 6},
            {.n = "psrld", .op = 0x72, .d = 2},
            {.n = "psrad", .op = 0x72, .d = 4},
            {.n = "pslld", .op = 0x72, .d = 6},
            {.n = "psrlq", .op = 0x73, .d = 2},
            {.n = "psllq", .op = 0x73, .d = 6},
            {.n = "psrldq", .op = 0x73, .d = 3},
            {.n = "pslldq", .op = 0x73, .d = 7},
        });

        bool mm = nops == 2 && o[1].kind == as::XkReg && o[1].cls == as::XrMm;
        if (nops == 2 && o[1].kind == as::XkReg &&
            (mm || o[1].cls == as::XrXmm)) {
            if (o[0].kind == as::XkImm) {
                for (auto entry : pki)
                    if (!strcmp(mn, entry.n) &&
                        !(mm && entry.op == 0x73 && (entry.d & 1))) {
                        int64_t c = 0;
                        std::array<uint8_t, 2> ops = {0x0f, entry.op};
                        auto f = as::XForm{.opsz16 = !mm,
                                           .op = ops.data(),
                                           .nop = 2,
                                           .reg = entry.d,
                                           .rm = &o[1],
                                           .isz = 1};

                        as::x64_imm(a, &o[0], &f, &c);
                        f.imm = c;
                        return as::x64_emit(a, &f);
                    }
            }
            for (auto entry : pk)
                if (!strcmp(mn, entry.n) &&
                    (!mm ||
                     (mn[0] == 'p' && entry.op != 0x6c && entry.op != 0x6d)) &&
                    (o[0].kind != as::XkReg || o[0].cls == o[1].cls) &&
                    o[0].kind != as::XkImm) {
                    if (o[0].kind == as::XkExpr)
                        o[0].kind = as::XkMem;
                    /* the halves of two registers, and a load */
                    const bool registers =
                        !strcmp(mn, "movhlps") || !strcmp(mn, "movlhps");
                    if ((registers && o[0].kind != as::XkReg) ||
                        (o[0].kind == as::XkReg && !strcmp(mn, "lddqu")))
                        return as::x64_operands_refused(a);
                    int selected = 0;
                    if (mm) {
                        selected = 0;
                    } else {
                        selected = static_cast<int>(entry.pfx);
                    }
                    return as::x64_sse(a, selected, entry.op, 0, o[1].reg,
                                       &o[0]);
                }
        }
        /* with an immediate: pshufd $k, src, dst; shufps; cmpXXss as cmpss $pred */
        if (nops == 3 && o[0].kind == as::XkImm && o[2].kind == as::XkReg &&
            (o[2].cls == as::XrXmm || o[2].cls == as::XrMm)) {
            struct Row {
                const char *n;
                uint8_t pfx, op;
            };
            static const auto si = std::to_array<Row>({
                {.n = "pshufw", .pfx = 0, .op = 0x70},
                {.n = "pshufd", .pfx = 0x66, .op = 0x70},
                {.n = "pshuflw", .pfx = 0xf2, .op = 0x70},
                {.n = "pshufhw", .pfx = 0xf3, .op = 0x70},
                {.n = "shufps", .pfx = 0, .op = 0xc6},
                {.n = "shufpd", .pfx = 0x66, .op = 0xc6},
                {.n = "cmpss", .pfx = 0xf3, .op = 0xc2},
                {.n = "cmpsd", .pfx = 0xf2, .op = 0xc2},
                {.n = "cmpps", .pfx = 0, .op = 0xc2},
                {.n = "cmppd", .pfx = 0x66, .op = 0xc2},
            });

            for (auto entry : si)
                if (!strcmp(mn, entry.n) &&
                    (o[2].cls == as::XrMm) == !strcmp(mn, "pshufw") &&
                    (o[1].kind != as::XkReg || o[1].cls == o[2].cls)) {
                    int64_t c = 0;
                    std::array<uint8_t, 2> ops = {0x0f, entry.op};
                    auto f = as::XForm{.opsz16 = entry.pfx == 0x66,
                                       .rep = entry.pfx == 0x66 ? 0 : entry.pfx,
                                       .op = ops.data(),
                                       .nop = 2,
                                       .reg = o[2].reg,
                                       .rm = &o[1],
                                       .isz = 1};

                    if (o[1].kind == as::XkExpr)
                        o[1].kind = as::XkMem;
                    as::x64_imm(a, &o[0], &f, &c);
                    f.imm = c;
                    return as::x64_emit(a, &f);
                }
        }
        /* pextrw $k, %xmm, %r32 (66 0f c5); pinsrw $k, %r32|m16, %xmm (66 0f c4) */
        if (nops == 3 && o[0].kind == as::XkImm &&
            (!strcmp(mn, "pextrw") || !strcmp(mn, "pinsrw"))) {
            int64_t c = 0;
            int ext = mn[1] == 'e';
            as::XOp *general = &o[1];
            const as::XOp *vector = &o[2];
            if (ext)
                general = &o[2], vector = &o[1];
            const bool mmx = vector->cls == as::XrMm;
            const bool xmm = vector->size == 16 &&
                             as::x64_is_sse_register(a, vector, as::XrXmm);
            if (o[2].kind != as::XkReg || vector->kind != as::XkReg ||
                (!mmx && !xmm) ||
                (!as::x64_general_or_memory(general, 4) &&
                 !as::x64_is_general(general, 8)))
                return as::x64_operands_refused(a);
            std::array<uint8_t, 2> opcode = {0x0f, 0xc4};
            if (ext)
                opcode[1] = 0xc5;
            auto f = as::XForm{.opsz16 = !mmx,
                               .op = opcode.data(),
                               .nop = 2,
                               .reg = o[2].reg,
                               .rm = &o[1],
                               .isz = 1};

            as::x64_imm(a, &o[0], &f, &c);
            f.imm = c;
            return as::x64_emit(a, &f);
        }
        /* cmpeqss ...: the predicate in the name */
        if (!strncmp(mn, "cmp", 3) && nops == 2 && o[1].kind == as::XkReg &&
            o[1].cls == as::XrXmm) {
            static std::array<const char *const, 8> pr = {
                "eq", "lt", "le", "unord", "neq", "nlt", "nle", "ord"};
            size_t n = strlen(mn);

            if (n > 5) {
                const char *ty = mn + n - 2;
                uint8_t pfx = 0;
                if (!strcmp(ty, "ss")) {
                    pfx = 0xf3;
                } else if (!strcmp(ty, "sd")) {
                    pfx = 0xf2;
                } else if (!strcmp(ty, "pd")) {
                    pfx = 0x66;
                } else if (!strcmp(ty, "ps")) {
                    pfx = 1;
                } else {
                    pfx = 0;
                }

                for (int k = 0; k < 8 && pfx; k++)
                    if (strlen(pr[static_cast<size_t>(k)]) == n - 5 &&
                        !memcmp(mn + 3, pr[static_cast<size_t>(k)], n - 5)) {
                        std::array<uint8_t, 2> ops = {0x0f, 0xc2};
                        auto f =
                            as::XForm{.opsz16 = pfx == 0x66,
                                      .rep = pfx == 0x66 || pfx == 1 ? 0 : pfx,
                                      .op = ops.data(),
                                      .nop = 2,
                                      .reg = o[1].reg,
                                      .rm = &o[0],
                                      .imm = k,
                                      .isz = 1};

                        if (!as::x64_sse_or_memory(a, &o[0], as::XrXmm))
                            return as::x64_operands_refused(a);
                        return as::x64_emit(a, &f);
                    }
            }
        }
        /* movlpd/movhpd/movlps/movhps: load 12/16, store 13/17 */
        {
            struct Row {
                const char *n;
                uint8_t pfx, ld;
            };
            static const auto lh = std::to_array<Row>({
                {.n = "movlpd", .pfx = 0x66, .ld = 0x12},
                {.n = "movhpd", .pfx = 0x66, .ld = 0x16},
                {.n = "movlps", .pfx = 0, .ld = 0x12},
                {.n = "movhps", .pfx = 0, .ld = 0x16},
            });

            if (nops == 2)
                for (auto entry : lh)
                    if (!strcmp(mn, entry.n)) {
                        for (auto &xop : common::vspan(o, 2))
                            if (xop.kind == as::XkExpr)
                                xop.kind = as::XkMem;
                        const as::XOp *vector = &o[1], *memory = &o[0];
                        if (o[0].kind == as::XkReg)
                            vector = &o[0], memory = &o[1];
                        if (memory->kind != as::XkMem || vector->size != 16 ||
                            !as::x64_is_sse_register(a, vector, as::XrXmm))
                            return as::x64_operands_refused(a);
                        if (vector == &o[1])
                            return as::x64_sse(a, entry.pfx, entry.ld, 0,
                                               o[1].reg, &o[0]);
                        return as::x64_sse(a, entry.pfx, entry.ld + 1, 0,
                                           o[0].reg, &o[1]);
                    }
        }
        if ((!strcmp(mn, "movmskps") || !strcmp(mn, "movmskpd") ||
             !strcmp(mn, "pmovmskb")) &&
            nops == 2) {
            int prefix = 0;
            const bool mmx = mn[0] == 'p' && o[0].cls == as::XrMm;
            if ((!mmx && !as::x64_is_sse_register(a, &o[0], as::XrXmm)) ||
                o[0].kind != as::XkReg ||
                (!as::x64_is_general(&o[1], 4) &&
                 !as::x64_is_general(&o[1], 8)))
                return as::x64_operands_refused(a);
            if (!mmx && (mn[7] == 'd' || mn[0] == 'p'))
                prefix = 0x66;
            return as::x64_sse(a, prefix, mn[0] == 'p' ? 0xd7 : 0x50, 0,
                               o[1].reg, &o[0]);
        }
    }
    return as::X64Next;
}

} // namespace as

} // extern "C++"
