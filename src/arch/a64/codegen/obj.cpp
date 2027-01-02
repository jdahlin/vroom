/* vcc code generator: object backend: records -> machine code */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

static uint32_t a64_commit_label(CodegenCommitContext *context, uint32_t fid,
                                 uint32_t l)
{
    if (context->label_serials[l] == context->serial)
        return context->label_symbols[l];
    context->name_buffer.n = 0;
    a64_print_label(&context->name_buffer, fid, l);
    context->label_serials[l] = context->serial;
    return context->label_symbols[l] =
               as::symbol_by_name(context->assembler, context->name_buffer.p,
                                  context->name_buffer.n);
}

static unsigned a64_encode_move_immediate(uint32_t *w, int rd, int x,
                                          uint64_t v)
{
    int nz = 0, nf = 0, chunks = x ? 4 : 2, n = 0;
    bool neg = false, first = true;
    uint64_t mask = 0;
    if (x) {
        mask = ~0ull;
    } else {
        mask = 0xffffffffull;
    }

    v &= mask;
    for (int i = 0; i < chunks; i++) {
        auto h = static_cast<uint16_t>(v >> (16 * i));

        nz += h != 0;
        nf += h == 0xffff;
    }
    if (nz <= 1 || (chunks - nf) <= 1 ||
        a64_logical_immediate_is_encodable(v, x)) {
        /* mov: movz, movn, or orr with a bitmask immediate (as.c mov_imm) */
        unsigned hw = 0;

        if (rd != Sp) {
            for (hw = 0; hw < static_cast<unsigned>(chunks); hw++)
                if (!(v & ~(0xffffull << 16 * hw))) {
                    w[0] = a64_movz(
                        x, static_cast<unsigned>(rd),
                        static_cast<unsigned>(v >> 16 * hw) & 0xffff, hw);
                    return 1;
                }
            for (hw = 0; hw < static_cast<unsigned>(chunks); hw++)
                if (!(~v & mask & ~(0xffffull << 16 * hw))) {
                    w[0] = a64_movn(
                        x, static_cast<unsigned>(rd),
                        static_cast<unsigned>(~v >> 16 * hw) & 0xffff, hw);
                    return 1;
                }
        }
        w[0] = a64_logic_imm(x, 1, static_cast<unsigned>(rd) & 31, 31,
                             static_cast<unsigned>(a64_logimm(v, x)));
        return 1;
    }
    neg = nf > nz;
    for (int i = 0; i < chunks; i++) {
        auto h = static_cast<uint16_t>(v >> (16 * i));

        int selected = 0;
        if (neg) {
            selected = 0xffff;
        } else {
            selected = 0;
        }
        if (h == selected)
            continue;
        if (first) {
            if (neg) {
                w[n++] = a64_movn(x, static_cast<unsigned>(rd),
                                  static_cast<uint16_t>(~h),
                                  static_cast<unsigned>(i));
            } else {
                w[n++] = a64_movz(x, static_cast<unsigned>(rd), h,
                                  static_cast<unsigned>(i));
            }
            first = false;
        } else {
            w[n++] = a64_movk(x, static_cast<unsigned>(rd), h,
                              static_cast<unsigned>(i));
        }
    }
    return static_cast<unsigned>(n);
}

static inline unsigned a64_encode_register_field(int r)
{
    if (r == Sp) {
        return 31u;
    }
    return static_cast<unsigned>(r) & 31;

} /* SP and ZR are both 31 */

/* add/sub (register), the extended form when sp is involved (as.c addsub_reg) */
static uint32_t a64_encode_add_subtract_register(int sf, int op, int s, int rd,
                                                 int rn, int rm, unsigned kind,
                                                 unsigned amt)
{
    if (kind >= 8) /* extended register: option kind - 8 */
        return 0x0b200000u | static_cast<uint32_t>(sf) << 31 |
               static_cast<uint32_t>(op) << 30 |
               static_cast<uint32_t>(s) << 29 |
               a64_encode_register_field(rm) << 16 | (kind - 8) << 13 |
               (amt & 7) << 10 | a64_encode_register_field(rn) << 5 |
               a64_encode_register_field(rd);
    if (rd == Sp || rn == Sp)
        return 0x0b200000u | static_cast<uint32_t>(sf) << 31 |
               static_cast<uint32_t>(op) << 30 |
               static_cast<uint32_t>(s) << 29 |
               a64_encode_register_field(rm) << 16 | (sf ? 3u : 2u) << 13 |
               (amt & 7) << 10 | a64_encode_register_field(rn) << 5 |
               a64_encode_register_field(rd);
    return a64_addsub_reg(sf, op, s, a64_encode_register_field(rd),
                          a64_encode_register_field(rn),
                          a64_encode_register_field(rm), kind, amt);
}

static constexpr uint8_t a64_load_opcodes[4][3] = {
    {1, 2, 3}, {1, 2, 3}, {1, 2, 1}, {1, 1, 1}};

