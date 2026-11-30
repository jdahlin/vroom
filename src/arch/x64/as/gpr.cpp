/* gpr.c: x86-64 assembler, the general-purpose families: x64_i_jump (jmp, call, jcc: a branch to a
 * label is a relaxable variable item), x64_i_setcc (setcc, cmovcc), x64_i_bits (shld/shrd, the bt
 * family, prefetch), x64_i_int (the integer instructions, tried by full name and then as stem plus
 * operand-size suffix) and x64_i_movx (movz and movs: movzbl, movsbq, movslq ...).
 *
 * Each returns X64_NEXT for a mnemonic that is not theirs, so asm.c's dispatcher tries the next
 * family; the order is in x64as.h.  Immediates and displacements that are symbols become fixups on
 * the encoded bytes (x64_emit); operand-size suffixes are split by split_sfx.  Encodings are those
 * LLVM MC picks, so objects stay byte-identical with clang's; bench/vas-enc.py checks them. */
#include "x64as.h"
#include "common/bytes.h"
#include "common/span.h"

/* jrcxz, jecxz and loop: an 8-bit displacement only */
static int x64_short_branch(as_context *a, const char *mn, as_value target)
{
    static const struct {
        const char *name;
        uint8_t address32, opcode;
    } branches[] = {
        {"jrcxz", 0, 0xe3},  {"jecxz", 1, 0xe3}, {"loop", 0, 0xe2},
        {"loope", 0, 0xe1},  {"loopz", 0, 0xe1}, {"loopne", 0, 0xe0},
        {"loopnz", 0, 0xe0},
    };

    for (const auto &branch : branches) {
        if (strcmp(mn, branch.name))
            continue;
        uint32_t fragment = a->fragment_current;
        size_t length = 2 + static_cast<size_t>(branch.address32);

        elf_code(a->object, fragment);
        uint64_t offset = elf_frag(a->object, fragment)->size;
        uint8_t *p = elf_grow(a->object, fragment, length);

        p[0] = 0x67;
        p[branch.address32] = branch.opcode;
        p[length - 1] = 0;
        target.c -= 1;
        elf_fixup(a->object, fragment, offset + length - 1, p + length - 1,
                  R_X86_64_PC8, target);
        return 0;
    }
    return X64_NEXT;
}

VPRIV int x64_i_jump(as_context *a, char *mn, XOp *o, int nops)
{
    char stem[32];
    int sz = 0, cc;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- jumps, calls ---- */
    if (nops == 1 && (*mn == 'j' || *mn == 'l')) {
        int r = x64_short_branch(a, mn, o[0].v);

        if (r != X64_NEXT)
            return r;
    }
    if (mn[0] == 'j' && nops == 1) {
        const char *c = mn + 1;

        if (!strcmp(mn, "jmp") || !strcmp(mn, "jmpq")) {
            if (o[0].star || o[0].kind == XK_REG || o[0].kind == XK_MEM) {
                o[0].kind = o[0].kind == XK_EXPR ? XK_MEM : o[0].kind;
                return x64_emit_form(a, F(.op = OPB("\xff"), .nop = 1, .reg = 4,
                                          .rm = &o[0], .gotx = 2));
            }
            return x64_branch(a, 16, o[0].v, o[0].mod);
        }
        if ((cc = x64_cc(c)) >= 0)
            return x64_branch(a, cc, o[0].v, o[0].mod);
    }
    if ((!strcmp(mn, "call") || !strcmp(mn, "callq")) && nops == 1) {
        if (o[0].star || o[0].kind == XK_REG || o[0].kind == XK_MEM) {
            o[0].kind = o[0].kind == XK_EXPR ? XK_MEM : o[0].kind;
            return x64_emit_form(a, F(.op = OPB("\xff"), .nop = 1, .reg = 2,
                                      .rm = &o[0], .gotx = 2));
        }
        return x64_branch(a, -1, o[0].v, o[0].mod);
    }
    return X64_NEXT;
}

static int x64_condition_encode(as_context *a, int cc, int size, XOp *o,
                                enum X64ConditionOp op)
{
    uint8_t opcode[2] = {
        0x0f, static_cast<uint8_t>((op == X64O_SETCC ? 0x90 : 0x40) + cc)};
    if (op == X64O_SETCC)
        return x64_emit_form(
            a, F(.op = opcode, .nop = 2, .rm = &o[0], .rex8 = rex8(&o[0])));
    return x64_emit_form(a, F(.w = size == 8, .opsz16 = size == 2, .op = opcode,
                              .nop = 2, .reg = o[1].reg, .rm = &o[0]));
}

VPRIV int x64_i_setcc(as_context *a, char *mn, XOp *o, int nops)
{
    char stem[32];
    int sz = 0, cc;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- setcc, cmovcc ---- */
    if (!strncmp(mn, "set", 3) && nops == 1 && (cc = x64_cc(mn + 3)) >= 0)
        return x64_condition_encode(a, cc, 1, o, X64O_SETCC);
    if (!strncmp(mn, "cmov", 4) && nops == 2) {
        char t[16];
        size_t n = strlen(mn + 4);
        int s2 = 0;

        memcpy(t, mn + 4, n + 1);
        if ((cc = x64_cc(t)) < 0 && n > 1 && sfxsize(t[n - 1])) {
            s2 = sfxsize(t[n - 1]);
            t[n - 1] = 0;
            cc = x64_cc(t);
        }
        if (cc >= 0) {
            int s = s2 ? s2 : opsize(&o[1]);
            return x64_condition_encode(a, cc, s, o, X64O_CMOV);
        }
    }
    return X64_NEXT;
}

