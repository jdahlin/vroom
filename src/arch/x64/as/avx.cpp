/* avx.c: x86-64 assembler, family x64_i_avx: VEX-encoded instructions (AVX, AVX2), as a table of mnemonic, prefix, opcode map and operand form, encoded by x64_emit
 * through the vex fields of XForm.
 *
 * Operand order is AT&T (sources first); the vector length comes from the destination's width.
 * Returns X64_NEXT for a mnemonic it does not know (asm.c tries it after the SSE family and before
 * SSE4); a known mnemonic with operands of the wrong shape fails the assembly through
 * as_error_report.  The bytes must equal LLVM MC's: bench/vas-enc.py checks them. */
#include "common/attributes.h"
#include "x64as.h"
#include "common/span.h"

namespace as
{

static int x64_gather(as::Context *a, const char *mn, as::XOp *o, int nops);

VPRIV int x64_i_avx(as::Context *a, char *mn, as::XOp *o, int nops)
{
    char stem[32];
    int sz = 0, cc;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- AVX/AVX2 (VEX): [imm,] src2/mem, src1, dst; L from the destination's width ---- */
    if (mn[0] == 'v') {
        /* form 0: rm, vvvv, reg (three operands); 1: rm, reg (vvvv unused); 2: shift by imm: imm, rm, vvvv=dst
		   (/d); 3: store: reg, rm (mov to memory); w 2: WIG (W0); imm: an imm8 first */
        static const struct {
            const char *n;
            uint8_t pp, map, op, form, w, imm, d;
        } vx[] = {
            {"vpaddd", 1, 1, 0xfe, 0, 0, 0, 0},
            {"vpaddq", 1, 1, 0xd4, 0, 0, 0, 0},
            {"vpaddb", 1, 1, 0xfc, 0, 0, 0, 0},
            {"vpaddw", 1, 1, 0xfd, 0, 0, 0, 0},
            {"vpsubd", 1, 1, 0xfa, 0, 0, 0, 0},
            {"vpsubq", 1, 1, 0xfb, 0, 0, 0, 0},
            {"vpsubb", 1, 1, 0xf8, 0, 0, 0, 0},
            {"vpsubw", 1, 1, 0xf9, 0, 0, 0, 0},
            {"vpxor", 1, 1, 0xef, 0, 0, 0, 0},
            {"vpor", 1, 1, 0xeb, 0, 0, 0, 0},
            {"vpand", 1, 1, 0xdb, 0, 0, 0, 0},
            {"vpandn", 1, 1, 0xdf, 0, 0, 0, 0},
            {"vxorps", 0, 1, 0x57, 0, 0, 0, 0},
            {"vxorpd", 1, 1, 0x57, 0, 0, 0, 0},
            {"vandps", 0, 1, 0x54, 0, 0, 0, 0},
            {"vorps", 0, 1, 0x56, 0, 0, 0, 0},
            {"vpmuludq", 1, 1, 0xf4, 0, 0, 0, 0},
            {"vpmulld", 1, 2, 0x40, 0, 0, 0, 0},
            {"vpshufb", 1, 2, 0x00, 0, 0, 0, 0},
            {"vpermd", 1, 2, 0x36, 0, 0, 0, 0},
            {"vpermps", 1, 2, 0x16, 0, 0, 0, 0},
            {"vpunpcklqdq", 1, 1, 0x6c, 0, 0, 0, 0},
            {"vpunpckhqdq", 1, 1, 0x6d, 0, 0, 0, 0},
            {"vpunpckldq", 1, 1, 0x62, 0, 0, 0, 0},
            {"vpunpckhdq", 1, 1, 0x6a, 0, 0, 0, 0},
            {"vpunpcklbw", 1, 1, 0x60, 0, 0, 0, 0},
            {"vpunpckhbw", 1, 1, 0x68, 0, 0, 0, 0},
            {"vpcmpeqd", 1, 1, 0x76, 0, 0, 0, 0},
            {"vpcmpeqb", 1, 1, 0x74, 0, 0, 0, 0},
            {"vpcmpgtd", 1, 1, 0x66, 0, 0, 0, 0},
            {"vpsrlvq", 1, 2, 0x45, 0, 1, 0, 0},
            {"vpsllvq", 1, 2, 0x47, 0, 1, 0, 0},
            {"vpsrlvd", 1, 2, 0x45, 0, 0, 0, 0},
            {"vpsllvd", 1, 2, 0x47, 0, 0, 0, 0},
            {"vpsrld", 1, 1, 0xd2, 0, 0, 0, 0},
            {"vpslld", 1, 1, 0xf2, 0, 0, 0, 0},
            {"vpsrlq", 1, 1, 0xd3, 0, 0, 0, 0},
            {"vpsllq", 1, 1, 0xf3, 0, 0, 0, 0},
            {"vpsrad", 1, 1, 0xe2, 0, 0, 0, 0},
            {"vaesenc", 1, 2, 0xdc, 0, 0, 0, 0},
            {"vaesenclast", 1, 2, 0xdd, 0, 0, 0, 0},
            {"vaesdec", 1, 2, 0xde, 0, 0, 0, 0},
            {"vaesdeclast", 1, 2, 0xdf, 0, 0, 0, 0},
            {"vaesimc", 1, 2, 0xdb, 1, 0, 0, 0},
            {"vpclmulqdq", 1, 3, 0x44, 0, 0, 1, 0},
            {"vpalignr", 1, 3, 0x0f, 0, 0, 1, 0},
            {"vpblendd", 1, 3, 0x02, 0, 0, 1, 0},
            {"vperm2i128", 1, 3, 0x46, 0, 0, 1, 0},
            {"vperm2f128", 1, 3, 0x06, 0, 0, 1, 0},
            {"vinserti128", 1, 3, 0x38, 0, 0, 1, 0},
            {"vinsertf128", 1, 3, 0x18, 0, 0, 1, 0},
            {"vshufps", 0, 1, 0xc6, 0, 0, 1, 0},
            {"vpblendw", 1, 3, 0x0e, 0, 0, 1, 0},
            {"vpshufd", 1, 1, 0x70, 1, 0, 1, 0},
            {"vpshufhw", 2, 1, 0x70, 1, 0, 1, 0},
            {"vpshuflw", 3, 1, 0x70, 1, 0, 1, 0},
            {"vpermq", 1, 3, 0x00, 1, 1, 1, 0},
            {"vpermpd", 1, 3, 0x01, 1, 1, 1, 0},
            {"vaeskeygenassist", 1, 3, 0xdf, 1, 0, 1, 0},
            {"vpbroadcastd", 1, 2, 0x58, 1, 0, 0, 0},
            {"vpbroadcastq", 1, 2, 0x59, 1, 0, 0, 0},
            {"vpbroadcastb", 1, 2, 0x78, 1, 0, 0, 0},
            {"vpbroadcastw", 1, 2, 0x79, 1, 0, 0, 0},
            {"vbroadcasti128", 1, 2, 0x5a, 1, 0, 0, 0},
            {"vbroadcastss", 1, 2, 0x18, 1, 0, 0, 0},
            {"vpmovzxbd", 1, 2, 0x31, 1, 0, 0, 0},
            {"vpmovzxbq", 1, 2, 0x32, 1, 0, 0, 0},
            {"vpmovzxdq", 1, 2, 0x35, 1, 0, 0, 0},
            {"vpmovzxwd", 1, 2, 0x33, 1, 0, 0, 0},
            {"vpminub", 1, 1, 0xda, 0, 0, 0, 0},
            {"vptest", 1, 2, 0x17, 1, 0, 0, 0},
            {"vpmaddubsw", 1, 2, 0x04, 0, 0, 0, 0},
            {"vpmaddwd", 1, 1, 0xf5, 0, 0, 0, 0},
            {"vpmaxsw", 1, 1, 0xee, 0, 0, 0, 0},
            {"vpminsw", 1, 1, 0xea, 0, 0, 0, 0},
            {"vpmulhw", 1, 1, 0xe5, 0, 0, 0, 0},
            {"vpmulhuw", 1, 1, 0xe4, 0, 0, 0, 0},
            {"vpmulhrsw", 1, 2, 0x0b, 0, 0, 0, 0},
            {"vpmullw", 1, 1, 0xd5, 0, 0, 0, 0},
            {"vpacksswb", 1, 1, 0x63, 0, 0, 0, 0},
            {"vpackssdw", 1, 1, 0x6b, 0, 0, 0, 0},
            {"vpackuswb", 1, 1, 0x67, 0, 0, 0, 0},
            {"vpackusdw", 1, 2, 0x2b, 0, 0, 0, 0},
            {"vpcmpeqw", 1, 1, 0x75, 0, 0, 0, 0},
            {"vpcmpgtb", 1, 1, 0x64, 0, 0, 0, 0},
            {"vpcmpgtw", 1, 1, 0x65, 0, 0, 0, 0},
            {"vpunpcklwd", 1, 1, 0x61, 0, 0, 0, 0},
            {"vpunpckhwd", 1, 1, 0x69, 0, 0, 0, 0},
            {"vpsraw", 1, 1, 0xe1, 0, 0, 0, 0},
            {"vpsrlw", 1, 1, 0xd1, 0, 0, 0, 0},
            {"vpsllw", 1, 1, 0xf1, 0, 0, 0, 0},
            {"vaddps", 0, 1, 0x58, 0, 0, 0, 0},
            {"vmaxps", 0, 1, 0x5f, 0, 0, 0, 0},
            {"vminps", 0, 1, 0x5d, 0, 0, 0, 0},
            {"vfmadd231ps", 1, 2, 0xb8, 0, 0, 0, 0},
            {"vsqrtps", 0, 1, 0x51, 1, 0, 0, 0},
            {"vcvtps2dq", 1, 1, 0x5b, 1, 0, 0, 0},
            {"vcvtph2ps", 1, 2, 0x13, 1, 0, 0, 0},
            {"vpmovzxdq", 1, 2, 0x35, 1, 0, 0, 0},
            {"vpmovsxdq", 1, 2, 0x25, 1, 0, 0, 0},
            {"vcvtdq2ps", 0, 1, 0x5b, 1, 0, 0, 0},
            {"vcvttps2dq", 2, 1, 0x5b, 1, 0, 0, 0},
            {"vrcpps", 0, 1, 0x53, 1, 0, 0, 0},
            {"vrsqrtps", 0, 1, 0x52, 1, 0, 0, 0},
            {"vroundps", 1, 3, 0x08, 1, 0, 1, 0},
            {"vcmpps", 0, 1, 0xc2, 0, 0, 1, 0},
            {"vcmppd", 1, 1, 0xc2, 0, 0, 1, 0},
            {"vaddpd", 1, 1, 0x58, 0, 0, 0, 0},
            {"vsubps", 0, 1, 0x5c, 0, 0, 0, 0},
            {"vsubpd", 1, 1, 0x5c, 0, 0, 0, 0},
            {"vmulps", 0, 1, 0x59, 0, 0, 0, 0},
            {"vmulpd", 1, 1, 0x59, 0, 0, 0, 0},
            {"vdivps", 0, 1, 0x5e, 0, 0, 0, 0},
            {"vdivpd", 1, 1, 0x5e, 0, 0, 0, 0},
            {"vpsraw", 1, 1, 0x71, 2, 0, 1, 4},
            {"vpsrld", 1, 1, 0x72, 2, 0, 1, 2},
            {"vpslld", 1, 1, 0x72, 2, 0, 1, 6},
            {"vpsrad", 1, 1, 0x72, 2, 0, 1, 4},
            {"vpsrlq", 1, 1, 0x73, 2, 0, 1, 2},
            {"vpsllq", 1, 1, 0x73, 2, 0, 1, 6},
            {"vpsrldq", 1, 1, 0x73, 2, 0, 1, 3},
            {"vpslldq", 1, 1, 0x73, 2, 0, 1, 7},
            {"vpsrlw", 1, 1, 0x71, 2, 0, 1, 2},
            {"vpsllw", 1, 1, 0x71, 2, 0, 1, 6},
        };
        as::XOp *dst;
        if (nops) {
            dst = &o[nops - 1];
        } else {
            dst = nullptr;
        }

        for (size_t i = 0; dst && i < sizeof vx / sizeof *vx; i++) {
            int need = (vx[i].form == 0 ? 3 : 2) + vx[i].imm;

            if (strcmp(mn, vx[i].n) || nops != need)
                continue;
            if (vx[i].imm && o[0].kind != as::XK_IMM)
                continue;
            {
                as::XOp *rm = &o[vx[i].imm],
                        *src1 = vx[i].form == 0 ? &o[vx[i].imm + 1] : nullptr;
                uint8_t selected;
                if (vx[i].map == 2) {
                    selected = 0x38;
                } else {
                    selected = 0x3a;
                }
                uint8_t ops[3] = {0x0f, static_cast<uint8_t>(selected),
                                  vx[i].op};
                uint8_t ops1[2] = {0x0f, vx[i].op};
                int64_t c = 0;
                as::XForm f = F(.w = vx[i].w == 1, .opsz16 = vx[i].pp == 1,
                                .rep = vx[i].pp == 2   ? 0xf3
                                       : vx[i].pp == 3 ? 0xf2
                                                       : 0,
                                .op = vx[i].map == 1 ? ops1 : ops,
                                .nop = vx[i].map == 1 ? 2 : 3, .isz = vx[i].imm,
                                .vex = 1);

                if (rm->kind == as::XK_IMM ||
                    (vx[i].form == 2 && rm->kind != as::XK_REG))
                    continue;
                /* no VEX form reads a general register here: vpbroadcastd
                   %edx, %ymm14 is EVEX's */
                if (rm->kind == as::XK_REG && rm->cls != as::XR_XMM)
                    continue;
                if (rm->kind == as::XK_EXPR)
                    rm->kind = as::XK_MEM;
                if (dst->kind != as::XK_REG || dst->cls != as::XR_XMM ||
                    (src1 &&
                     (src1->kind != as::XK_REG || src1->cls != as::XR_XMM)))
                    continue;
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
        if (!strcmp(mn, "vpmovmskb") && nops == 2 && o[0].kind == as::XK_REG &&
            o[0].cls == as::XR_XMM && dst->kind == as::XK_REG &&
            dst->cls == as::XR_GPR && dst->size == 4)
            return as::x64_emit_form(a, F(.opsz16 = 1, .op = OPB("\x0f\xd7"),
                                          .nop = 2, .reg = dst->reg, .rm = o,
                                          .vex = 1, .vl = o[0].size == 32));
        if (!strcmp(mn, "vmovmskps") && nops == 2 && o[0].kind == as::XK_REG &&
            o[0].cls == as::XR_XMM && dst->kind == as::XK_REG &&
            dst->cls == as::XR_GPR && dst->size == 4)
            return as::x64_emit_form(a, F(.op = OPB("\x0f\x50"), .nop = 2,
                                          .reg = dst->reg, .rm = o, .vex = 1,
                                          .vl = o[0].size == 32));
        /* vcvttpd2dq/vcvtpd2dq/vcvtpd2ps %ymm, %xmm: L from the source */
        if ((!strcmp(mn, "vcvttpd2dq") || !strcmp(mn, "vcvtpd2dq") ||
             !strcmp(mn, "vcvtpd2ps")) &&
            nops == 2 && o[0].kind == as::XK_REG && o[0].cls == as::XR_XMM &&
            o[0].size == 32 && dst->kind == as::XK_REG &&
            dst->cls == as::XR_XMM && dst->size == 16) {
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
            uint8_t ops[2] = {0x0f, op};
            return as::x64_emit_form(a, F(.opsz16 = opsz16, .rep = rep,
                                          .op = ops, .nop = 2, .reg = dst->reg,
                                          .rm = o, .vex = 1, .vl = 1));
        }
        /* moves: vmovdqa/vmovdqu/vmovaps/vmovups (load 6f/28/10, store 7f/29/11), vmovd/vmovq */
        if (nops == 2 && (!strcmp(mn, "vmovdqa") || !strcmp(mn, "vmovdqu") ||
                          !strcmp(mn, "vmovaps") || !strcmp(mn, "vmovups") ||
                          !strcmp(mn, "vmovapd") || !strcmp(mn, "vmovupd"))) {
            bool dq = mn[5] == 'q', al = dq ? mn[6] == 'a' : mn[4] == 'a';
            int pp;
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
            bool store = o[1].kind != as::XK_REG;
            as::XOp *r = store ? &o[0] : &o[1], *m = store ? &o[1] : &o[0];
            uint8_t selected_2;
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
            uint8_t ops[2] = {0x0f, static_cast<uint8_t>(selected_2)};

            if (r->kind != as::XK_REG || r->cls != as::XR_XMM)
                return as::error_report(a, "invalid operand for instruction");
            if (m->kind == as::XK_EXPR)
                m->kind = as::XK_MEM;
            /* MC: a register move whose source needs VEX.B takes the store form (2-byte VEX) */
            if (!store && m->kind == as::XK_REG && (m->reg & 8) &&
                !(r->reg & 8)) {
                uint8_t selected_3;
                if (dq) {
                    selected_3 = 0x7f;
                } else if (al) {
                    selected_3 = 0x29;
                } else {
                    selected_3 = 0x11;
                }
                ops[1] = static_cast<uint8_t>(selected_3);
                return as::x64_emit_form(
                    a, F(.opsz16 = pp == 1, .rep = pp == 2 ? 0xf3 : 0,
                         .op = ops, .nop = 2, .reg = m->reg, .rm = r, .vex = 1,
                         .vl = r->size == 32));
            }
            return as::x64_emit_form(a, F(.opsz16 = pp == 1,
                                          .rep = pp == 2 ? 0xf3 : 0, .op = ops,
                                          .nop = 2, .reg = r->reg, .rm = m,
                                          .vex = 1, .vl = r->size == 32));
        }
        if (nops == 2 && (!strcmp(mn, "vmovd") || !strcmp(mn, "vmovq"))) {
            bool q = mn[4] == 'q';
            bool tox = o[1].kind == as::XK_REG && o[1].cls == as::XR_XMM;
            as::XOp *x = tox ? &o[1] : &o[0], *g = tox ? &o[0] : &o[1];
            uint8_t selected_4;
            if (tox) {
                selected_4 = 0x6e;
            } else {
                selected_4 = 0x7e;
            }
            uint8_t ops[2] = {0x0f, static_cast<uint8_t>(selected_4)};

            if (g->kind == as::XK_EXPR)
                g->kind = as::XK_MEM;
            if (q && g->kind != as::XK_REG &&
                tox) { /* vmovq m64, xmm: f3 0f 7e */
                uint8_t o2[2] = {0x0f, 0x7e};
                return as::x64_emit_form(a,
                                         F(.rep = 0xf3, .op = o2, .nop = 2,
                                           .reg = x->reg, .rm = g, .vex = 1));
            }
            if (q && g->kind != as::XK_REG &&
                !tox) { /* vmovq xmm, m64: 66 0f d6 */
                uint8_t o2[2] = {0x0f, 0xd6};
                return as::x64_emit_form(a,
                                         F(.opsz16 = 1, .op = o2, .nop = 2,
                                           .reg = x->reg, .rm = g, .vex = 1));
            }
            if (q && g->kind == as::XK_REG &&
                g->cls == as::XR_XMM) { /* vmovq xmm, xmm: f3 0f 7e */
                uint8_t o2[2] = {0x0f, 0x7e};
                return as::x64_emit_form(a, F(.rep = 0xf3, .op = o2, .nop = 2,
                                              .reg = o[1].reg, .rm = &o[0],
                                              .vex = 1));
            }
            return as::x64_emit_form(a,
                                     F(.w = q, .opsz16 = 1, .op = ops, .nop = 2,
                                       .reg = x->reg, .rm = g, .vex = 1));
        }
        /* vextracti128/vextractf128 $i, ymm, xmm/m: 66 0f3a 39/19 (reg = the ymm) */
        if (nops == 3 && o[0].kind == as::XK_IMM &&
            (!strcmp(mn, "vextracti128") || !strcmp(mn, "vextractf128"))) {
            uint8_t selected_5;
            if (mn[8] == 'i') {
                selected_5 = 0x39;
            } else {
                selected_5 = 0x19;
            }
            uint8_t ops[3] = {0x0f, 0x3a, static_cast<uint8_t>(selected_5)};
            int64_t c = 0;
            as::XForm f = F(.opsz16 = 1, .op = ops, .nop = 3, .reg = o[1].reg,
                            .rm = &o[2], .isz = 1, .vex = 1, .vl = 1);

            if (o[2].kind == as::XK_EXPR)
                o[2].kind = as::XK_MEM;
            as::x64_imm(a, &o[0], &f, &c);
            f.imm = c;
            return as::x64_emit(a, &f);
        }
        /* vpinsrq/vpinsrd $i, r/m, xmm, xmm; vpextrq/d/b $i, xmm, r/m */
        if (nops >= 3 && o[0].kind == as::XK_IMM &&
            (!strncmp(mn, "vpinsr", 6) || !strncmp(mn, "vpextr", 6)) && mn[6] &&
            !mn[7] && mn[6] != 'w') {
            bool ins = mn[2] == 'i';
            char k = mn[6];
            uint8_t selected_6;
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
            uint8_t ops[3] = {0x0f, 0x3a, static_cast<uint8_t>(selected_6)};
            int64_t c = 0;
            as::XForm f = F(.w = k == 'q', .opsz16 = 1, .op = ops, .nop = 3,
                            .isz = 1, .vex = 1);

            if (ins && nops == 4)
                f.reg = o[3].reg, f.rm = &o[1], f.vvvv = o[2].reg;
            else if (!ins && nops == 3)
                f.reg = o[1].reg, f.rm = &o[2];
            else
                return as::error_report(a, "invalid operand for instruction");
            if (f.rm->kind == as::XK_EXPR)
                VUNCONST(as::XOp *, f.rm)->kind = as::XK_MEM;
            as::x64_imm(a, &o[0], &f, &c);
            f.imm = c;
            return as::x64_emit(a, &f);
        }
        {
            int gathered = x64_gather(a, mn, o, nops);

            if (gathered != as::X64_NEXT)
                return gathered;
        }
        /* vcvtps2ph $imm, xmm/ymm, xmm/m: 66 0f3a 1d /r ib (reg = the source) */
        if (nops == 3 && !strcmp(mn, "vcvtps2ph") && o[0].kind == as::XK_IMM &&
            o[1].kind == as::XK_REG && o[1].cls == as::XR_XMM) {
            int64_t value;
            uint8_t ops[3] = {0x0f, 0x3a, 0x1d};
            as::XForm f =
                F(.opsz16 = 1, .op = ops, .nop = 3, .reg = o[1].reg,
                  .rm = &o[2], .isz = 1, .vex = 1, .vl = o[1].size == 32);

            if (!as::isconst(a, &o[0].v, &value))
                return as::error_report(a, "invalid operand for instruction");
            if (o[2].kind == as::XK_EXPR)
                o[2].kind = as::XK_MEM;
            f.imm = value;
            return as::x64_emit(a, &f);
        }
        /* vpblendvb ymm4, ymm3/m, ymm2, ymm1: 66 0f3a 4c /r is4 (vblendvps: 4a) */
        if (nops == 4 &&
            (!strcmp(mn, "vpblendvb") || !strcmp(mn, "vblendvps"))) {
            uint8_t ops[3] = {0x0f, 0x3a, 0x4c};

            if (!strcmp(mn, "vblendvps"))
                ops[2] = 0x4a;
            as::XForm f = F(.opsz16 = 1, .op = ops, .nop = 3, .reg = o[3].reg,
                            .rm = &o[1], .isz = 1, .vex = 1, .vvvv = o[2].reg,
                            .vl = o[3].size == 32);

            if (o[1].kind == as::XK_EXPR)
                o[1].kind = as::XK_MEM;
            f.imm = static_cast<int64_t>(o[0].reg << 4);
            return as::x64_emit(a, &f);
        }
    }
    return as::X64_NEXT;
}

/* The EVEX instructions (AVX-512 at 128, 256 and 512 bits, writemasks,
 * xmm16-31). */
enum X64EvexForm {
    LOAD,
    BINARY,
    TEST,
    TO_MASK,
    SHIFT,
    COMPARE,
    VECTOR_STORE,      /* vmovdqu64 zmm, m512 */
    BROADCAST,         /* the low element of an xmm register to every lane */
    MOVE_SHIFT,        /* shift by an immediate: the digit in `digit` */
    COUNT_SHIFT,       /* shift by the count in an xmm register */
    FROM_MASK,         /* a mask register's bits to a vector's lanes */
    BROADCAST_GENERAL, /* a 64-bit general register to every lane */
    BINARY_IMMEDIATE,  /* imm8, r/m, source, destination */
    UNARY_IMMEDIATE,   /* imm8, r/m, destination */
    INSERT,      /* imm8, narrow r/m, source, destination; tuple: its bytes */
    EXTRACT,     /* imm8, source, narrow r/m; tuple: its bytes */
    WIDEN,       /* half-width r/m, destination; tuple: the r/m bytes */
    NARROW,      /* source, half-width r/m (vpmovdw); tuple: the r/m bytes */
    NARROW_FROM, /* wide r/m, half-width destination (vcvtqq2ps) */
};

/* tuple: the bytes of a memory operand, the unit of disp8; 64 stands for the
 * whole vector.  prefix: 1 66, 2 f3, 3 f2. */
struct X64Evex {
    const char *name;
    uint8_t form, map, opcode, prefix, w, tuple, digit;
};

static const struct X64Evex x64_evex_instructions[] = {
    {"vpaddb", as::BINARY, 1, 0xfc, 1, 0, 64},
    {"vpaddw", as::BINARY, 1, 0xfd, 1, 0, 64},
    {"vpaddd", as::BINARY, 1, 0xfe, 1, 0, 64},
    {"vpaddq", as::BINARY, 1, 0xd4, 1, 1, 64},
    {"vpsubb", as::BINARY, 1, 0xf8, 1, 0, 64},
    {"vpsubw", as::BINARY, 1, 0xf9, 1, 0, 64},
    {"vpsubd", as::BINARY, 1, 0xfa, 1, 0, 64},
    {"vpsubq", as::BINARY, 1, 0xfb, 1, 1, 64},
    {"vpandd", as::BINARY, 1, 0xdb, 1, 0, 64},
    {"vpord", as::BINARY, 1, 0xeb, 1, 0, 64},
    {"vpxord", as::BINARY, 1, 0xef, 1, 0, 64},
    {"vpxorq", as::BINARY, 1, 0xef, 1, 1, 64},
    {"vpminsw", as::BINARY, 1, 0xea, 1, 0, 64},
    {"vpmaxsw", as::BINARY, 1, 0xee, 1, 0, 64},
    {"vpmullw", as::BINARY, 1, 0xd5, 1, 0, 64},
    {"vpmulhw", as::BINARY, 1, 0xe5, 1, 0, 64},
    {"vpmulhuw", as::BINARY, 1, 0xe4, 1, 0, 64},
    {"vpmulhrsw", as::BINARY, 2, 0x0b, 1, 0, 64},
    {"vpmulld", as::BINARY, 2, 0x40, 1, 0, 64},
    {"vpmaddwd", as::BINARY, 1, 0xf5, 1, 0, 64},
    {"vpmaddubsw", as::BINARY, 2, 0x04, 1, 0, 64},
    {"vpacksswb", as::BINARY, 1, 0x63, 1, 0, 64},
    {"vpackssdw", as::BINARY, 1, 0x6b, 1, 0, 64},
    {"vpackuswb", as::BINARY, 1, 0x67, 1, 0, 64},
    {"vpackusdw", as::BINARY, 2, 0x2b, 1, 0, 64},
    {"vpdpbusd", as::BINARY, 2, 0x50, 1, 0, 64},
    {"vaddps", as::BINARY, 1, 0x58, 0, 0, 64},
    {"vmaxps", as::BINARY, 1, 0x5f, 0, 0, 64},
    {"vminps", as::BINARY, 1, 0x5d, 0, 0, 64},
    {"vfmadd231ps", as::BINARY, 2, 0xb8, 1, 0, 64},
    {"vsqrtps", as::LOAD, 1, 0x51, 0, 0, 64},
    {"vcvtps2dq", as::LOAD, 1, 0x5b, 1, 0, 64},
    {"vcvtph2ps", as::WIDEN, 2, 0x13, 1, 0, 32},
    {"vpmovzxdq", as::WIDEN, 2, 0x35, 1, 0, 32},
    {"vpmovsxdq", as::WIDEN, 2, 0x25, 1, 0, 32},
    {"vpmovdw", as::NARROW, 2, 0x33, 2, 0, 32},
    {"vpmovqd", as::NARROW, 2, 0x35, 2, 0, 32},
    {"vpmovwb", as::NARROW, 2, 0x30, 2, 0, 32},
    {"vpmovqw", as::NARROW, 2, 0x34, 2, 0, 16},
    {"vpmovdb", as::NARROW, 2, 0x31, 2, 0, 16},
    {"vcvtuqq2ps", as::NARROW_FROM, 1, 0x7a, 3, 1, 64},
    {"vcvtqq2ps", as::NARROW_FROM, 1, 0x5b, 0, 1, 64},
    {"vcvtuqq2pd", as::LOAD, 1, 0x7a, 2, 1, 64},
    {"vcvtqq2pd", as::LOAD, 1, 0xe6, 2, 1, 64},
    {"vpermq", as::BINARY, 2, 0x36, 1, 1, 64},
    {"vpermpd", as::BINARY, 2, 0x16, 1, 1, 64},
    {"vpermd", as::BINARY, 2, 0x36, 1, 0, 64},
    {"vpermps", as::BINARY, 2, 0x16, 1, 0, 64},
    {"vpermi2pd", as::BINARY, 2, 0x77, 1, 1, 64},
    {"vcvtps2ph", as::EXTRACT, 3, 0x1d, 1, 0, 32},
    {"vcvtdq2ps", as::LOAD, 1, 0x5b, 0, 0, 64},
    {"vcvttps2dq", as::LOAD, 1, 0x5b, 2, 0, 64},
    {"vblendmps", as::BINARY, 2, 0x65, 1, 0, 64},
    {"vpblendmd", as::BINARY, 2, 0x64, 1, 0, 64},
    {"vrcp14ps", as::LOAD, 2, 0x4c, 1, 0, 64},
    {"vrsqrt14ps", as::LOAD, 2, 0x4e, 1, 0, 64},
    {"vpopcntb", as::LOAD, 2, 0x54, 1, 0, 64}, /* (AVX512_BITALG) */
    {"vpopcntw", as::LOAD, 2, 0x54, 1, 1, 64},
    {"vpopcntd", as::LOAD, 2, 0x55, 1, 0, 64}, /* (AVX512_VPOPCNTDQ) */
    {"vpopcntq", as::LOAD, 2, 0x55, 1, 1, 64},
    {"vrndscaleps", as::UNARY_IMMEDIATE, 3, 0x08, 1, 0, 64},
    {"vaddpd", as::BINARY, 1, 0x58, 1, 1, 64},
    {"vsubps", as::BINARY, 1, 0x5c, 0, 0, 64},
    {"vsubpd", as::BINARY, 1, 0x5c, 1, 1, 64},
    {"vmulps", as::BINARY, 1, 0x59, 0, 0, 64},
    {"vmulpd", as::BINARY, 1, 0x59, 1, 1, 64},
    {"vdivps", as::BINARY, 1, 0x5e, 0, 0, 64},
    {"vdivpd", as::BINARY, 1, 0x5e, 1, 1, 64},
    {"vmovdqu64", as::VECTOR_STORE, 1, 0x7f, 2, 1, 64},
    {"vmovdqu8", as::VECTOR_STORE, 1, 0x7f, 3, 0, 64},
    {"vmovdqu16", as::VECTOR_STORE, 1, 0x7f, 3, 1, 64},
    {"vmovdqu32", as::VECTOR_STORE, 1, 0x7f, 2, 0, 64},
    {"vmovdqa32", as::VECTOR_STORE, 1, 0x7f, 1, 0, 64},
    {"vmovdqa64", as::VECTOR_STORE, 1, 0x7f, 1, 1, 64},
    {"vmovups", as::VECTOR_STORE, 1, 0x11, 0, 0, 64},
    {"vmovupd", as::VECTOR_STORE, 1, 0x11, 1, 1, 64},
    {"vmovaps", as::VECTOR_STORE, 1, 0x29, 0, 0, 64},
    {"vmovapd", as::VECTOR_STORE, 1, 0x29, 1, 1, 64},
    {"vpbroadcastq", as::BROADCAST, 2, 0x59, 1, 1, 8},
    {"vpbroadcastq", as::BROADCAST_GENERAL, 2, 0x7c, 1, 1, 8},
    {"vpbroadcastd", as::BROADCAST_GENERAL, 2, 0x7c, 1, 0, 4},
    {"vpbroadcastw", as::BROADCAST_GENERAL, 2, 0x7b, 1, 0, 2},
    {"vpbroadcastb", as::BROADCAST_GENERAL, 2, 0x7a, 1, 0, 1},
    {"vpbroadcastd", as::BROADCAST, 2, 0x58, 1, 0, 4},
    {"vpbroadcastw", as::BROADCAST, 2, 0x79, 1, 0, 2},
    {"vpbroadcastb", as::BROADCAST, 2, 0x78, 1, 0, 1},
    {"vpsraw", as::MOVE_SHIFT, 1, 0x71, 1, 0, 64, 4},
    {"vpsllw", as::MOVE_SHIFT, 1, 0x71, 1, 0, 64, 6},
    {"vpslld", as::MOVE_SHIFT, 1, 0x72, 1, 0, 64, 6},
    {"vpsrld", as::MOVE_SHIFT, 1, 0x72, 1, 0, 64, 2},
    {"vpsrad", as::MOVE_SHIFT, 1, 0x72, 1, 0, 64, 4},
    {"vpsllq", as::MOVE_SHIFT, 1, 0x73, 1, 1, 64, 6},
    {"vpsrlq", as::MOVE_SHIFT, 1, 0x73, 1, 1, 64, 2},
    {"vpsllw", as::COUNT_SHIFT, 1, 0xf1, 1, 0, 16},
    {"vpslld", as::COUNT_SHIFT, 1, 0xf2, 1, 0, 16},
    {"vpsllq", as::COUNT_SHIFT, 1, 0xf3, 1, 1, 16},
    {"vpsraw", as::COUNT_SHIFT, 1, 0xe1, 1, 0, 16},
    {"vpsrad", as::COUNT_SHIFT, 1, 0xe2, 1, 0, 16},
    {"vpsrlw", as::COUNT_SHIFT, 1, 0xd1, 1, 0, 16},
    {"vpsrld", as::COUNT_SHIFT, 1, 0xd2, 1, 0, 16},
    {"vpsrlq", as::COUNT_SHIFT, 1, 0xd3, 1, 1, 16},
    {"vmovdqu64", as::LOAD, 1, 0x6f, 2, 1, 64},
    {"vmovdqu8", as::LOAD, 1, 0x6f, 3, 0, 64},
    {"vmovdqu16", as::LOAD, 1, 0x6f, 3, 1, 64},
    {"vmovdqu32", as::LOAD, 1, 0x6f, 2, 0, 64},
    {"vmovdqa32", as::LOAD, 1, 0x6f, 1, 0, 64},
    {"vmovdqa64", as::LOAD, 1, 0x6f, 1, 1, 64},
    {"vmovups", as::LOAD, 1, 0x10, 0, 0, 64},
    {"vmovupd", as::LOAD, 1, 0x10, 1, 1, 64},
    {"vmovaps", as::LOAD, 1, 0x28, 0, 0, 64},
    {"vmovapd", as::LOAD, 1, 0x28, 1, 1, 64},
    {"vbroadcasti32x4", as::LOAD, 2, 0x5a, 1, 0, 16},
    {"vpbroadcastb", as::LOAD, 2, 0x78, 1, 0, 1},
    {"vpbroadcastw", as::LOAD, 2, 0x79, 1, 0, 2},
    {"vpbroadcastd", as::LOAD, 2, 0x58, 1, 0, 4},
    {"vpbroadcastq", as::LOAD, 2, 0x59, 1, 1, 8},
    {"vpermt2d", as::BINARY, 2, 0x7e, 1, 0, 64},
    {"vpermt2q", as::BINARY, 2, 0x7e, 1, 1, 64},
    {"vpermi2d", as::BINARY, 2, 0x76, 1, 0, 64},
    {"vpermi2q", as::BINARY, 2, 0x76, 1, 1, 64},
    {"vpunpckldq", as::BINARY, 1, 0x62, 1, 0, 64},
    {"vpunpckhdq", as::BINARY, 1, 0x6a, 1, 0, 64},
    {"vpunpcklqdq", as::BINARY, 1, 0x6c, 1, 1, 64},
    {"vpunpckhqdq", as::BINARY, 1, 0x6d, 1, 1, 64},
    {"vshufps", as::BINARY_IMMEDIATE, 1, 0xc6, 0, 0, 64},
    {"vshufpd", as::BINARY_IMMEDIATE, 1, 0xc6, 1, 1, 64},
    {"vpermt2b", as::BINARY, 2, 0x7d, 1, 0, 64},
    {"vpermb", as::BINARY, 2, 0x8d, 1, 0, 64},
    {"vpandq", as::BINARY, 1, 0xdb, 1, 1, 64},
    {"vporq", as::BINARY, 1, 0xeb, 1, 1, 64},
    {"vpshufb", as::BINARY, 2, 0x00, 1, 0, 64},
    {"vpsrlw", as::SHIFT, 1, 0x71, 1, 0, 64},
    {"vptestmb", as::TEST, 2, 0x26, 1, 0, 64},
    {"vpcmpeqb", as::TEST, 1, 0x74, 1, 0, 64},
    {"vpcmpub", as::COMPARE, 3, 0x3e, 1, 0, 64},
    {"vpcmpb", as::COMPARE, 3, 0x3f, 1, 0, 64},
    {"vpcmpuw", as::COMPARE, 3, 0x3e, 1, 1, 64},
    {"vpcmpw", as::COMPARE, 3, 0x3f, 1, 1, 64},
    {"vpcmpud", as::COMPARE, 3, 0x1e, 1, 0, 64},
    {"vpcmpd", as::COMPARE, 3, 0x1f, 1, 0, 64},
    {"vpcmpuq", as::COMPARE, 3, 0x1e, 1, 1, 64},
    {"vpcmpq", as::COMPARE, 3, 0x1f, 1, 1, 64},
    {"vpmovb2m", as::TO_MASK, 2, 0x29, 2, 0, 64},
    {"vpcmpeqw", as::TEST, 1, 0x75, 1, 0, 64},
    {"vpcmpgtb", as::TEST, 1, 0x64, 1, 0, 64},
    {"vpcmpgtw", as::TEST, 1, 0x65, 1, 0, 64},
    {"vpcmpeqd", as::TEST, 1, 0x76, 1, 0, 64},
    {"vpcmpgtd", as::TEST, 1, 0x66, 1, 0, 64},
    {"vpmovm2b", as::FROM_MASK, 2, 0x28, 2, 0, 64},
    {"vpmovm2w", as::FROM_MASK, 2, 0x28, 2, 1, 64},
    {"vpmovm2d", as::FROM_MASK, 2, 0x38, 2, 0, 64},
    {"vpmovm2q", as::FROM_MASK, 2, 0x38, 2, 1, 64},
    {"vcmpps", as::COMPARE, 1, 0xc2, 0, 0, 64},
    {"vcmppd", as::COMPARE, 1, 0xc2, 1, 1, 64},
    {"vaesenc", as::BINARY, 2, 0xdc, 1, 0, 64},
    {"vaesenclast", as::BINARY, 2, 0xdd, 1, 0, 64},
    {"vaesdec", as::BINARY, 2, 0xde, 1, 0, 64},
    {"vaesdeclast", as::BINARY, 2, 0xdf, 1, 0, 64},
    {"vpandnd", as::BINARY, 1, 0xdf, 1, 0, 64},
    {"vpandnq", as::BINARY, 1, 0xdf, 1, 1, 64},
    {"vpternlogd", as::BINARY_IMMEDIATE, 3, 0x25, 1, 0, 64},
    {"vpternlogq", as::BINARY_IMMEDIATE, 3, 0x25, 1, 1, 64},
    {"vpclmulqdq", as::BINARY_IMMEDIATE, 3, 0x44, 1, 0, 64},
    {"valignd", as::BINARY_IMMEDIATE, 3, 0x03, 1, 0, 64},
    {"valignq", as::BINARY_IMMEDIATE, 3, 0x03, 1, 1, 64},
    {"vshuff32x4", as::BINARY_IMMEDIATE, 3, 0x23, 1, 0, 64},
    {"vshuff64x2", as::BINARY_IMMEDIATE, 3, 0x23, 1, 1, 64},
    {"vshufi32x4", as::BINARY_IMMEDIATE, 3, 0x43, 1, 0, 64},
    {"vshufi64x2", as::BINARY_IMMEDIATE, 3, 0x43, 1, 1, 64},
    {"vpshufd", as::UNARY_IMMEDIATE, 1, 0x70, 1, 0, 64},
    {"vinsertf32x4", as::INSERT, 3, 0x18, 1, 0, 16},
    {"vextractf32x4", as::EXTRACT, 3, 0x19, 1, 0, 16},
    {"vinsertf64x2", as::INSERT, 3, 0x18, 1, 1, 16},
    {"vextractf64x2", as::EXTRACT, 3, 0x19, 1, 1, 16},
    {"vinsertf32x8", as::INSERT, 3, 0x1a, 1, 0, 32},
    {"vextractf32x8", as::EXTRACT, 3, 0x1b, 1, 0, 32},
    {"vinsertf64x4", as::INSERT, 3, 0x1a, 1, 1, 32},
    {"vextractf64x4", as::EXTRACT, 3, 0x1b, 1, 1, 32},
    {"vinserti32x4", as::INSERT, 3, 0x38, 1, 0, 16},
    {"vextracti32x4", as::EXTRACT, 3, 0x39, 1, 0, 16},
    {"vinserti64x2", as::INSERT, 3, 0x38, 1, 1, 16},
    {"vextracti64x2", as::EXTRACT, 3, 0x39, 1, 1, 16},
    {"vinserti32x8", as::INSERT, 3, 0x3a, 1, 0, 32},
    {"vextracti32x8", as::EXTRACT, 3, 0x3b, 1, 0, 32},
    {"vinserti64x4", as::INSERT, 3, 0x3a, 1, 1, 32},
    {"vextracti64x4", as::EXTRACT, 3, 0x3b, 1, 1, 32},
    {"vbroadcasti64x2", as::LOAD, 2, 0x5a, 1, 1, 16},
    {"vbroadcasti32x8", as::LOAD, 2, 0x5b, 1, 0, 32},
    {"vbroadcasti64x4", as::LOAD, 2, 0x5b, 1, 1, 32},
    {"vpsraq", as::MOVE_SHIFT, 1, 0x72, 1, 1, 64, 4},
    {"vprold", as::MOVE_SHIFT, 1, 0x72, 1, 0, 64, 1},
    {"vprolq", as::MOVE_SHIFT, 1, 0x72, 1, 1, 64, 1},
    {"vprord", as::MOVE_SHIFT, 1, 0x72, 1, 0, 64, 0},
    {"vprorq", as::MOVE_SHIFT, 1, 0x72, 1, 1, 64, 0},
    {"vpsraq", as::COUNT_SHIFT, 1, 0xe2, 1, 1, 16},
};

static bool x64_is_vector(const as::XOp *o)
{
    return o->kind == as::XK_REG &&
           (o->cls == as::XR_XMM || o->cls == as::XR_ZMM);
}

/* a vector register of that many bytes, without a writemask */
static bool x64_is_plain_vector(const as::XOp *o, int bytes)
{
    return x64_is_vector(o) && o->size == bytes && !o->mask;
}

/* o as memory, or else a plain vector register of that many bytes */
static bool x64_vector_or_memory(as::XOp *o, int bytes)
{
    if (o->kind == as::XK_EXPR)
        o->kind = as::XK_MEM;
    if (o->kind == as::XK_MEM)
        return !o->mask;
    return x64_is_plain_vector(o, bytes);
}

static bool x64_is_mask(const as::XOp *o)
{
    return o->kind == as::XK_REG && o->cls == as::XR_MASK;
}

/* the operands of one form into f; false: not this form's */
static bool x64_evex_operands(as::Context *a, const struct X64Evex *in,
                              as::XOp *o, int n, as::XForm *f)
{
    int form = in->form;
    int immediate = form == as::SHIFT || form == as::COMPARE ||
                    form == as::MOVE_SHIFT || form == as::BINARY_IMMEDIATE ||
                    form == as::UNARY_IMMEDIATE || form == as::INSERT ||
                    form == as::EXTRACT;
    int count = 2 + immediate;

    if (form == as::BINARY || form == as::TEST || form == as::COMPARE ||
        form == as::COUNT_SHIFT || form == as::BINARY_IMMEDIATE ||
        form == as::INSERT)
        count++;
    if (n != count)
        return false;
    if (immediate) {
        int64_t value;

        if (o->kind != as::XK_IMM || !as::isconst(a, &o->v, &value))
            return false;
        f->isz = 1;
        f->imm = value;
    }
    as::XOp *rm = &o[immediate], *dst = &o[n - 1], *source = nullptr,
            *wide = dst;

    if (count - immediate == 3)
        source = &o[immediate + 1];
    switch (form) {
    case as::TEST:
    case as::COMPARE:
        wide = source;
        break;
    case as::TO_MASK:
    case as::EXTRACT:
    case as::NARROW:
    case as::NARROW_FROM:
        wide = rm;
        break;
    case as::VECTOR_STORE:
        wide = rm;
        break;
    default:
        break;
    }
    if (!x64_is_vector(wide))
        return false;
    int bytes = wide->size;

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
        if (in->tuple != 64 || form == as::LOAD || form == as::VECTOR_STORE ||
            rm->broadcast * element != bytes)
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
    case as::VECTOR_STORE:
        if (dst->kind != as::XK_MEM && dst->kind != as::XK_EXPR)
            return false;
        if (dst->kind == as::XK_EXPR)
            dst->kind = as::XK_MEM;
        f->reg = rm->reg;
        f->rm = dst;
        return !dst->zero && !rm->mask;
    case as::NARROW:
        if (rm->mask || bytes <= in->tuple)
            return false;
        f->reg = rm->reg;
        f->rm = dst;
        if (dst->kind == as::XK_EXPR)
            dst->kind = as::XK_MEM;
        if (dst->kind == as::XK_MEM)
            return !dst->zero;
        return x64_is_vector(dst) && dst->size == in->tuple;
    case as::EXTRACT:
        if (rm->mask || bytes <= in->tuple)
            return false;
        f->reg = rm->reg;
        f->rm = dst;
        if (dst->kind == as::XK_EXPR)
            dst->kind = as::XK_MEM;
        if (dst->kind == as::XK_MEM)
            return !dst->zero;
        return x64_is_vector(dst) && dst->size == in->tuple;
    default:
        break;
    }
    if (form == as::TEST || form == as::COMPARE || form == as::TO_MASK) {
        if (!x64_is_mask(dst) || dst->zero)
            return false;
    } else if (form == as::NARROW_FROM) {
        if (!x64_is_vector(dst) || dst->size * 2 != bytes)
            return false;
    } else if (!x64_is_vector(dst) || dst->size != bytes)
        return false;
    switch (form) {
    case as::FROM_MASK:
        return x64_is_mask(rm) && !rm->mask;
    case as::TO_MASK:
        return x64_is_plain_vector(rm, bytes);
    case as::BROADCAST:
        return x64_is_plain_vector(rm, 16);
    case as::BROADCAST_GENERAL:
        /* b, w and d take a 32-bit register, q a 64-bit one */
        if (in->w)
            return rm->kind == as::XK_REG && rm->cls == as::XR_GPR &&
                   rm->size == 8;
        return rm->kind == as::XK_REG && rm->cls == as::XR_GPR && rm->size == 4;
    case as::COUNT_SHIFT:
        return x64_vector_or_memory(rm, 16);
    case as::WIDEN:
        return bytes == 64 && x64_vector_or_memory(rm, 32);
    case as::NARROW_FROM:
        return x64_vector_or_memory(rm, bytes);
    case as::INSERT:
        return bytes > in->tuple && x64_vector_or_memory(rm, in->tuple);
    case as::LOAD:
        /* a broadcast from memory */
        if (in->tuple != 64) {
            if (rm->kind == as::XK_EXPR)
                rm->kind = as::XK_MEM;
            return rm->kind == as::XK_MEM && !rm->mask;
        }
        return x64_vector_or_memory(rm, bytes);
    case as::SHIFT:
        f->reg = 2, f->vvvv = dst->reg;
        break;
    case as::MOVE_SHIFT: /* $imm, src, dst: dst in vvvv */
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
    uint8_t opcode[2] = {0x0f, 0x90};
    as::XForm f = F(.op = opcode, .nop = 2, .vex = 1);
    as::XOp *source = &o[0], *to = &o[1];

    if (!x64_mask_size(letter, &f))
        return as::error_report(a, "invalid instruction mnemonic");
    bool general = (source->kind == as::XK_REG && source->cls == as::XR_GPR) ||
                   (to->kind == as::XK_REG && to->cls == as::XR_GPR);

    if (general) {
        /* d and q move through f2, b through 66, w with no prefix */
        if (letter == 'd' || letter == 'q') {
            f.opsz16 = 0;
            f.rep = 0xf2;
            f.w = letter == 'q';
        }
        opcode[1] = 0x92;
        if (to->kind == as::XK_REG && to->cls == as::XR_GPR)
            opcode[1] = 0x93;
        as::XOp *reg = source;

        if (opcode[1] == 0x93)
            reg = to;
        else if (!x64_is_plain_mask(to))
            return as::error_report(a, "invalid operand for instruction");
        if (opcode[1] == 0x93 && !x64_is_plain_mask(source))
            return as::error_report(a, "invalid operand for instruction");
        if (reg->size != 4 && !(letter == 'q' && reg->size == 8))
            return as::error_report(a, "invalid operand for instruction");
        f.reg = to->reg;
        f.rm = source;
        return as::x64_emit(a, &f);
    }
    if (source->kind == as::XK_EXPR)
        source->kind = as::XK_MEM;
    if (to->kind == as::XK_EXPR)
        to->kind = as::XK_MEM;
    if (x64_is_plain_mask(to) &&
        (source->kind == as::XK_MEM || x64_is_plain_mask(source))) {
        f.reg = to->reg;
        f.rm = source;
        return as::x64_emit(a, &f);
    }
    if (x64_is_plain_mask(source) && to->kind == as::XK_MEM) {
        opcode[1] = 0x91;
        f.reg = source->reg;
        f.rm = to;
        return as::x64_emit(a, &f);
    }
    return as::error_report(a, "invalid operand for instruction");
}

static int x64_mask_instruction(as::Context *a, const char *mn, as::XOp *o,
                                int n)
{
    static const struct {
        const char *name;
        uint8_t opcode, operands;
    } instructions[] = {
        {"kand", 0x41, 3},  {"kandn", 0x42, 3},   {"kor", 0x45, 3},
        {"kxnor", 0x46, 3}, {"kxor", 0x47, 3},    {"kadd", 0x4a, 3},
        {"knot", 0x44, 2},  {"kortest", 0x98, 2}, {"ktest", 0x99, 2},
    };
    static const struct {
        const char *name;
        char size;
    } unpacks[] = {{"kunpckbw", 'b'}, {"kunpckwd", 'w'}, {"kunpckdq", 'q'}};
    size_t length = strlen(mn);

    if (*mn != 'k' || length < 4)
        return as::X64_NEXT;
    if (n == 2 && length == 5 && !strncmp(mn, "kmov", 4))
        return x64_mask_move(a, mn[4], o);
    uint8_t opcode[2] = {0x0f, 0};
    as::XForm f = F(.op = opcode, .nop = 2, .vex = 1);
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
        return as::X64_NEXT;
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
    static const struct {
        const char *n;
        uint8_t op, w;
    } gathers[] = {{"vpgatherdd", 0x90, 0},
                   {"vgatherdps", 0x92, 0},
                   {"vpgatherdq", 0x90, 1},
                   {"vgatherdpd", 0x92, 1}};
    auto vector_register = [](const as::XOp *r) {
        return r->kind == as::XK_REG &&
               (r->cls == as::XR_XMM || r->cls == as::XR_ZMM);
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
        if (mem->kind == as::XK_EXPR)
            mem->kind = as::XK_MEM;
        if (mem->kind != as::XK_MEM || !mem->vsib || !vector_register(gdst) ||
            (mask && !vector_register(mask)))
            return as::error_report(a, "invalid operand for instruction");
        uint8_t ops[3] = {0x0f, 0x38, gather.op};
        as::XForm f = F(.opsz16 = 1, .op = ops, .nop = 3, .reg = gdst->reg,
                        .rm = mem, .vex = 1, .w = gather.w);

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
    return as::X64_NEXT;
}

/* the EVEX table's instruction mn for these operands */
static int x64_evex_table(as::Context *a, const char *mn, as::XOp *o, int n)
{
    for (const struct X64Evex &in : x64_evex_instructions) {
        if (strcmp(mn, in.name))
            continue;
        uint8_t bytes[] = {0x0f, 0x38, in.opcode};
        as::XForm f = F(.w = in.w, .opsz16 = in.prefix == 1, .op = bytes,
                        .nop = 3, .tuple = in.tuple, .vex = 1);

        if (in.map == 3)
            bytes[1] = 0x3a;
        if (in.map == 1)
            bytes[1] = in.opcode, f.nop = 2;
        if (in.prefix == 2)
            f.rep = 0xf3;
        if (in.prefix == 3)
            f.rep = 0xf2;
        /* one mnemonic, several forms: take the one the operands have */
        if (x64_evex_operands(a, &in, o, n, &f))
            return as::x64_emit(a, &f);
    }
    return as::error_report(a, "unsupported operands for '%s'", mn);
}

/* MC's aliases vpcmp{eq,lt,le,neq,nlt,nle}{b,ub,w,uw,d,ud,q,uq}: vpcmp{,u}
   {b,w,d,q} with the predicate as its immediate (BLAKE3's vpcmpltud).
   vpcmpeq{b,w,d,q} are instructions of their own (TEST); X64_NEXT for a
   mnemonic that is none of these */
static int x64_compare_alias(as::Context *a, const char *mn, as::XOp *o, int n)
{
    static const struct {
        const char *name;
        uint8_t predicate;
    } predicates[] = {{"neq", 4}, {"nlt", 5}, {"nle", 6},
                      {"eq", 0},  {"lt", 1},  {"le", 2}};
    static const char *const elements[] = {"ub", "uw", "ud", "uq",
                                           "b",  "w",  "d",  "q"};
    if (strncmp(mn, "vpcmp", 5) || n != 3)
        return as::X64_NEXT;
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
                return as::X64_NEXT;
            char name[16] = "vpcmp";
            strcat(name, element);
            as::XOp operands[4] = {};
            operands[0].kind = as::XK_IMM;
            operands[0].v.c = p.predicate;
            for (int i = 0; i < n; i++)
                operands[i + 1] = o[i];
            return x64_evex_table(a, name, operands, n + 1);
        }
    }
    return as::X64_NEXT;
}

VPRIV int x64_i_avx512(as::Context *a, char *mn, as::XOp *o, int n)
{
    int mask = x64_mask_instruction(a, mn, o, n);

    if (mask != as::X64_NEXT)
        return mask;
    mask = x64_gather(a, mn, o, n);
    if (mask != as::X64_NEXT)
        return mask;
    mask = x64_compare_alias(a, mn, o, n);
    if (mask != as::X64_NEXT)
        return mask;
    return x64_evex_table(a, mn, o, n);
}

} // namespace as