/* encode one record into w (returns the word count; the fixup, if any, in *f) */
static unsigned a64_encode_record(const A64Record *i, uint32_t *w,
                                  CodegenCommitFixup *f, const uint32_t *loff,
                                  uint32_t at)
{
    int sf = i->size;

    f->type = 0;
    switch (i->opcode) {
    case A64OpLabel:
    case A64OpRaw:
    case A64OpNop:
    case IMovsp:
        return 0;
    case A64OpAdd:
    case A64OpSub:
    case A64OpAdds:
    case A64OpSubs: {
        unsigned int kind = 0;
        if (i->shift || i->condition >= 8) {
            kind = i->condition;
        } else {
            kind = 0;
        }
        w[0] = a64_encode_add_subtract_register(
            sf, i->opcode == A64OpSub || i->opcode == A64OpSubs,
            i->opcode == A64OpAdds || i->opcode == A64OpSubs, i->rd, i->rn,
            i->rm, kind, i->shift);
    }
        return 1;
    case A64OpAnd:
    case A64OpOrr:
    case A64OpEor:
    case A64OpAnds:
    case A64OpBic:
    case A64OpOrn:
    case A64OpEon:
    case A64OpBics: {
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static constexpr auto opc =
            common::indexed_table<uint8_t, (A64OpBics) + 1>({{A64OpAnd, 0},
                                                             {A64OpOrr, 1},
                                                             {A64OpEor, 2},
                                                             {A64OpAnds, 3},
                                                             {A64OpBic, 0},
                                                             {A64OpOrn, 1},
                                                             {A64OpEon, 2},
                                                             {A64OpBics, 3}});

        w[0] = a64_logic_reg(sf, opc[i->opcode], i->opcode >= A64OpBic,
                             a64_encode_register_field(i->rd),
                             a64_encode_register_field(i->rn),
                             a64_encode_register_field(i->rm),
                             i->shift ? i->condition : 0, i->shift);
        return 1;
    }
    case A64OpAdc:
    case A64OpSbc:
    case A64OpAdcs:
    case A64OpSbcs: {
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static constexpr auto b =
            common::indexed_table<uint32_t, (A64OpSbcs) + 1>(
                {{A64OpAdc, 0x1a000000},
                 {A64OpSbc, 0x5a000000},
                 {A64OpAdcs, 0x3a000000},
                 {A64OpSbcs, 0x7a000000}});

        w[0] = b[i->opcode] | static_cast<uint32_t>(sf) << 31 |
               a64_encode_register_field(i->rm) << 16 |
               a64_encode_register_field(i->rn) << 5 |
               a64_encode_register_field(i->rd);
        return 1;
    }
    case A64OpAddi:
    case A64OpSubi:
    case A64OpAddsi:
    case A64OpSubsi: {
        int64_t v = i->immediate;
        bool flags = i->opcode == A64OpAddsi || i->opcode == A64OpSubsi;
        bool sub = i->opcode == A64OpSubi || i->opcode == A64OpSubsi;
        unsigned n = 0;

        /* Flipping ADD/SUB at signed minimum changes the overflow flag. */
        if (v < 0 && v != INT64_MIN &&
            (sf || !flags ||
             static_cast<uint32_t>(v) != UINT32_C(0x80000000))) {
            v = -v;
            sub = !sub;
        }
        if (!sf)
            v &= 0xffffffff;
        if (v >= 0 && (v < 4096 || ((v & 0xfff) == 0 && v < (1 << 24)) ||
                       (!flags && v < (1 << 24)))) {
            int rn = i->rn;

            n = 0;
            if (v >= 4096 && (v & 0xfff)) {
                w[n++] = a64_addsub_imm(sf, sub, flags,
                                        a64_encode_register_field(i->rd),
                                        a64_encode_register_field(rn),
                                        static_cast<unsigned>(v >> 12), 1);
                rn = i->rd;
                v &= 0xfff;
            }
            if ((v & 0xfff) == 0 && v)
                w[n++] = a64_addsub_imm(sf, sub, flags,
                                        a64_encode_register_field(i->rd),
                                        a64_encode_register_field(rn),
                                        static_cast<unsigned>(v >> 12), 1);
            else
                w[n++] = a64_addsub_imm(
                    sf, sub, flags, a64_encode_register_field(i->rd),
                    a64_encode_register_field(rn), static_cast<unsigned>(v), 0);
            return n;
        }
        n = a64_encode_move_immediate(w, RX17, sf, static_cast<uint64_t>(v));
        w[n] = a64_encode_add_subtract_register(sf, sub, flags, i->rd, i->rn,
                                                RX17, 0, 0);
        return n + 1;
    }
    case A64OpAndi:
    case A64OpOrri:
    case A64OpEori:
    case A64OpAndsi: {
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static constexpr auto opc =
            common::indexed_table<uint8_t, (A64OpAndsi) + 1>({{A64OpAndi, 0},
                                                              {A64OpOrri, 1},
                                                              {A64OpEori, 2},
                                                              {A64OpAndsi, 3}});
        uint64_t v = 0;
        if (sf) {
            v = static_cast<uint64_t>(i->immediate);
        } else {
            v = static_cast<uint32_t>(i->immediate);
        }

        w[0] =
            a64_logic_imm(sf, opc[i->opcode], a64_encode_register_field(i->rd),
                          a64_encode_register_field(i->rn),
                          static_cast<unsigned>(a64_logimm(v, sf)));
        return 1;
    }
    case A64OpMovi:
        return a64_encode_move_immediate(w, i->rd, sf,
                                         static_cast<uint64_t>(i->immediate));
    case A64OpMov:
        if (i->rd == Sp || i->rn == Sp)
            w[0] = a64_addsub_imm(sf, 0, 0, a64_encode_register_field(i->rd),
                                  a64_encode_register_field(i->rn), 0, 0);
        else
            w[0] = a64_logic_reg(sf, 1, 0, a64_encode_register_field(i->rd), 31,
                                 a64_encode_register_field(i->rn), 0, 0);
        return 1;
    case A64OpMadd:
    case A64OpMsub:
        w[0] = a64_madd(
            sf, i->opcode == A64OpMsub, a64_encode_register_field(i->rd),
            a64_encode_register_field(i->rn), a64_encode_register_field(i->rm),
            a64_encode_register_field(i->ra));
        return 1;
    case A64OpSdiv:
    case A64OpUdiv:
    case A64OpLslv:
    case A64OpLsrv:
    case A64OpAsrv: {
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static constexpr auto opc =
            common::indexed_table<uint8_t, (A64OpAsrv) + 1>({{A64OpSdiv, 3},
                                                             {A64OpUdiv, 2},
                                                             {A64OpLslv, 8},
                                                             {A64OpLsrv, 9},
                                                             {A64OpAsrv, 10}});

        w[0] = a64_dp2(sf, opc[i->opcode], a64_encode_register_field(i->rd),
                       a64_encode_register_field(i->rn),
                       a64_encode_register_field(i->rm));
        return 1;
    }
    case A64OpSmulh:
    case A64OpUmulh:
        w[0] = (i->opcode == A64OpSmulh ? 0x9b407c00u : 0x9bc07c00u) |
               a64_encode_register_field(i->rm) << 16 |
               a64_encode_register_field(i->rn) << 5 |
               a64_encode_register_field(i->rd);
        return 1;
    case A64OpSbfm:
    case A64OpUbfm:
    case A64OpBfm:
        w[0] = a64_bfm(sf,
                       i->opcode == A64OpSbfm  ? 0
                       : i->opcode == A64OpBfm ? 1
                                               : 2,
                       a64_encode_register_field(i->rd),
                       a64_encode_register_field(i->rn),
                       static_cast<unsigned>(i->immediate), i->shift);
        return 1;
    case A64OpCsel:
    case A64OpCsinc:
    case A64OpCsinv:
    case A64OpCsneg:
        w[0] = a64_csel(sf, i->opcode == A64OpCsinv || i->opcode == A64OpCsneg,
                        i->opcode == A64OpCsinc || i->opcode == A64OpCsneg,
                        a64_encode_register_field(i->rd),
                        a64_encode_register_field(i->rn),
                        a64_encode_register_field(i->rm), i->condition);
        return 1;
    case A64OpClz:
    case A64OpCls:
    case A64OpRbit:
    case A64OpRev:
    case A64OpRev16:
    case A64OpRev32: {
        uint32_t b = 0;

        switch (i->opcode) {
        case A64OpClz:
            b = 0x5ac01000u | static_cast<uint32_t>(sf) << 31;
            break;
        case A64OpCls:
            b = 0x5ac01400u | static_cast<uint32_t>(sf) << 31;
            break;
        case A64OpRbit:
            b = 0x5ac00000u | static_cast<uint32_t>(sf) << 31;
            break;
        case A64OpRev:
            b = 0x5ac00800u | static_cast<uint32_t>(sf) << 31 |
                (sf ? 0x400u : 0);
            break;
        case A64OpRev16:
            b = 0x5ac00400u | static_cast<uint32_t>(sf) << 31;
            break;
        default:
            b = 0xdac00800u;
            break;
        }
        w[0] = b | a64_encode_register_field(i->rn) << 5 |
               a64_encode_register_field(i->rd);
        return 1;
    }
    case A64OpLd:
    case A64OpSt:
    case A64OpLdf:
    case A64OpStf: {
        int64_t off = i->immediate;
        int sz = i->size, base = i->rn,
            v = i->opcode == A64OpLdf || i->opcode == A64OpStf;
        unsigned n = 0, opc = i->opcode == A64OpSt || i->opcode == A64OpStf ? 0
                              : v ? 1
                                  : a64_load_opcodes[sz][i->condition];
        auto size = static_cast<unsigned>(sz);
        if (sz ==
            4) { /* (q: the size's two bits are 0, the opcode's upper one set) */
            size = 0;
            opc |= 2;
        }
        bool scaled =
            off >= 0 && (off & ((1 << sz) - 1)) == 0 && (off >> sz) < 4096;

        if (!scaled && !(off >= -256 && off < 256)) {
            n = a64_encode_move_immediate(w, RX17, 1,
                                          static_cast<uint64_t>(off));
            w[n++] = a64_encode_add_subtract_register(1, 0, 0, RX17, base, RX17,
                                                      0, 0);
            base = RX17;
            off = 0;
            scaled = true;
        }
        if (scaled) {
            w[n++] =
                a64_ldst_uoff(size, v, opc, a64_encode_register_field(i->rd),
                              a64_encode_register_field(base),
                              static_cast<unsigned>(off >> sz));
        } else {
            w[n++] = a64_ldst_imm9(
                size, v, opc, 0, a64_encode_register_field(i->rd),
                a64_encode_register_field(base), static_cast<int>(off));
        }
        return n;
    }
    case A64OpSmaddl:
    case A64OpUmaddl:
        w[0] = (i->opcode == A64OpSmaddl ? 0x9b200000u : 0x9ba00000u) |
               a64_encode_register_field(i->rm) << 16 |
               a64_encode_register_field(i->ra) << 10 |
               a64_encode_register_field(i->rn) << 5 |
               a64_encode_register_field(i->rd);
        return 1;
    case A64OpLdx:
    case A64OpStx: /* register offset */
        w[0] = static_cast<uint32_t>(i->size) << 30 | 0x38200800u |
               static_cast<unsigned>(
                   (i->opcode == A64OpStx
                        ? 0
                        : a64_load_opcodes[i->size][i->condition])
                   << 22) |
               a64_encode_register_field(i->rm) << 16 |
               static_cast<uint32_t>(i->ra) << 13 | (i->shift ? 1u << 12 : 0) |
               a64_encode_register_field(i->rn) << 5 |
               a64_encode_register_field(i->rd);
        return 1;
    case A64OpLdp:
    case A64OpStp: {
        struct Form {
            unsigned opcode;
            int is_float, size;
        };
        static constexpr std::array<Form, 6> forms = {
            Form{.opcode = 2, .is_float = 0, .size = 8},
            Form{.opcode = 0, .is_float = 0, .size = 4},
            Form{.opcode = 1, .is_float = 0, .size = 4},
            Form{.opcode = 0, .is_float = 1, .size = 4},
            Form{.opcode = 1, .is_float = 1, .size = 8},
            Form{.opcode = 2, .is_float = 1, .size = 16}};
        const Form &form = forms[i->shift];
        w[0] = a64_ldstp(
            form.opcode, form.is_float,
            i->condition == 0   ? 2
            : i->condition == 1 ? 3
                                : 1,
            i->opcode == A64OpLdp, a64_encode_register_field(i->rd),
            a64_encode_register_field(i->ra), a64_encode_register_field(i->rn),
            static_cast<int>(i->immediate / form.size));
        return 1;
    }
    case A64OpAdrp:
        w[0] = 0x90000000u | a64_encode_register_field(i->rd);
        *f = VCC_LITERAL(CodegenCommitFixup, 0, 0, RAarch64AdrPrelPgHi21,
                         i->reference, i->offset);
        return 1;
    case A64OpAddlo:
        w[0] = a64_addsub_imm(1, 0, 0, a64_encode_register_field(i->rd),
                              a64_encode_register_field(i->rn), 0, 0);
        *f = VCC_LITERAL(CodegenCommitFixup, 0, 0, RAarch64AddAbsLo12Nc,
                         i->reference, i->offset);
        return 1;
    case A64OpLdlo:
    case A64OpStlo: {
        static const auto lo12 = std::to_array<const uint32_t>(
            {RAarch64Ldst8AbsLo12Nc, RAarch64Ldst16AbsLo12Nc,
             RAarch64Ldst32AbsLo12Nc, RAarch64Ldst64AbsLo12Nc});
        unsigned opc = 0;
        if (i->opcode == A64OpStlo) {
            opc = 0;
        } else {
            opc = a64_load_opcodes[i->size][i->condition];
        }

        w[0] = a64_ldst_uoff(i->size, 0, opc, a64_encode_register_field(i->rd),
                             a64_encode_register_field(i->rn), 0);
        *f = VCC_LITERAL(CodegenCommitFixup, 0, 0, lo12[i->size], i->reference,
                         i->offset);
        return 1;
    }
    case A64OpLdgot:
        /* two fixups: the caller handles A64_OP_LDGOT's second word */
        w[0] = 0x90000000u | a64_encode_register_field(i->rd);
        w[1] = a64_ldst_uoff(3, 0, 1, a64_encode_register_field(i->rd),
                             a64_encode_register_field(i->rd), 0);
        *f = VCC_LITERAL(CodegenCommitFixup, 0, 0, RAarch64AdrGotPage,
                         i->reference, 0);
        return 2;
    case A64OpAdr:
        if (loff) {
            w[0] = a64_adr(a64_encode_register_field(i->rd),
                           (static_cast<int64_t>(loff[i->label]) - at) * 4);
            return 1;
        }
        w[0] = 0x10000000u | a64_encode_register_field(i->rd);
        *f = VCC_LITERAL(CodegenCommitFixup, 0, 1, RAarch64AdrPrelLo21,
                         i->label, 0);
        return 1;
    case A64OpJte:
        if (loff) {
            w[0] = static_cast<uint32_t>(
                (static_cast<int64_t>(loff[i->label]) - loff[i->reference]) *
                4);
            return 1;
        }
        w[0] = 0;
        *f = VCC_LITERAL(CodegenCommitFixup, 0, 1, RAarch64AdrPrelLo21,
                         i->label, 0);
        return 1;
    case A64OpB:
    case A64OpBc:
    case A64OpCbz:
    case A64OpCbnz:
    case A64OpTbz:
    case A64OpTbnz: {
        int64_t d = 0;
        if (loff) {
            d = (static_cast<int64_t>(loff[i->label]) - at) * 4;
        } else {
            d = 0;
        }

        switch (i->opcode) {
        case A64OpB:
            w[0] = a64_b(d);
            break;
        case A64OpBc:
            w[0] = a64_bcond(i->condition, d);
            break;
        case A64OpTbz:
        case A64OpTbnz:
            w[0] = a64_tbz(i->opcode == A64OpTbnz,
                           a64_encode_register_field(i->rd), i->shift, d);
            break;
        default:
            w[0] = a64_cbz(sf, i->opcode == A64OpCbnz,
                           a64_encode_register_field(i->rd), d);
            break;
        }
        if (!loff)
            *f = VCC_LITERAL(
                CodegenCommitFixup, 0, 1,
                static_cast<uint32_t>(i->opcode == A64OpB ? RAarch64Jump26
                                      : i->opcode == A64OpTbz ||
                                              i->opcode == A64OpTbnz
                                          ? RAarch64Tstbr14
                                          : RAarch64Condbr19),
                i->label, 0);
        return 1;
    }
    case A64OpTail:
        if (!i->condition)
            return 0;
        w[0] = 0x14000000u;
        *f = VCC_LITERAL(CodegenCommitFixup, 0, 0, RAarch64Jump26, i->reference,
                         0);
        return 1;
    case A64OpBl:
        w[0] = 0x94000000u;
        *f = VCC_LITERAL(CodegenCommitFixup, 0, 0, RAarch64Call26, i->reference,
                         0);
        return 1;
    case A64OpBlr:
        w[0] = a64_blr(a64_encode_register_field(i->rn));
        return 1;
    case A64OpBr:
        w[0] = a64_br(a64_encode_register_field(i->rn));
        return 1;
    case A64OpRet:
        w[0] = a64_ret(30);
        return 1;
    case A64OpBrk:
        w[0] = 0xd4200000u | (static_cast<uint32_t>(i->immediate) & 0xffff)
                                 << 5;
        return 1;
    case A64OpPrfm:
        w[0] = 0xf9800000u | a64_encode_register_field(i->rn)
                                 << 5; /* prfm pldl1keep */
        return 1;
    case A64OpMrs:
        w[0] = 0; /* the caller looks the register up */
        return 1;
    case A64OpWord:
        w[0] = static_cast<uint32_t>(i->immediate);
        return 1;
    case A64OpTlv:
        switch (i->condition) {
        case A64TlsLocalExec: /* mrs x1, tpidr_el0; add x0, x1, :tprel_hi12:; add x0, x0, :tprel_lo12_nc: */
            w[0] = 0xd53bd041u;
            w[1] = 0x91400020u;
            w[2] = 0x91000000u;
            *f = VCC_LITERAL(CodegenCommitFixup, 1, 0,
                             RAarch64TlsleAddTprelHi12, i->reference, 0);
            return 3;
        case A64TlsInitialExec: /* mrs x1, tpidr_el0; adrp x0, :gottprel:; ldr x0, [x0, :gottprel_lo12:]; add x0, x1, x0 */
            w[0] = 0xd53bd041u;
            w[1] = 0x90000000u;
            w[2] = a64_ldst_uoff(3, 0, 1, 0, 0, 0);
            w[3] = 0x8b000020u;
            *f = VCC_LITERAL(CodegenCommitFixup, 1, 0,
                             RAarch64TlsieAdrGottprelPage21, i->reference, 0);
            return 4;
        case A64TlsDescriptor: /* adrp x0; ldr x1, [x0]; add x0, x0; blr x1 (.tlsdesccall); mrs x1, tpidr_el0; add x0, x1, x0 */
            w[0] = 0x90000000u;
            w[1] = a64_ldst_uoff(3, 0, 1, 1, 0, 0);
            w[2] = 0x91000000u;
            w[3] = a64_blr(1);
            w[4] = 0xd53bd041u;
            w[5] = 0x8b000020u;
            *f = VCC_LITERAL(CodegenCommitFixup, 0, 0, RAarch64TlsdescAdrPage21,
                             i->reference, 0);
            return 6;
        }
        /* adrp x0, ref@TLVPPAGE; ldr x0, [x0, ref@TLVPPAGEOFF]; ldr x16, [x0]; blr x16 */
        w[0] = 0x90000000u;
        w[1] = a64_ldst_uoff(3, 0, 1, 0, 0, 0);
        w[2] = a64_ldst_uoff(3, 0, 1, 16, 0, 0);
        w[3] = a64_blr(16);
        *f = VCC_LITERAL(CodegenCommitFixup, 0, 0, RVccTlvpPage21, i->reference,
                         0);
        return 4;
    }
    return 0;
}