VPRIV int x64_i_bits(as_context *a, char *mn, XOp *o, int nops)
{
    char stem[32];
    int sz = 0, cc;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- shld/shrd, bt*, prefetch ---- */
    {
        char st2[32];
        int s2 = 0;

        if (!split_sfx(mn, st2, &s2))
            strcpy(st2, mn);
        if ((!strcmp(st2, "shld") || !strcmp(st2, "shrd")) && nops == 3) {
            int z = s2 ? s2 : opsize(&o[2]), r = st2[2] == 'r';
            XOp *d = &o[2];

            if (d->kind == XK_EXPR)
                d->kind = XK_MEM;
            if (o[0].kind == XK_REG && o[0].reg == 1 && o[0].size == 1) {
                uint8_t ops[2] = {0x0f, static_cast<uint8_t>(r ? 0xad : 0xa5)};

                return x64_emit_form(a,
                                     F(.w = z == 8, .opsz16 = z == 2, .op = ops,
                                       .nop = 2, .reg = o[1].reg, .rm = d));
            }
            {
                int64_t c = 0;
                uint8_t ops[2] = {0x0f, static_cast<uint8_t>(r ? 0xac : 0xa4)};
                XForm f = F(.w = z == 8, .opsz16 = z == 2, .op = ops, .nop = 2,
                            .reg = o[1].reg, .rm = d, .isz = 1);

                x64_imm(a, &o[0], &f, &c);
                f.imm = c;
                return x64_emit(a, &f);
            }
        }
        {
            static const char *const btn[4] = {"bt", "bts", "btr", "btc"};

            for (int k = 0; k < 4; k++)
                if (!strcmp(st2, btn[k]) && nops == 2) {
                    int z = s2              ? s2
                            : opsize(&o[1]) ? opsize(&o[1])
                                            : opsize(&o[0]);

                    if (o[1].kind == XK_EXPR)
                        o[1].kind = XK_MEM;
                    if (o[0].kind == XK_IMM) {
                        int64_t c = 0;
                        XForm f = F(.w = z == 8, .opsz16 = z == 2,
                                    .op = OPB("\x0f\xba"), .nop = 2,
                                    .reg = 4 + k, .rm = &o[1], .isz = 1);

                        x64_imm(a, &o[0], &f, &c);
                        f.imm = c;
                        return x64_emit(a, &f);
                    }
                    {
                        uint8_t ops[2] = {0x0f,
                                          static_cast<uint8_t>(0xa3 + 8 * k)};

                        return x64_emit_form(
                            a, F(.w = z == 8, .opsz16 = z == 2, .op = ops,
                                 .nop = 2, .reg = o[0].reg, .rm = &o[1]));
                    }
                }
        }
        if (!strncmp(mn, "prefetch", 8) && nops == 1) {
            static const struct {
                const char *n;
                uint8_t op, d;
            } pf[] = {
                {"prefetchnta", 0x18, 0}, {"prefetcht0", 0x18, 1},
                {"prefetcht1", 0x18, 2},  {"prefetcht2", 0x18, 3},
                {"prefetchw", 0x0d, 1},   {"prefetch", 0x0d, 0},
            };

            if (o[0].kind == XK_EXPR)
                o[0].kind = XK_MEM;
            for (auto entry : pf)
                if (!strcmp(mn, entry.n)) {
                    uint8_t ops[2] = {0x0f, entry.op};

                    return x64_emit_form(
                        a, F(.op = ops, .nop = 2, .reg = entry.d, .rm = &o[0]));
                }
        }
    }
    return X64_NEXT;
}

/* Shared by text assembly and compiler records: keep encoding decisions in
 * one place, while records supply the already known operation and width. */
static int x64_mov(as_context *a, int sz, XOp *o)
{
    XOp *s = &o[0], *d = &o[1];
    int z = x64_size(a, sz, s, d);

    for (auto &xop : vspan(o, 2))
        if (xop.kind == XK_EXPR)
            xop.kind = XK_MEM;
    if (s->kind == XK_IMM) {
        int64_t c = 0;
        XForm f =
            F(.w = z == 8, .opsz16 = z == 2, .rex8 = rex8(d), .immsgn = 1);
        int sym = x64_imm(a, s, &f, &c);

        if (d->kind == XK_REG) {
            if (z == 8 && (sym || fits32(c))) {
                f.op = OPB("\xc7"), f.nop = 1, f.reg = 0, f.rm = d, f.isz = 4,
                f.imm = c;
                return x64_emit(a, &f);
            }
            /* b0+r / b8+r with the whole immediate (movabs for 64 bits) */
            f.op = z == 1 ? OPB("\xb0") : OPB("\xb8"), f.nop = 1,
            f.oreg = d->reg + 1;
            f.isz = z, f.imm = c, f.immsgn = 0;
            return x64_emit(a, &f);
        }
        f.op = z == 1 ? OPB("\xc6") : OPB("\xc7"), f.nop = 1, f.reg = 0,
        f.rm = d, f.isz = z == 8 ? 4 : z, f.imm = c;
        return x64_emit(a, &f);
    }
    if (s->kind == XK_REG && s->cls == XR_GPR)
        return x64_emit_form(a, F(.w = z == 8, .opsz16 = z == 2,
                                  .op = z == 1 ? OPB("\x88") : OPB("\x89"),
                                  .nop = 1, .reg = s->reg, .rm = d,
                                  .rex8 = rex8(s) || rex8(d)));
    if (d->kind == XK_REG)
        return x64_emit_form(a, F(.w = z == 8, .opsz16 = z == 2,
                                  .op = z == 1 ? OPB("\x8a") : OPB("\x8b"),
                                  .nop = 1, .reg = d->reg, .rm = s,
                                  .rex8 = rex8(d), .gotx = 2));
    return X64_NEXT;
}

static int x64_lea(as_context *a, int z, XOp *o)
{
    if (o[0].kind == XK_EXPR)
        o[0].kind = XK_MEM;
    return x64_emit_form(a, F(.w = z == 8, .opsz16 = z == 2, .op = OPB("\x8d"),
                              .nop = 1, .reg = o[1].reg, .rm = &o[0]));
}

static int x64_mov_extend(as_context *a, int from, int to, bool sx, XOp *o)
{
    if (o[0].kind == XK_EXPR)
        o[0].kind = XK_MEM;
    if (from == 4 && sx)
        return x64_emit_form(a, F(.w = 1, .op = OPB("\x63"), .nop = 1,
                                  .reg = o[1].reg, .rm = &o[0]));
    {
        uint8_t ops[2] = {
            0x0f, static_cast<uint8_t>((sx ? 0xbe : 0xb6) + (from == 2))};

        return x64_emit_form(a, F(.w = to == 8, .opsz16 = to == 2, .op = ops,
                                  .nop = 2, .reg = o[1].reg, .rm = &o[0],
                                  .rex8 = rex8(&o[0])));
    }
}

static int x64_test_register(as_context *a, int z, XOp *s, XOp *d)
{
    return x64_emit_form(a, F(.w = z == 8, .opsz16 = z == 2,
                              .op = z == 1 ? OPB("\x84") : OPB("\x85"),
                              .nop = 1, .reg = s->reg, .rm = d,
                              .rex8 = rex8(s) || rex8(d), .gotx = 2));
}

static int x64_stack_register(as_context *a, int pop, const XOp *r)
{
    return x64_emit_form(a, F(.op = pop ? OPB("\x58") : OPB("\x50"), .nop = 1,
                              .oreg = r->reg + 1));
}

static int x64_imul(as_context *a, int sz, XOp *o, int nops)
{
    int z = x64_size(a, sz, &o[0], &o[nops - 1]);

    a->x64_operand_size = z;
    for (auto &xop : vspan(o, nops))
        if (xop.kind == XK_EXPR)
            xop.kind = XK_MEM;
    if (nops == 1)
        return x64_emit_form(a, F(.w = z == 8, .opsz16 = z == 2,
                                  .op = z == 1 ? OPB("\xf6") : OPB("\xf7"),
                                  .nop = 1, .reg = 5, .rm = &o[0]));
    if (nops == 2 && o[0].kind != XK_IMM)
        return x64_emit_form(a, F(.w = z == 8, .opsz16 = z == 2,
                                  .op = OPB("\x0f\xaf"), .nop = 2,
                                  .reg = o[1].reg, .rm = &o[0]));
    {
        /* imul $k, src, dst (or imul $k, dst: src = dst) */
        const XOp *src = &o[1], *dst = nops == 3 ? &o[2] : &o[1];
        int64_t c = 0;
        XForm f = F(.w = z == 8, .opsz16 = z == 2, .reg = dst->reg, .rm = src,
                    .immsgn = 1);
        int sym = x64_imm(a, &o[0], &f, &c);

        f.imm = c;
        if (!sym && fits8(c))
            f.op = OPB("\x6b"), f.nop = 1, f.isz = 1;
        else
            f.op = OPB("\x69"), f.nop = 1, f.isz = z == 2 ? 2 : 4;
        return x64_emit(a, &f);
    }
}

/* Size-suffixed scalar instructions dominate text assembly. Dispatch exact
 * spellings here; vector, segment and control-register moves have their own
 * encoders in the ordered family search. */