/* an upper bound on the words record i takes (inline asm: unknown, a lot) */
uint32_t a64_record_word_count(const A64Record *i)
{
    std::array<uint32_t, 16> w;
    CodegenCommitFixup f{};

    if (i->opcode == A64OpRaw) {
        return 1u << 20;
    }
    /* (six instructions, and at most three and the pairs' eleven) */
    if (i->opcode == A64OpTlv && i->condition == A64TlsWindows)
        return 6;
    if (i->opcode == A64OpNop && i->condition == A64NopWindowsEpilogue)
        return 32;
    return a64_encode_record(i, w.data(), &f, nullptr, 0);
}

/* the fixups after an instruction's first: off is where the instruction starts */
static void a64_commit_fixups_add(obj::ElfObj *o, uint32_t frag, uint64_t off,
                                  uint8_t *p, const A64Record *i, uint32_t y,
                                  as::Context *as)
{
    if (i->opcode == A64OpLdgot)
        obj::elf_fixup(o, frag, off + 4, p + 4, RAarch64Ld64GotLo12Nc,
                       as::symbol_value(as, y, 0));
    else if (i->opcode != A64OpTlv)
        return;
    else if (i->condition == 0)
        obj::elf_fixup(o, frag, off + 4, p + 4, RVccTlvpPageoff12,
                       as::symbol_value(as, y, 0));
    else if (i->condition == A64TlsLocalExec)
        obj::elf_fixup(o, frag, off + 8, p + 8, RAarch64TlsleAddTprelLo12Nc,
                       as::symbol_value(as, y, 0));
    else if (i->condition == A64TlsInitialExec)
        obj::elf_fixup(o, frag, off + 8, p + 8, RAarch64TlsieLd64GottprelLo12Nc,
                       as::symbol_value(as, y, 0));
    else {
        obj::elf_fixup(o, frag, off + 4, p + 4, RAarch64TlsdescLd64Lo12,
                       as::symbol_value(as, y, 0));
        obj::elf_fixup(o, frag, off + 8, p + 8, RAarch64TlsdescAddLo12,
                       as::symbol_value(as, y, 0));
        obj::elf_fixup(o, frag, off + 12, p + 12, RAarch64TlsdescCall,
                       as::symbol_value(as, y, 0));
    }
}