VPRIV int x64_scalar_sized(as_context *a, const char *mn, XOp *o, int nops)
{
    if (nops < 1 || nops > 3)
        return X64_NEXT;
    for (const auto &xop : vspan(o, nops))
        if (xop.kind == XK_REG && xop.cls != XR_GPR)
            return X64_NEXT;

    const char *suffix;
    enum X64Op op;
    switch (*mn) {
    case 'm':
        if (mn[1] != 'o' || mn[2] != 'v')
            return X64_NEXT;
        op = X64O_MOV;
        suffix = mn + 3;
        break;
    case 'a':
        if (mn[1] != 'd' || mn[2] != 'd')
            return X64_NEXT;
        op = X64O_ADD;
        suffix = mn + 3;
        break;
    case 's':
        if (mn[1] != 'u' || mn[2] != 'b')
            return X64_NEXT;
        op = X64O_SUB;
        suffix = mn + 3;
        break;
    case 'p':
        if (nops != 1 || o[0].kind != XK_REG)
            return X64_NEXT;
        if (mn[1] == 'o' && mn[2] == 'p' && mn[3] == 'q' && !mn[4])
            return x64_stack_register(a, 1, o);
        if (mn[1] == 'u' && mn[2] == 's' && mn[3] == 'h' && mn[4] == 'q' &&
            !mn[5])
            return x64_stack_register(a, 0, o);
        return X64_NEXT;
    case 'i': {
        if (mn[1] != 'm' || mn[2] != 'u' || mn[3] != 'l')
            return X64_NEXT;
        int size = sfxsize(mn[4]);
        if (!size || mn[5])
            return X64_NEXT;
        return x64_imul(a, size, o, nops);
    }
    default:
        return X64_NEXT;
    }
    int size = sfxsize(*suffix);
    if (nops != 2 || !size || suffix[1])
        return X64_NEXT;
    if (op == X64O_MOV)
        return x64_mov(a, size, o);
    for (auto &xop : vspan(o, 2))
        if (xop.kind == XK_EXPR)
            xop.kind = XK_MEM;
    return x64_alu(a, op, size, o, 2);
}