/* emit one instruction's words at the end of frag, with its fixup(s) */
static void a64_commit_words_add(CodegenCommitContext *context, uint32_t frag,
                                 const uint32_t *w, unsigned n,
                                 const CodegenCommitFixup *f, uint32_t fid,
                                 const A64Record *i)
{
    obj::ElfObj *o = context->object;
    uint64_t off = 0;
    uint8_t *p = nullptr;

    obj::elf_code(o, frag);
    off = obj::elf_frag(o, frag)->size;
    p = obj::elf_grow(o, frag, static_cast<size_t>(n) * 4);
    for (unsigned k = 0; k < n; k++)
        memcpy(p + 4 * k, &w[k], 4);
    if (f->type) {
        uint32_t y = 0;
        if (f->label_flag) {
            y = a64_commit_label(context, fid, f->reference);
        } else {
            y = codegen_commit_code_symbol_find(context, f->reference);
        }

        obj::elf_fixup(o, frag, off + 4u * f->word_index, p + 4 * f->word_index,
                       f->type,
                       as::symbol_value(context->assembler, y, f->offset));
        a64_commit_fixups_add(o, frag, off, p, i, y, context->assembler);
    }
}

/* per label of a function with inline asm (valid if ser == rctx.ser) */
static constexpr int A64CommitLabelNamed = 1, A64CommitLabelPlaced = 2,
                     A64CommitLabelSymbolDefined = 4;

static inline CodegenCommitLabel *
a64_commit_label_state(CodegenCommitContext *context, uint32_t l)
{
    CodegenCommitLabel *label = &context->labels[l];

    if (label->serial != context->serial)
        *label = VCC_LITERAL(CodegenCommitLabel, context->serial, 0, 0, 0, 0);
    return label;
}

/* label-relative ranges, in words: b.cond/cbz/cbnz imm19, adr 21 bits of bytes, b imm26 */
static constexpr auto A64_BRANCH_IMMEDIATE19_MAX = (1 << 18) - 1;
static constexpr auto A64_BRANCH_IMMEDIATE19_MIN = -(1 << 18);

/* the branch record i at (frag, off, p) to placed label L */
static bool a64_commit_branch(CodegenCommitContext *context, uint32_t fid,
                              const A64Record *i, CodegenCommitLabel *label,
                              uint32_t frag, uint32_t off, uint8_t *p)
{
    std::array<uint32_t, 4> w;
    CodegenCommitFixup f{};

    if (label->fragment == frag && !(label->offset & 3) && !(off & 3)) {
        int64_t d = (static_cast<int64_t>(label->offset) - off) / 4;

        if ((i->opcode == A64OpTbz || i->opcode == A64OpTbnz) &&
            (d < -(1 << 13) || d >= 1 << 13))
            return codegen_commit_fail(context,
                                       "function with inline asm too large: "
                                       "tbz beyond 32 KB") == 0;
        if (i->opcode != A64OpB &&
            (d < A64_BRANCH_IMMEDIATE19_MIN ||
             d > A64_BRANCH_IMMEDIATE19_MAX)) /* not relaxed with inline asm in the function */
            return codegen_commit_fail(
                       context,
                       "function with inline asm too large: conditional "
                       "branch or adr beyond 1 MB") == 0;
        context->label_word_offsets[i->label] = label->offset / 4;
        a64_encode_record(i, w.data(), &f, context->label_word_offsets,
                          off / 4);
        memcpy(p, w.data(), 4);
        return true;
    }
    {
        uint32_t y = a64_commit_label(context, fid, i->label);

        if (!(label->flags & A64CommitLabelSymbolDefined)) {
            if (obj::elf_symp(context->object, y)->flags & obj::EsymDefined)
                return codegen_commit_fail(context,
                                           "invalid symbol redefinition") == 0;
            obj::elf_define(context->object, y, label->fragment, label->offset);
            label->flags |= A64CommitLabelSymbolDefined;
        }
        a64_encode_record(i, w.data(), &f, nullptr, 0);
        memcpy(p, w.data(), 4);
        obj::elf_fixup(context->object, frag, off, p, f.type,
                       as::symbol_value(context->assembler, y, 0));
    }
    return true;
}