VPRIV int x64_i_int(as_context *a, char *mn, XOp *o, int nops)
{
    char stem[32];
    int sz = 0, cc;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- integer instructions: the full name, then stem + suffix ---- */
    {
        static const char *const alu[] = {"add", "or",  "adc", "sbb",
                                          "and", "sub", "xor", "cmp"};
        static const char *const sh[] = {"rol", "ror", "rcl", "rcr",
                                         "shl", "shr", "sal", "sar"};
        const char *m = mn;
        int k;

        for (int pass = 0; pass < 2; pass++) {
            if (pass) {
                if (!split_sfx(mn, stem, &sz))
                    break;
                m = stem;
            }
            for (k = 0; k < 8; k++)
                if (m[0] == alu[k][0] && !strcmp(m, alu[k])) {
                    for (auto &xop : vspan(o, nops))
                        if (xop.kind == XK_EXPR)
                            xop.kind = XK_MEM;
                    return x64_alu(
                        a, k, x64_size(a, sz, &o[0], nops > 1 ? &o[1] : &o[0]),
                        o, nops);
                }
            for (k = 0; k < 8; k++)
                if (m[0] == sh[k][0] && !strcmp(m, sh[k])) {
                    XOp *d = &o[nops - 1];
                    int s = x64_size(a, sz, d, d), digit = k == 6 ? 4 : k;

                    if (d->kind == XK_EXPR)
                        d->kind = XK_MEM;
                    if (nops == 1)
                        return x64_emit_form(
                            a, F(.w = s == 8, .opsz16 = s == 2,
                                 .op = s == 1 ? OPB("\xd0") : OPB("\xd1"),
                                 .nop = 1, .reg = digit, .rm = d,
                                 .rex8 = rex8(d)));
                    if (o[0].kind == XK_REG && o[0].reg == 1 && o[0].size == 1)
                        return x64_emit_form(
                            a, F(.w = s == 8, .opsz16 = s == 2,
                                 .op = s == 1 ? OPB("\xd2") : OPB("\xd3"),
                                 .nop = 1, .reg = digit, .rm = d,
                                 .rex8 = rex8(d)));
                    {
                        int64_t c;
                        as_value v = o[0].v;

                        if (o[0].kind != XK_IMM || !isconst(a, &v, &c))
                            return as_error_report(a, "invalid shift count");
                        if (c == 1)
                            return x64_emit_form(
                                a, F(.w = s == 8, .opsz16 = s == 2,
                                     .op = s == 1 ? OPB("\xd0") : OPB("\xd1"),
                                     .nop = 1, .reg = digit, .rm = d,
                                     .rex8 = rex8(d)));
                        return x64_emit_form(
                            a, F(.w = s == 8, .opsz16 = s == 2,
                                 .op = s == 1 ? OPB("\xc0") : OPB("\xc1"),
                                 .nop = 1, .reg = digit, .rm = d,
                                 .rex8 = rex8(d), .imm = c, .isz = 1));
                    }
                }
            if (!strcmp(m, "mov") && nops == 2) {
                int r = x64_mov(a, sz, o);
                if (r != X64_NEXT)
                    return r;
            }
            if (!strcmp(m, "movabs") && nops == 2) {
                int64_t c = 0;
                XOp *d = &o[1];
                XForm f = F(.w = 1, .op = OPB("\xb8"), .nop = 1, .isz = 8,
                            .oreg = d->reg + 1);

                x64_imm(a, &o[0], &f, &c);
                f.imm = c;
                return x64_emit(a, &f);
            }
            if (!strcmp(m, "lea") && nops == 2) {
                int z = sz ? sz : opsize(&o[1]);

                return x64_lea(a, z, o);
            }
            if (!strcmp(m, "test") && nops == 2) {
                XOp *s = &o[0], *d = &o[1];
                int z = x64_size(a, sz, s, d);

                for (auto &xop : vspan(o, 2))
                    if (xop.kind == XK_EXPR)
                        xop.kind = XK_MEM;
                if (s->kind == XK_IMM) {
                    int64_t c = 0;
                    XForm f = F(.w = z == 8, .opsz16 = z == 2, .rex8 = rex8(d),
                                .immsgn = 1);

                    x64_imm(a, s, &f, &c);
                    f.imm = c, f.isz = z == 8 ? 4 : z;
                    if (d->kind == XK_REG && d->reg == 0 && !d->hi8) {
                        f.op = z == 1 ? OPB("\xa8") : OPB("\xa9"), f.nop = 1;
                        return x64_emit(a, &f);
                    }
                    f.op = z == 1 ? OPB("\xf6") : OPB("\xf7"), f.nop = 1,
                    f.reg = 0, f.rm = d;
                    return x64_emit(a, &f);
                }
                return x64_test_register(a, z, s, d);
            }
            {
                static const struct {
                    const char *n;
                    uint8_t d;
                } un[] = {
                    {"not", 2}, {"neg", 3}, {"mul", 4}, {"div", 6}, {"idiv", 7},
                };

                for (auto entry : un)
                    if (!strcmp(m, entry.n) && nops == 1) {
                        int z = x64_size(a, sz, &o[0], &o[0]);

                        if (o[0].kind == XK_EXPR)
                            o[0].kind = XK_MEM;
                        return x64_emit_form(
                            a, F(.w = z == 8, .opsz16 = z == 2,
                                 .op = z == 1 ? OPB("\xf6") : OPB("\xf7"),
                                 .nop = 1, .reg = entry.d, .rm = &o[0],
                                 .rex8 = rex8(&o[0])));
                    }
                if ((!strcmp(m, "inc") || !strcmp(m, "dec")) && nops == 1) {
                    int z = x64_size(a, sz, &o[0], &o[0]);

                    if (o[0].kind == XK_EXPR)
                        o[0].kind = XK_MEM;
                    return x64_emit_form(
                        a, F(.w = z == 8, .opsz16 = z == 2,
                             .op = z == 1 ? OPB("\xfe") : OPB("\xff"), .nop = 1,
                             .reg = m[0] == 'd', .rm = &o[0],
                             .rex8 = rex8(&o[0])));
                }
            }
            if (!strcmp(m, "imul"))
                return x64_imul(a, sz, o, nops);
            if ((!strcmp(m, "push") || !strcmp(m, "pop")) && nops == 1) {
                int pop = m[1] == 'o';

                if (o[0].kind == XK_REG)
                    return x64_stack_register(a, pop, o);
                if (o[0].kind == XK_IMM && !pop) {
                    int64_t c = 0;
                    XForm f = F(.immsgn = 1);
                    int sym = x64_imm(a, &o[0], &f, &c);

                    f.imm = c;
                    if (!sym && fits8(c))
                        f.op = OPB("\x6a"), f.nop = 1, f.isz = 1;
                    else
                        f.op = OPB("\x68"), f.nop = 1, f.isz = 4;
                    return x64_emit(a, &f);
                }
                if (o[0].kind == XK_EXPR)
                    o[0].kind = XK_MEM;
                return x64_emit_form(a, F(.op = pop ? OPB("\x8f") : OPB("\xff"),
                                          .nop = 1, .reg = pop ? 0 : 6,
                                          .rm = &o[0]));
            }
            if ((!strcmp(m, "bsf") || !strcmp(m, "bsr") ||
                 !strcmp(m, "popcnt") || !strcmp(m, "lzcnt") ||
                 !strcmp(m, "tzcnt")) &&
                nops == 2) {
                int z = x64_size(a, sz, &o[0], &o[1]);
                uint8_t op = m[0] == 'p'   ? 0xb8
                             : m[0] == 'l' ? 0xbd
                             : m[0] == 't' ? 0xbc
                             : m[2] == 'f' ? 0xbc
                                           : 0xbd;
                uint8_t ops[2] = {0x0f, op};

                if (o[0].kind == XK_EXPR)
                    o[0].kind = XK_MEM;
                return x64_emit_form(a,
                                     F(.w = z == 8, .opsz16 = z == 2,
                                       .rep = m[0] == 'b' ? 0 : 0xf3, .op = ops,
                                       .nop = 2, .reg = o[1].reg, .rm = &o[0]));
            }
            if (!strcmp(m, "bswap") && nops == 1) {
                int z = x64_size(a, sz, &o[0], &o[0]);

                return x64_emit_form(a, F(.w = z == 8, .op = OPB("\x0f\xc8"),
                                          .nop = 2, .oreg = o[0].reg + 1));
            }
            if (!strcmp(m, "xchg") && nops == 2) {
                int z = x64_size(a, sz, &o[0], &o[1]);
                /* MC: ModRM.reg is the second register, or the one that is */
                XOp *r = &o[1], *x = &o[0];

                if (r->kind != XK_REG)
                    r = &o[0], x = &o[1];
                if (x->kind == XK_EXPR)
                    x->kind = XK_MEM;
                if (z != 1 && x->kind == XK_REG &&
                    (r->reg == 0 || x->reg == 0)) {
                    /* the accumulator form 90+r */
                    int other = r->reg == 0 ? x->reg : r->reg;

                    return x64_emit_form(a, F(.w = z == 8, .opsz16 = z == 2,
                                              .op = OPB("\x90"), .nop = 1,
                                              .oreg = other + 1));
                }
                return x64_emit_form(
                    a, F(.w = z == 8, .opsz16 = z == 2,
                         .op = z == 1 ? OPB("\x86") : OPB("\x87"), .nop = 1,
                         .reg = r->reg, .rm = x, .rex8 = rex8(r) || rex8(x)));
            }
            if ((!strcmp(m, "cmpxchg") || !strcmp(m, "xadd")) && nops == 2) {
                int z = x64_size(a, sz, &o[0], &o[1]);
                uint8_t ops[2] = {0x0f,
                                  static_cast<uint8_t>(
                                      (m[1] == 'm' ? 0xb0 : 0xc0) + (z != 1))};

                if (o[1].kind == XK_EXPR)
                    o[1].kind = XK_MEM;
                return x64_emit_form(a, F(.w = z == 8, .opsz16 = z == 2,
                                          .op = ops, .nop = 2, .reg = o[0].reg,
                                          .rm = &o[1], .rex8 = rex8(&o[0])));
            }
        }
    }
    return X64_NEXT;
}

VPRIV int x64_i_movx(as_context *a, char *mn, XOp *o, int nops)
{
    char stem[32];
    int sz = 0, cc;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- movz/movs: movzbl, movsbq, movslq ... ---- */
    if ((!strncmp(mn, "movz", 4) || !strncmp(mn, "movs", 4)) && nops == 2 &&
        o[1].kind == XK_REG && o[1].cls == XR_GPR &&
        (strlen(mn) == 5 || strlen(mn) == 6)) {
        int from = sfxsize(mn[4]), to = mn[5] ? sfxsize(mn[5]) : o[1].size,
            sx = mn[3] == 's';

        if (from && from < to && to == o[1].size &&
            (from < 4 || (from == 4 && sx))) {
            return x64_mov_extend(a, from, to, sx, o);
        }
    }
    return as_error_report(a, "invalid instruction mnemonic '%s'", mn);
}

/* Scalar ModRM instructions from compiler records have a known width and
 * register class. Write their numeric operands straight to the fragment.
 * Symbolic displacements and immediates still use the relocation encoder. */
static bool x64_numeric_modrm(as_context *a, enum X64Op op, int size,
                              const XOp *o)
{
    if (o[0].kind == XK_IMM || a->x64_lock_prefix)
        return false;
    bool extend = op == X64O_MOVSX || op == X64O_MOVZX;
    bool load = extend || o[0].kind == XK_MEM;
    const XOp *rm = &o[load ? 0 : 1];
    const XOp *reg = &o[load ? 1 : 0];
    bool memory = rm->kind == XK_MEM;
    if (memory && (static_cast<unsigned>(rm->base) >= 16 || rm->v.add ||
                   rm->v.sub || rm->mod || rm->addr32 || rm->seg))
        return false;

    uint8_t opcode;
    bool escape = false;
    if (op <= X64O_CMP)
        opcode = op * 8 + 2 * load + (size != 1);
    else if (op == X64O_MOV)
        opcode = 0x88 + 2 * load + (size != 1);
    else if (op == X64O_TEST)
        opcode = 0x84 + (size != 1);
    else if (op == X64O_LEA)
        opcode = 0x8d;
    else if (extend) {
        escape = size != 4;
        opcode = escape ? (op == X64O_MOVSX ? 0xbe : 0xb6) + (size == 2) : 0x63;
    } else {
        return false;
    }

    int width = extend ? reg->size : size;
    unsigned base = memory ? static_cast<unsigned>(rm->base) : rm->reg;
    unsigned rex = static_cast<unsigned>(0x40 | ((width == 8) << 3) |
                                         ((reg->reg & 8) >> 1)) |
                   (base >> 3);
    bool byte_rex = reg->needrex || (!memory && rm->needrex);
    unsigned mod = 3, disp_size = 0;
    bool sib = false;
    if (memory) {
        if (rm->index >= 8)
            rex |= 2;
        sib = rm->index >= 0 || (base & 7) == 4;
        int64_t displacement = rm->v.c;
        mod = !displacement && (base & 7) != 5 ? 0
              : fits8(displacement)            ? 1
                                               : 2;
        disp_size = mod == 2 ? 4 : mod;
    }
    bool emit_rex = rex != 0x40 || byte_rex;
    size_t length = (width == 2) + emit_rex + escape + 2 + sib + disp_size;
    uint32_t frag = a->fragment_current;
    elf_code(a->object, frag);
    uint8_t *p = elf_grow(a->object, frag, length);
    if (width == 2)
        *p++ = 0x66;
    if (emit_rex)
        *p++ = static_cast<uint8_t>(rex);
    if (escape)
        *p++ = 0x0f;
    *p++ = opcode;
    *p++ = static_cast<uint8_t>((mod << 6) |
                                (static_cast<unsigned>((reg->reg & 7) << 3)) |
                                (sib ? 4 : base & 7));
    if (sib) {
        unsigned shift = rm->scale == 8   ? 3
                         : rm->scale == 4 ? 2
                                          : rm->scale == 2;
        *p++ = static_cast<uint8_t>(
            (shift << 6) |
            (static_cast<unsigned>((rm->index < 0 ? 4 : rm->index & 7) << 3)) |
            (base & 7));
    }
    if (disp_size == 1)
        *p = static_cast<uint8_t>(rm->v.c);
    if (disp_size == 4)
        vbytes_store_u32(p, static_cast<uint32_t>(rm->v.c));
    return true;
}