static inline bool a64_record_is_compare_branch(unsigned op)
{
    return op == A64OpBc || op == A64OpCbz || op == A64OpCbnz;
}

/* first rpatch with at >= pos (pt is sorted by at) */
static uint32_t a64_commit_patch_lower_bound(const CodegenCommitPatch *pt,
                                             uint32_t npt, uint32_t pos)
{
    uint32_t lo = 0, hi = npt;

    while (lo < hi) {
        uint32_t m = lo + (hi - lo) / 2;

        if (pt[m].word_position < pos)
            lo = m + 1;
        else
            hi = m;
    }
    return lo;
}

/*
 * Branch relaxation for a function encoded in one block (r_code, no inline
 * asm): a conditional branch whose label is beyond +-1 MB becomes the
 * inverted branch over an unconditional one (b.!c .+8; b label), as LLVM's
 * BranchRelaxation does.  Only functions over 1 MB get here.  Relaxing one
 * branch moves the others, so this iterates until nothing more grows
 * (branches only ever get longer, so it terminates).  Then the words in wb
 * are spread out, and labels (loff) and records (pt) move with them.
 * Returns the number of words added.
 */
static uint32_t a64_commit_relax(common::VspanRange<const A64Record> in,
                                 uint32_t *wb, uint32_t at, uint32_t *loff,
                                 CodegenCommitPatch *pt, uint32_t npt)
{
    static thread_local uint32_t
        *cum; /* cum[j]: relaxed branches among pt[0..j) */
    uint32_t nl = 0, s = 0;
    bool grew = true;

    if (!cum)
        cum = static_cast<uint32_t *>(
            codegen_memory_reserve(static_cast<size_t>(1) << 32));
    while (grew) {
        grew = false;
        cum[0] = 0;
        for (uint32_t j = 0; j < npt; j++)
            cum[j + 1] = cum[j] + pt[j].is_relaxed;
        for (uint32_t j = 0; j < npt; j++) {
            const A64Record *i = &in[pt[j].record_index];
            uint32_t t = 0;
            int64_t d = 0;

            if (pt[j].is_relaxed || !pt[j].fixup.label_flag ||
                !a64_record_is_compare_branch(i->opcode))
                continue;
            t = loff[i->label];
            d = static_cast<int64_t>(t) +
                cum[a64_commit_patch_lower_bound(pt, npt, t)] -
                (static_cast<int64_t>(pt[j].word_position) + cum[j]);
            if (d < A64_BRANCH_IMMEDIATE19_MIN ||
                d > A64_BRANCH_IMMEDIATE19_MAX) {
                pt[j].is_relaxed = 1;
                grew = true;
            }
        }
    }
    nl = cum[npt];
    if (!nl)
        return 0;
    /* spread the words: everything after a relaxed branch moves by the relaxed ones up to it */
    for (uint32_t j = npt, end_ = at; j-- > 0;) {
        uint32_t b = pt[j].word_position;

        if (!pt[j].is_relaxed)
            continue;
        s = cum[j + 1];
        memmove(wb + b + 1 + s, wb + b + 1,
                static_cast<size_t>(end_ - b - 1) * 4);
        wb[b + s - 1] = wb[b];
        end_ = b;
    }
    for (const auto &entry : in)
        if (entry.opcode == A64OpLabel)
            loff[entry.label] +=
                cum[a64_commit_patch_lower_bound(pt, npt, loff[entry.label])];
    for (uint32_t j = 0; j < npt; j++)
        pt[j].word_position += cum[j];
    return nl;
}