/* Restricted to the compiler's well-formed integer operands. Other forms
 * continue through as_x64_insn and its full mnemonic/operand dispatch. */
int as_x64_op(as_context *a, enum X64Op op, int size, XOp *o)
{
    if (a->dwarf_row_is_pending)
        as_dwarf_row_emit(a);
    a->x64_operand_size = 0;
    if (x64_numeric_modrm(a, op, size, o))
        return 0;
    if (op <= X64O_CMP)
        return x64_alu(a, op, size, o, 2);
    if (op == X64O_TEST)
        return x64_test_register(a, size, &o[0], &o[1]);
    if (op == X64O_MOV)
        return x64_mov(a, size, o);
    if (op == X64O_LEA)
        return x64_lea(a, size, o);
    if (op == X64O_MOVSX || op == X64O_MOVZX)
        return x64_mov_extend(a, size, o[1].size, op == X64O_MOVSX, o);
    return as_error_report(a, "invalid structured integer operation");
}

/* A numeric MOVI record has a GPR destination and no relocation. A
 * signed imm32 uses C7 /0 at 64 bits; B8+r carries the other immediates. */
int as_x64_mov_immediate(as_context *a, int reg, int size, int64_t value)
{
    if (a->dwarf_row_is_pending)
        as_dwarf_row_emit(a);
    a->x64_operand_size = 0;
    bool sign_extend = size != 4 && fits32(value);
    bool imm64 =
        size != 4 && !sign_extend && static_cast<uint64_t>(value) > UINT32_MAX;
    uint8_t rex = static_cast<uint8_t>(0x40 | ((sign_extend || imm64) ? 8 : 0) |
                                       (reg >> 3));
    uint32_t frag = a->fragment_current;
    elf_code(a->object, frag);
    size_t length = (rex != 0x40) + 1 + sign_extend + (imm64 ? 8 : 4);
    uint8_t *p = elf_grow(a->object, frag, length);
    if (rex != 0x40)
        *p++ = rex;
    if (sign_extend) {
        *p++ = 0xc7;
        *p++ = 0xc0 | (reg & 7);
    } else {
        *p++ = 0xb8 | (reg & 7);
    }
    if (imm64)
        vbytes_store_u64(p, static_cast<uint64_t>(value));
    else
        vbytes_store_u32(p, static_cast<uint32_t>(value));
    return 0;
}

int as_x64_direct_branch(as_context *a, int condition, uint32_t symbol, int mod)
{
    if (a->dwarf_row_is_pending)
        as_dwarf_row_emit(a);
    a->x64_operand_size = 0;
    if (condition >= 0 && !a->variable_count &&
        !(elf_symp(a->object, symbol)->flags & ESYM_ABS))
        return as_variable_item_label_branch_add(a, condition, symbol);
    return x64_branch(a, condition, as_symbol_value(a, symbol, 0), mod);
}

int as_x64_condition(as_context *a, enum X64ConditionOp op, int condition,
                     int size, XOp *operands)
{
    if (a->dwarf_row_is_pending)
        as_dwarf_row_emit(a);
    a->x64_operand_size = 0;
    return x64_condition_encode(a, condition, size, operands, op);
}

/* ---- BMI1, BMI2 (VEX on general registers), ADX and MOVBE ---- */

/* How a VEX instruction's AT&T operands fill ModRM and VEX.vvvv. */
enum X64BmiForm {
    X64_BMI_SOURCES,   /* r/m, vvvv, reg (andn, mulx, pdep, pext) */
    X64_BMI_COUNT,     /* vvvv, r/m, reg (bzhi, bextr, shlx, shrx, sarx) */
    X64_BMI_GROUP,     /* r/m, vvvv; the digit in ModRM.reg (blsi ...) */
    X64_BMI_IMMEDIATE, /* imm8, r/m, reg (rorx) */
};

struct X64Bmi {
    const char *name;
    enum X64BmiForm form;
    uint8_t map, prefix, opcode, digit;
};

static const struct X64Bmi x64_bmi_instructions[] = {
    {"andn", X64_BMI_SOURCES, 0x38, 0, 0xf2, 0},
    {"mulx", X64_BMI_SOURCES, 0x38, 0xf2, 0xf6, 0},
    {"pdep", X64_BMI_SOURCES, 0x38, 0xf2, 0xf5, 0},
    {"pext", X64_BMI_SOURCES, 0x38, 0xf3, 0xf5, 0},
    {"bzhi", X64_BMI_COUNT, 0x38, 0, 0xf5, 0},
    {"bextr", X64_BMI_COUNT, 0x38, 0, 0xf7, 0},
    {"shlx", X64_BMI_COUNT, 0x38, 0x66, 0xf7, 0},
    {"sarx", X64_BMI_COUNT, 0x38, 0xf3, 0xf7, 0},
    {"shrx", X64_BMI_COUNT, 0x38, 0xf2, 0xf7, 0},
    {"blsr", X64_BMI_GROUP, 0x38, 0, 0xf3, 1},
    {"blsmsk", X64_BMI_GROUP, 0x38, 0, 0xf3, 2},
    {"blsi", X64_BMI_GROUP, 0x38, 0, 0xf3, 3},
    {"rorx", X64_BMI_IMMEDIATE, 0x3a, 0xf2, 0xf0, 0},
};