int a64_function_commit(CodegenCommitContext *context,
                        const CodegenCodeHeader *h)
{
    const auto *in = reinterpret_cast<const A64Record *>(h + 1);
    const char *raw = reinterpret_cast<const char *>(in + h->record_count);
    std::array<uint32_t, 16> w;
    CodegenCommitFixup f{};

    if (!h->symbol_labels) {
        /*
		 * One block, branches resolved here: encode everything once into
		 * R->wb, noting the records that need a label offset (patched
		 * once the labels are known) or a fixup (applied in order after
		 * the words are in the frag).
		 */
        uint32_t at = 0, frag = as::fragment_current(context->assembler),
                 *loff = context->label_word_offsets,
                 *wb = context->word_buffer, npt = 0;
        CodegenCommitPatch *pt = context->patches;
        obj::ElfObj *o = context->object;
        uint64_t base = 0;
        uint8_t *p = nullptr;

        for (uint32_t k = 0; k < h->record_count; k++) {
            const A64Record *i = &in[k];
            unsigned n = 0;

            if (i->opcode == A64OpLabel) {
                loff[i->label] = at;
                continue;
            }
            n = a64_encode_record(i, wb + at, &pt[npt].fixup, nullptr, 0);
            if (i->opcode == A64OpMrs) [[unlikely]] {
                int r = a64_sysreg(
                    context->compile_context->strs[i->reference].s,
                    strlen(context->compile_context->strs[i->reference].s), 0);

                if (r < 0)
                    return codegen_commit_fail(
                        context, "mrs: expected readable system register");
                wb[at] = 0xd5200000u |
                         (static_cast<unsigned>(r) & 0xffff) << 5 |
                         a64_encode_register_field(i->rd);
            }
            if (pt[npt].fixup.type) {
                pt[npt].record_index = k;
                pt[npt].word_position = at;
                pt[npt].is_relaxed = 0;
                npt++;
            }
            at += n;
        }
        if (at > A64_BRANCH_IMMEDIATE19_MAX)
            [[unlikely]] /* a label can be out of a conditional branch's reach */
            at += a64_commit_relax(common::vspan(in, h->record_count), wb, at,
                                   loff, pt, npt);
        obj::elf_code(o, frag);
        base = obj::elf_frag(o, frag)->size;
        p = obj::elf_grow(o, frag, static_cast<size_t>(at) * 4);
        for (const auto &patch : common::vspan(pt, npt)) {
            const A64Record *i = &in[patch.record_index];
            uint32_t a = patch.word_position;
            int64_t d = 0;

            if (!patch.fixup.label_flag)
                continue;
            if (patch.is_relaxed) {
                /* b.!cond / cbnz<->cbz over the next word (the record was encoded with offset 0) */
                if (i->opcode == A64OpBc && i->condition >= 14)
                    return codegen_commit_fail(
                        context, "internal: relaxing an unconditional b.al");
                wb[a] = (i->opcode == A64OpBc ? wb[a] ^ 1 : wb[a] ^ 1u << 24) |
                        2u << 5;
                wb[a + 1] =
                    a64_b((static_cast<int64_t>(loff[i->label]) - (a + 1)) * 4);
                continue;
            }
            d = static_cast<int64_t>(loff[i->label]) - a;
            if (i->opcode == A64OpTbz || i->opcode == A64OpTbnz
                    ? d < -(1 << 13) || d >= 1 << 13
                : a64_record_is_compare_branch(i->opcode)
                    ? d < A64_BRANCH_IMMEDIATE19_MIN ||
                          d > A64_BRANCH_IMMEDIATE19_MAX
                : i->opcode == A64OpAdr ? d < A64_BRANCH_IMMEDIATE19_MIN ||
                                              d > A64_BRANCH_IMMEDIATE19_MAX
                : i->opcode == A64OpB   ? d < -(1 << 25) || d >= 1 << 25
                                        : false) {
                const char *selected = nullptr;
                if (i->opcode == A64OpAdr) {
                    selected = "function too large: adr to a label beyond 1 MB";
                } else {
                    selected = "function too large: branch out of range";
                }
                return codegen_commit_fail(context, selected);
            }
            a64_encode_record(i, wb + a, &f, loff, a);
        }
        memcpy(p, wb, static_cast<size_t>(at) * 4);
        for (const auto &patch : common::vspan(pt, npt)) {
            const CodegenCommitFixup *g = &patch.fixup;
            uint32_t a = patch.word_position, y = 0;

            if (g->label_flag)
                continue;
            y = codegen_commit_code_symbol_find(context, g->reference);
            obj::elf_fixup(o, frag, base + 4u * (a + g->word_index),
                           p + 4 * (a + g->word_index), g->type,
                           as::symbol_value(context->assembler, y, g->offset));
            a64_commit_fixups_add(o, frag, base + 4u * a, p + 4 * a,
                                  &in[patch.record_index], y,
                                  context->assembler);
        }
        return 0;
    }
    /*
	 * Inline asm: in order.  Labels the asm text names (asm goto) are
	 * symbols; branches to the others are resolved here when label and
	 * branch end up in the same frag, else through the label's symbol.
	 */
    {
        obj::ElfObj *o = context->object;
        uint32_t npend = 0;

        context->serial++;
        /* (each statement by itself: what follows a label at the end of one may be more hexadecimal digits) */
        for (uint32_t k = 0; k < h->record_count; k++) {
            const A64Record *i = &in[k];
            if (i->opcode != A64OpRaw)
                continue;
            const char *statement = raw + i->offset;
            for (const char *q = statement, *qe = statement + i->reference;
                 (q = static_cast<const char *>(
                      memmem(q, static_cast<size_t>(qe - q), ".LBB", 4)));) {
                uint32_t fid = 0, l = 0;
                const char *d = q += 4;

                for (int v = 0;
                     q < qe && (v = common::hex_digit_value(*q)) >= 0; q++)
                    fid = fid * 16 + static_cast<uint32_t>(v);
                if (q == d || q >= qe || *q != '_' || fid != h->function_id)
                    continue;
                d = ++q;
                for (int v = 0;
                     q < qe && (v = common::hex_digit_value(*q)) >= 0; q++)
                    l = l * 16 + static_cast<uint32_t>(v);
                if (q > d && l < h->label_count) {
                    CodegenCommitLabel *label =
                        a64_commit_label_state(context, l);

                    label->flags |= A64CommitLabelNamed;
                }
            }
        }
        for (uint32_t k = 0; k < h->record_count; k++) {
            const A64Record *i = &in[k];
            unsigned n = 0;

            if (i->opcode == A64OpRaw) {
                if (as::snippet_assemble(context->assembler, raw + i->offset,
                                         i->reference))
                    return -1;
                continue;
            }
            if (i->opcode == A64OpLabel) {
                CodegenCommitLabel *codegen_commit_label =
                    a64_commit_label_state(context, i->label);
                uint32_t frag = as::fragment_current(context->assembler);

                if (codegen_commit_label->flags & A64CommitLabelNamed) {
                    if (as::label_define_symbol(context->assembler,
                                                a64_commit_label(context,
                                                                 h->function_id,
                                                                 i->label)))
                        return -1;
                    continue;
                }
                codegen_commit_label->flags |= A64CommitLabelPlaced;
                codegen_commit_label->fragment = frag;
                codegen_commit_label->offset =
                    static_cast<uint32_t>(obj::elf_frag(o, frag)->size);
                for (uint32_t j = codegen_commit_label->pending; j;
                     j = context->pending[j - 1].next) {
                    const CodegenCommitPendingBranch *pd =
                        &context->pending[j - 1];

                    if (!a64_commit_branch(context, h->function_id,
                                           &in[pd->record_index],
                                           codegen_commit_label, pd->fragment,
                                           pd->offset, pd->bytes))
                        return -1;
                }
                continue;
            }
            if (i->opcode == A64OpAdr || i->opcode == A64OpB ||
                i->opcode == A64OpBc || i->opcode == A64OpCbz ||
                i->opcode == A64OpCbnz || i->opcode == A64OpTbz ||
                i->opcode == A64OpTbnz) {
                CodegenCommitLabel *l_label =
                    a64_commit_label_state(context, i->label);

                if (!(l_label->flags & A64CommitLabelNamed)) {
                    uint32_t frag = as::fragment_current(context->assembler),
                             off = 0;
                    uint8_t *p = nullptr;

                    obj::elf_code(o, frag);
                    off = static_cast<uint32_t>(obj::elf_frag(o, frag)->size);
                    p = obj::elf_grow(o, frag, 4);
                    if (l_label->flags & A64CommitLabelPlaced) {
                        if (!a64_commit_branch(context, h->function_id, i,
                                               l_label, frag, off, p))
                            return -1;
                    } else {
                        CodegenCommitPendingBranch *pd =
                            &context->pending[npend++];

                        *pd = VCC_LITERAL(CodegenCommitPendingBranch,
                                          l_label->pending, k, frag, off, p);
                        l_label->pending = npend;
                        a64_encode_record(i, w.data(), &f, nullptr, 0);
                        memcpy(p, w.data(), 4);
                    }
                    continue;
                }
            }
            n = a64_encode_record(i, w.data(), &f, nullptr, 0);
            if (i->opcode == A64OpMrs) [[unlikely]] {
                int r = a64_sysreg(
                    context->compile_context->strs[i->reference].s,
                    strlen(context->compile_context->strs[i->reference].s), 0);

                if (r < 0)
                    return codegen_commit_fail(
                        context, "mrs: expected readable system register");
                w[0] = 0xd5200000u | (static_cast<unsigned>(r) & 0xffff) << 5 |
                       a64_encode_register_field(i->rd);
            }
            if (n)
                a64_commit_words_add(context,
                                     as::fragment_current(context->assembler),
                                     w.data(), n, &f, h->function_id, i);
        }
        /* branches to labels never placed: through the (undefined) symbol, as the text would */
        for (uint32_t j = 0; j < npend; j++) {
            const CodegenCommitPendingBranch *pd = &context->pending[j];
            const A64Record *i = &in[pd->record_index];

            if (!(a64_commit_label_state(context, i->label)->flags &
                  A64CommitLabelPlaced)) {
                a64_encode_record(i, w.data(), &f, nullptr, 0);
                obj::elf_fixup(
                    o, pd->fragment, pd->offset, pd->bytes, f.type,
                    as::symbol_value(
                        context->assembler,
                        a64_commit_label(context, h->function_id, i->label),
                        0));
            }
        }
    }
    return 0;
}
} // namespace codegen

} // extern "C++"