/* mn is name, with no suffix or the one of a 32- or 64-bit operation: that
 * size, from the suffix or else from the register operand reg; 0 otherwise */
static int x64_name_size(const char *mn, const char *name, const XOp *reg)
{
    size_t n = strlen(name);

    if (strncmp(mn, name, n))
        return 0;
    if (!mn[n]) {
        if (opsize(reg) == 4 || opsize(reg) == 8)
            return opsize(reg);
        return 0;
    }
    if (mn[n + 1] || (mn[n] != 'l' && mn[n] != 'q') ||
        opsize(reg) != sfxsize(mn[n]))
        return 0;
    return sfxsize(mn[n]);
}

static bool x64_is_general(const XOp *o, int size)
{
    return o->kind == XK_REG && o->cls == XR_GPR && o->size == size;
}

/* o as a ModRM.rm operand of a size-byte operation */
static bool x64_general_or_memory(XOp *o, int size)
{
    if (o->kind == XK_EXPR)
        o->kind = XK_MEM;
    return o->kind == XK_MEM || x64_is_general(o, size);
}

static int x64_bmi_vex(as_context *a, const struct X64Bmi *in, int size, XOp *o)
{
    uint8_t opcode[3] = {0x0f, in->map, in->opcode};
    XForm f = F(.w = size == 8, .opsz16 = in->prefix == 0x66, .op = opcode,
                .nop = 3, .vex = 1);
    XOp *rm = &o[0], *extra = nullptr, *reg = nullptr;

    if (in->prefix != 0x66)
        f.rep = in->prefix;
    switch (in->form) {
    case X64_BMI_SOURCES:
        extra = &o[1], reg = &o[2];
        break;
    case X64_BMI_COUNT:
        extra = &o[0], rm = &o[1], reg = &o[2];
        break;
    case X64_BMI_GROUP:
        extra = &o[1];
        break;
    case X64_BMI_IMMEDIATE: {
        int64_t value = 0;

        rm = &o[1], reg = &o[2];
        if (o[0].kind != XK_IMM)
            return as_error_report(a, "invalid operand for instruction");
        f.isz = 1;
        x64_imm(a, &o[0], &f, &value);
        f.imm = value;
        break;
    }
    }
    if (!x64_general_or_memory(rm, size) ||
        (extra && !x64_is_general(extra, size)) ||
        (reg && !x64_is_general(reg, size)))
        return as_error_report(a, "invalid operand for instruction");
    f.rm = rm;
    f.reg = in->digit;
    if (reg)
        f.reg = reg->reg;
    if (extra)
        f.vvvv = extra->reg;
    return x64_emit(a, &f);
}

/* adcx/adox r/m, reg: 66/f3 0f 38 f6 */
static int x64_adx(as_context *a, int prefix, int size, XOp *o)
{
    uint8_t opcode[3] = {0x0f, 0x38, 0xf6};
    XForm f = F(.w = size == 8, .opsz16 = prefix == 0x66, .op = opcode,
                .nop = 3, .reg = o[1].reg, .rm = &o[0]);

    if (prefix != 0x66)
        f.rep = prefix;
    if (!x64_general_or_memory(&o[0], size))
        return as_error_report(a, "invalid operand for instruction");
    return x64_emit(a, &f);
}

/* movbe[wlq] m, reg (0f 38 f0) and reg, m (f1) */
static int x64_movbe(as_context *a, const char *suffix, XOp *o)
{
    uint8_t opcode[3] = {0x0f, 0x38, 0xf0};
    XOp *memory = &o[0], *reg = &o[1];

    if (o[0].kind == XK_REG) {
        reg = &o[0], memory = &o[1];
        opcode[2] = 0xf1;
    }
    if (memory->kind == XK_EXPR)
        memory->kind = XK_MEM;
    int size = opsize(reg);

    if (memory->kind != XK_MEM || size < 2 ||
        (*suffix && (suffix[1] || sfxsize(*suffix) != size)))
        return as_error_report(a, "invalid operand for instruction");
    return x64_emit_form(a, F(.w = size == 8, .opsz16 = size == 2, .op = opcode,
                              .nop = 3, .reg = reg->reg, .rm = memory));
}

VPRIV int x64_i_bmi(as_context *a, char *mn, XOp *o, int nops)
{
    if (nops == 2 && !strncmp(mn, "movbe", 5))
        return x64_movbe(a, mn + 5, o);
    if (nops == 2) {
        int size = x64_name_size(mn, "adcx", &o[1]);

        if (size)
            return x64_adx(a, 0x66, size, o);
        size = x64_name_size(mn, "adox", &o[1]);
        if (size)
            return x64_adx(a, 0xf3, size, o);
    }
    for (const struct X64Bmi &in : x64_bmi_instructions) {
        int operands = 3;

        if (in.form == X64_BMI_GROUP)
            operands = 2;
        if (nops != operands)
            continue;
        int size = x64_name_size(mn, in.name, &o[nops - 1]);

        if (size)
            return x64_bmi_vex(a, &in, size, o);
    }
    return X64_NEXT;
}
