/* gpr.c: x86-64 assembler, the general-purpose families: x64_i_jump (jmp, call, jcc: a branch to a
 * label is a relaxable variable item), x64_i_setcc (setcc, cmovcc), x64_i_bits (shld/shrd, the bt
 * family, prefetch), x64_i_int (the integer instructions, tried by full name and then as stem plus
 * operand-size suffix) and x64_i_movx (movz and movs: movzbl, movsbq, movslq ...).
 *
 * Each returns X64_NEXT for a mnemonic that is not theirs, so asm.c's dispatcher tries the next
 * family; the order is in x64.cppm.  Immediates and displacements that are symbols become fixups on
 * the encoded bytes (x64_emit); operand-size suffixes are split by split_sfx.  Encodings are those
 * LLVM MC picks, so objects stay byte-identical with clang's; src/scripts/vas-enc.py checks them. */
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

/* %cl, the count of a shift */
static bool x64_is_shift_count(const as::XOp *o)
{
    return x64_is_general(o, 1) && o->reg == 1 && !o->hi8;
}

/* o[0], o[1] as the two operands of a size-byte operation: general registers
 * of that size, one of which may be in memory */
static bool x64_general_pair(as::XOp *o, int size)
{
    return x64_general_or_memory(&o[0], size) &&
           x64_general_or_memory(&o[1], size) &&
           (o[0].kind == as::XkReg || o[1].kind == as::XkReg);
}

/* ... the first of which may also be an immediate */
static bool x64_general_operands(as::XOp *o, int size)
{
    if (o[0].kind == as::XkImm)
        return x64_general_or_memory(&o[1], size);
    return x64_general_pair(o, size);
}

/* a register or memory source and a register destination, which have no
 * byte form */
static bool x64_general_load(as::XOp *o, int size)
{
    return size != 1 && x64_general_or_memory(&o[0], size) &&
           x64_is_general(&o[1], size);
}

/* jrcxz, jecxz and loop: an 8-bit displacement only */
static int x64_short_branch(as::Context *a, const char *mn, as::Value target)
{
    static const struct {
        const char *name;
        uint8_t address32, opcode;
    } branches[] = {
        {.name = "jrcxz", .address32 = 0, .opcode = 0xe3},
        {.name = "jecxz", .address32 = 1, .opcode = 0xe3},
        {.name = "loop", .address32 = 0, .opcode = 0xe2},
        {.name = "loope", .address32 = 0, .opcode = 0xe1},
        {.name = "loopz", .address32 = 0, .opcode = 0xe1},
        {.name = "loopne", .address32 = 0, .opcode = 0xe0},
        {.name = "loopnz", .address32 = 0, .opcode = 0xe0},
    };

    for (const auto &branch : branches) {
        if (!mnemonic_is(mn, branch.name))
            continue;
        uint32_t fragment = a->fragment_current;
        size_t length = 2 + static_cast<size_t>(branch.address32);

        obj::elf_code(a->object, fragment);
        uint64_t offset = obj::elf_frag(a->object, fragment)->size;
        uint8_t *p = obj::elf_grow(a->object, fragment, length);

        p[0] = 0x67;
        p[branch.address32] = branch.opcode;
        p[length - 1] = 0;
        target.c -= 1;
        obj::elf_fixup(a->object, fragment, offset + length - 1, p + length - 1,
                       RX8664Pc8, target);
        return 0;
    }
    return as::X64Next;
}

/* where a transaction that is aborted goes on, 32 bits away in any case */
static int x64_begin_transaction(as::Context *a, as::Value target)
{
    constexpr size_t opcode = 2, length = opcode + 4;
    const uint32_t fragment = a->fragment_current;
    obj::elf_code(a->object, fragment);
    const uint64_t offset = obj::elf_frag(a->object, fragment)->size;
    uint8_t *p = obj::elf_grow(a->object, fragment, length);
    memset(p, 0, length);
    p[0] = 0xc7;
    p[1] = 0xf8;
    target.c -= 4;
    obj::elf_fixup(a->object, fragment, offset + opcode, p + opcode, RX8664Pc32,
                   target);
    return 0;
}

int x64_i_jump(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- jumps, calls ---- */
    if (nops == 1 && (*mn == 'j' || *mn == 'l') && o[0].kind == as::XkExpr) {
        int r = x64_short_branch(a, mn, o[0].v);

        if (r != as::X64Next)
            return r;
    }
    if (nops == 1 && mnemonic_is(mn, "xbegin") && o[0].kind == as::XkExpr)
        return x64_begin_transaction(a, o[0].v);
    if (mn[0] == 'j' && nops == 1) {
        const char *c = mn + 1;

        if (mnemonic_is(mn, "jmp") || mnemonic_is(mn, "jmpq")) {
            if (o[0].star || o[0].kind != as::XkExpr) {
                if (!x64_general_or_memory(&o[0], 8))
                    return x64_operands_refused(a);
                return as::x64_emit_form(
                    a, as::XForm{.op = common::text_bytes("\xff"),
                                 .nop = 1,
                                 .reg = 4,
                                 .rm = &o[0],
                                 .gotx = 2});
            }
            return as::x64_branch(a, 16, o[0].v, o[0].mod);
        }
        if ((cc = as::x64_cc(c)) >= 0 && o[0].kind == as::XkExpr)
            return as::x64_branch(a, cc, o[0].v, o[0].mod);
    }
    if ((mnemonic_is(mn, "call") || mnemonic_is(mn, "callq")) && nops == 1) {
        if (o[0].star || o[0].kind != as::XkExpr) {
            if (!x64_general_or_memory(&o[0], 8))
                return x64_operands_refused(a);
            return as::x64_emit_form(a,
                                     as::XForm{.op = common::text_bytes("\xff"),
                                               .nop = 1,
                                               .reg = 2,
                                               .rm = &o[0],
                                               .gotx = 2});
        }
        return as::x64_branch(a, -1, o[0].v, o[0].mod);
    }
    return as::X64Next;
}

static int x64_condition_encode(as::Context *a, int cc, int size, as::XOp *o,
                                as::X64ConditionOp op)
{
    std::array<uint8_t, 2> opcode = {
        0x0f, static_cast<uint8_t>(
                  (op == as::X64ConditionOp::Setcc ? 0x90 : 0x40) + cc)};
    if (op == as::X64ConditionOp::Setcc)
        return as::x64_emit_form(a, as::XForm{.op = opcode.data(),
                                              .nop = 2,
                                              .rm = &o[0],
                                              .rex8 = as::rex8(&o[0])});
    return as::x64_emit_form(a, as::XForm{.w = size == 8,
                                          .opsz16 = size == 2,
                                          .op = opcode.data(),
                                          .nop = 2,
                                          .reg = o[1].reg,
                                          .rm = &o[0]});
}

int x64_i_setcc(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- setcc, cmovcc ---- */
    if (!strncmp(mn, "set", 3) && nops == 1 && (cc = as::x64_cc(mn + 3)) >= 0) {
        if (!x64_general_or_memory(&o[0], 1))
            return x64_operands_refused(a);
        return x64_condition_encode(a, cc, 1, o, as::X64ConditionOp::Setcc);
    }
    if (!strncmp(mn, "cmov", 4) && nops == 2) {
        std::array<char, 16> t;
        size_t n = strlen(mn + 4);
        int s2 = 0;

        memcpy(t.data(), mn + 4, n + 1);
        if ((cc = as::x64_cc(t.data())) < 0 && n > 1 && as::sfxsize(t[n - 1])) {
            s2 = as::sfxsize(t[n - 1]);
            t[n - 1] = 0;
            cc = as::x64_cc(t.data());
        }
        if (cc >= 0) {
            int s = 0;
            if (s2) {
                s = s2;
            } else {
                s = as::opsize(&o[1]);
            }
            if (!x64_general_load(o, s))
                return x64_operands_refused(a);
            return x64_condition_encode(a, cc, s, o, as::X64ConditionOp::Cmov);
        }
    }
    return as::X64Next;
}

int x64_i_bits(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- shld/shrd, bt*, prefetch ---- */
    {
        std::array<char, 32> st2;
        int s2 = 0;

        if (!as::split_sfx(mn, st2.data(), &s2))
            strcpy(st2.data(), mn);
        if ((!strcmp(st2.data(), "shld") || !strcmp(st2.data(), "shrd")) &&
            nops == 3) {
            int z = as::x64_size(a, s2, &o[1], &o[2]), r = st2[2] == 'r';
            as::XOp *d = &o[2];

            if (z == 1 || !x64_is_general(&o[1], z) ||
                !x64_general_or_memory(d, z))
                return x64_operands_refused(a);
            if (x64_is_shift_count(&o[0])) {
                uint8_t selected = 0;
                if (r) {
                    selected = 0xad;
                } else {
                    selected = 0xa5;
                }
                std::array<uint8_t, 2> ops = {0x0f, selected};

                return as::x64_emit_form(a, as::XForm{.w = z == 8,
                                                      .opsz16 = z == 2,
                                                      .op = ops.data(),
                                                      .nop = 2,
                                                      .reg = o[1].reg,
                                                      .rm = d});
            }
            if (o[0].kind != as::XkImm)
                return x64_operands_refused(a);
            {
                int64_t c = 0;
                uint8_t selected_2 = 0;
                if (r) {
                    selected_2 = 0xac;
                } else {
                    selected_2 = 0xa4;
                }
                std::array<uint8_t, 2> ops = {0x0f, selected_2};
                auto f = as::XForm{.w = z == 8,
                                   .opsz16 = z == 2,
                                   .op = ops.data(),
                                   .nop = 2,
                                   .reg = o[1].reg,
                                   .rm = d,
                                   .isz = 1};

                as::x64_imm(a, &o[0], &f, &c);
                f.imm = c;
                return as::x64_emit(a, &f);
            }
        }
        {
            static std::array<const char *const, 4> btn = {"bt", "bts", "btr",
                                                           "btc"};

            for (int k = 0; k < 4; k++)
                if (!strcmp(st2.data(), btn[static_cast<size_t>(k)]) &&
                    nops == 2) {
                    int z = 0;
                    if (s2) {
                        z = s2;
                    } else if (as::opsize(&o[1])) {
                        z = as::opsize(&o[1]);
                    } else {
                        z = as::opsize(&o[0]);
                    }

                    if (z == 1 || o[0].kind == as::XkMem ||
                        o[0].kind == as::XkExpr || !x64_general_operands(o, z))
                        return x64_operands_refused(a);
                    if (o[0].kind == as::XkImm) {
                        int64_t c = 0;
                        auto f = as::XForm{.w = z == 8,
                                           .opsz16 = z == 2,
                                           .op = common::text_bytes("\x0f\xba"),
                                           .nop = 2,
                                           .reg = 4 + k,
                                           .rm = &o[1],
                                           .isz = 1};

                        as::x64_imm(a, &o[0], &f, &c);
                        f.imm = c;
                        return as::x64_emit(a, &f);
                    }
                    {
                        std::array<uint8_t, 2> ops = {
                            0x0f, static_cast<uint8_t>(0xa3 + 8 * k)};

                        return as::x64_emit_form(a, as::XForm{.w = z == 8,
                                                              .opsz16 = z == 2,
                                                              .op = ops.data(),
                                                              .nop = 2,
                                                              .reg = o[0].reg,
                                                              .rm = &o[1]});
                    }
                }
        }
        if (!strncmp(mn, "prefetch", 8) && nops == 1) {
            static const struct {
                const char *n;
                uint8_t op, d;
            } pf[] = {
                {.n = "prefetchnta", .op = 0x18, .d = 0},
                {.n = "prefetcht0", .op = 0x18, .d = 1},
                {.n = "prefetcht1", .op = 0x18, .d = 2},
                {.n = "prefetcht2", .op = 0x18, .d = 3},
                {.n = "prefetchw", .op = 0x0d, .d = 1},
                {.n = "prefetch", .op = 0x0d, .d = 0},
            };

            if (o[0].kind == as::XkExpr)
                o[0].kind = as::XkMem;
            for (auto entry : pf)
                if (mnemonic_is(mn, entry.n)) {
                    std::array<uint8_t, 2> ops = {0x0f, entry.op};

                    if (o[0].kind != as::XkMem)
                        return x64_operands_refused(a);
                    return as::x64_emit_form(a, as::XForm{.op = ops.data(),
                                                          .nop = 2,
                                                          .reg = entry.d,
                                                          .rm = &o[0]});
                }
        }
    }
    return as::X64Next;
}

/* a move between the accumulator and an absolute address, which this form alone
 * holds whole: `movabs`, and any mov whose address 32 bits do not hold */
static int x64_absolute_move(as::Context *a, int size, as::XOp *o, bool written)
{
    bool store = o[0].kind == as::XkReg;
    const as::XOp *reg = &o[!store], *memory = &o[store];

    if (reg->kind != as::XkReg || reg->cls != as::XrGpr || reg->reg != 0 ||
        reg->hi8 || memory->kind != as::XkMem || memory->base >= 0 ||
        memory->index >= 0 || memory->addr32 || !memory->hasv ||
        reg->size != size)
        return as::X64Next;
    if (!written) {
        as::Value address = memory->v;
        int64_t constant = 0;

        if (memory->mod || !as::isconst(a, &address, &constant) ||
            as::fits32(constant))
            return as::X64Next;
    }
    std::array<uint8_t, 1> opcode = {
        static_cast<uint8_t>(0xa0 | store << 1 | (size != 1))};
    auto f = as::XForm{.w = size == 8,
                       .opsz16 = size == 2,
                       .op = opcode.data(),
                       .nop = 1,
                       .segment = memory->seg,
                       .isz = 8};
    int64_t address = 0;

    a->x64_operand_size = 8;
    as::x64_imm(a, memory, &f, &address);
    f.imm = address;
    return as::x64_emit(a, &f);
}

/* movabs: an 8-byte immediate to a register, or an absolute address's move */
static int x64_movabs(as::Context *a, int suffix, as::XOp *o)
{
    if (o[0].kind == as::XkImm) {
        const as::XOp *d = &o[1];
        int64_t c = 0;

        if (!x64_is_general(d, 8) || (suffix && suffix != 8))
            return x64_operands_refused(a);
        auto f = as::XForm{.w = 1,
                           .op = common::text_bytes("\xb8"),
                           .nop = 1,
                           .isz = 8,
                           .oreg = d->reg + 1};

        a->x64_operand_size = 8;
        as::x64_imm(a, &o[0], &f, &c);
        f.imm = c;
        return as::x64_emit(a, &f);
    }
    for (auto &xop : common::vspan(o, 2))
        if (xop.kind == as::XkExpr)
            xop.kind = as::XkMem;
    int size = as::x64_size(a, suffix, &o[0], &o[1]);
    if (!size)
        return 1;
    int result = x64_absolute_move(a, size, o, true);
    if (result != as::X64Next)
        return result;
    return x64_operands_refused(a);
}

/* Shared by text assembly and compiler records: keep encoding decisions in
 * one place, while records supply the already known operation and width. */
static int x64_mov(as::Context *a, int sz, as::XOp *o)
{
    as::XOp *s = &o[0], *d = &o[1];
    int z = as::x64_size(a, sz, s, d);

    a->x64_operand_size = z;
    for (auto &xop : common::vspan(o, 2))
        if (xop.kind == as::XkExpr)
            xop.kind = as::XkMem;
    if (int whole = x64_absolute_move(a, z, o, false); whole != as::X64Next)
        return whole;
    if (s->kind == as::XkImm) {
        int64_t c = 0;
        auto f = as::XForm{
            .w = z == 8, .opsz16 = z == 2, .rex8 = as::rex8(d), .immsgn = 1};
        int sym = as::x64_imm(a, s, &f, &c);

        if (d->kind == as::XkReg) {
            if (z == 8 && (sym || as::fits32(c))) {
                f.op = common::text_bytes("\xc7"), f.nop = 1, f.reg = 0,
                f.rm = d, f.isz = 4, f.imm = c;
                return as::x64_emit(a, &f);
            }
            /* b0+r / b8+r with the whole immediate (movabs for 64 bits) */
            f.op = z == 1 ? common::text_bytes("\xb0")
                          : common::text_bytes("\xb8"),
            f.nop = 1, f.oreg = d->reg + 1;
            f.isz = z, f.imm = c, f.immsgn = 0;
            return as::x64_emit(a, &f);
        }
        f.op = z == 1 ? common::text_bytes("\xc6") : common::text_bytes("\xc7"),
        f.nop = 1, f.reg = 0, f.rm = d, f.isz = z == 8 ? 4 : z, f.imm = c;
        return as::x64_emit(a, &f);
    }
    if (s->kind == as::XkReg && s->cls == as::XrGpr)
        return as::x64_emit_form(
            a, as::XForm{.w = z == 8,
                         .opsz16 = z == 2,
                         .op = z == 1 ? common::text_bytes("\x88")
                                      : common::text_bytes("\x89"),
                         .nop = 1,
                         .reg = s->reg,
                         .rm = d,
                         .rex8 = as::rex8(s) || as::rex8(d)});
    if (d->kind == as::XkReg)
        return as::x64_emit_form(
            a, as::XForm{.w = z == 8,
                         .opsz16 = z == 2,
                         .op = z == 1 ? common::text_bytes("\x8a")
                                      : common::text_bytes("\x8b"),
                         .nop = 1,
                         .reg = d->reg,
                         .rm = s,
                         .rex8 = as::rex8(d),
                         .gotx = 2});
    return as::X64Next;
}

static int x64_lea(as::Context *a, int z, as::XOp *o)
{
    if (o[0].kind == as::XkExpr)
        o[0].kind = as::XkMem;
    return as::x64_emit_form(a, as::XForm{.w = z == 8,
                                          .opsz16 = z == 2,
                                          .op = common::text_bytes("\x8d"),
                                          .nop = 1,
                                          .reg = o[1].reg,
                                          .rm = &o[0]});
}

static int x64_mov_extend(as::Context *a, int from, int to, bool sx, as::XOp *o)
{
    if (o[0].kind == as::XkExpr)
        o[0].kind = as::XkMem;
    if (from == 4 && sx)
        return as::x64_emit_form(a, as::XForm{.w = 1,
                                              .op = common::text_bytes(R"(c)"),
                                              .nop = 1,
                                              .reg = o[1].reg,
                                              .rm = &o[0]});
    {
        std::array<uint8_t, 2> ops = {
            0x0f, static_cast<uint8_t>((sx ? 0xbe : 0xb6) + (from == 2))};

        return as::x64_emit_form(a, as::XForm{.w = to == 8,
                                              .opsz16 = to == 2,
                                              .op = ops.data(),
                                              .nop = 2,
                                              .reg = o[1].reg,
                                              .rm = &o[0],
                                              .rex8 = as::rex8(&o[0])});
    }
}
/* test of an immediate and a register or memory */
static int x64_test_immediate(as::Context *a, int z, const as::XOp *s,
                              as::XOp *d)
{
    int64_t c = 0;
    as::XForm f = {
        .w = z == 8, .opsz16 = z == 2, .rex8 = as::rex8(d), .immsgn = 1};

    as::x64_imm(a, s, &f, &c);
    f.imm = c, f.isz = z == 8 ? 4 : z;
    f.nop = 1;
    if (d->kind == as::XkReg && d->reg == 0 && !d->hi8) {
        f.op = z == 1 ? common::text_bytes("\xa8") : common::text_bytes("\xa9");
        return as::x64_emit(a, &f);
    }
    f.op = z == 1 ? common::text_bytes("\xf6") : common::text_bytes("\xf7");
    f.reg = 0, f.rm = d;
    return as::x64_emit(a, &f);
}

static int x64_test_register(as::Context *a, int z, as::XOp *s, as::XOp *d)
{
    return as::x64_emit_form(
        a, as::XForm{.w = z == 8,
                     .opsz16 = z == 2,
                     .op = z == 1 ? common::text_bytes("\x84")
                                  : common::text_bytes("\x85"),
                     .nop = 1,
                     .reg = s->reg,
                     .rm = d,
                     .rex8 = as::rex8(s) || as::rex8(d),
                     .gotx = 2});
}

static int x64_stack_register(as::Context *a, int size, bool pop,
                              const as::XOp *r)
{
    /* %fs and %gs, the segment registers 64-bit mode has them for */
    if (r->cls == as::XrSeg && (r->reg == 0x64 || r->reg == 0x65) &&
        size != 4) {
        std::array<uint8_t, 2> opcode = {0x0f, 0xa0};

        if (r->reg == 0x65)
            opcode[1] |= 8;
        if (pop)
            opcode[1] |= 1;

        return as::x64_emit_form(
            a, as::XForm{.opsz16 = size == 2, .op = opcode.data(), .nop = 2});
    }
    if (r->cls != as::XrGpr || (r->size != 2 && r->size != 8) ||
        (size && size != r->size))
        return x64_operands_refused(a);
    return as::x64_emit_form(a,
                             as::XForm{.opsz16 = r->size == 2,
                                       .op = pop ? common::text_bytes(R"(X)")
                                                 : common::text_bytes(R"(P)"),
                                       .nop = 1,
                                       .oreg = r->reg + 1});
}

static int x64_imul(as::Context *a, int sz, as::XOp *o, int nops)
{
    int z = as::x64_size(a, sz, &o[0], &o[nops - 1]);

    a->x64_operand_size = z;
    if (nops == 1) {
        if (!x64_general_or_memory(&o[0], z))
            return x64_operands_refused(a);
        return as::x64_emit_form(
            a, as::XForm{.w = z == 8,
                         .opsz16 = z == 2,
                         .op = z == 1 ? common::text_bytes("\xf6")
                                      : common::text_bytes("\xf7"),
                         .nop = 1,
                         .reg = 5,
                         .rm = &o[0],
                         .rex8 = as::rex8(&o[0])});
    }
    bool immediate = o[0].kind == as::XkImm;
    if (nops > 3 || (nops == 3 && !immediate) ||
        !x64_general_load(&o[nops == 3], z)) {
        if (nops != 2 || !immediate || z == 1 || !x64_is_general(&o[1], z))
            return x64_operands_refused(a);
    }
    if (!immediate)
        return as::x64_emit_form(a,
                                 as::XForm{.w = z == 8,
                                           .opsz16 = z == 2,
                                           .op = common::text_bytes("\x0f\xaf"),
                                           .nop = 2,
                                           .reg = o[1].reg,
                                           .rm = &o[0]});
    {
        /* imul $k, src, dst (or imul $k, dst: src = dst) */
        const as::XOp *src = &o[1], *dst = nops == 3 ? &o[2] : &o[1];
        int64_t c = 0;
        auto f = as::XForm{.w = z == 8,
                           .opsz16 = z == 2,
                           .reg = dst->reg,
                           .rm = src,
                           .immsgn = 1};
        int sym = as::x64_imm(a, &o[0], &f, &c);

        f.imm = c;
        if (!sym && as::fits8(c))
            f.op = common::text_bytes(R"(k)"), f.nop = 1, f.isz = 1;
        else
            f.op = common::text_bytes(R"(i)"), f.nop = 1,
            f.isz = z == 2 ? 2 : 4;
        return as::x64_emit(a, &f);
    }
}

/* Size-suffixed scalar instructions dominate text assembly. Dispatch exact
 * spellings here; vector, segment and control-register moves have their own
 * encoders in the ordered family search. */
int x64_scalar_sized(as::Context *a, const char *mn, as::XOp *o, int nops)
{
    if (nops < 1 || nops > 3)
        return as::X64Next;
    for (const auto &xop : common::vspan(o, nops))
        if (xop.kind == as::XkReg && xop.cls != as::XrGpr)
            return as::X64Next;

    const char *suffix = nullptr;
    as::X64Op op{};
    switch (*mn) {
    case 'm':
        if (mn[1] != 'o' || mn[2] != 'v')
            return as::X64Next;
        op = as::X64Op::Mov;
        suffix = mn + 3;
        break;
    case 'a':
        if (mn[1] != 'd' || mn[2] != 'd')
            return as::X64Next;
        op = as::X64Op::Add;
        suffix = mn + 3;
        break;
    case 's':
        if (mn[1] != 'u' || mn[2] != 'b')
            return as::X64Next;
        op = as::X64Op::Sub;
        suffix = mn + 3;
        break;
    case 'p':
        if (nops != 1 || o[0].kind != as::XkReg)
            return as::X64Next;
        if (mn[1] == 'o' && mn[2] == 'p' && mn[3] == 'q' && !mn[4])
            return x64_stack_register(a, 8, true, o);
        if (mn[1] == 'u' && mn[2] == 's' && mn[3] == 'h' && mn[4] == 'q' &&
            !mn[5])
            return x64_stack_register(a, 8, false, o);
        return as::X64Next;
    case 'i': {
        if (mn[1] != 'm' || mn[2] != 'u' || mn[3] != 'l')
            return as::X64Next;
        int size = as::sfxsize(mn[4]);
        if (!size || mn[5])
            return as::X64Next;
        return x64_imul(a, size, o, nops);
    }
    default:
        return as::X64Next;
    }
    int size = as::sfxsize(*suffix);
    if (nops != 2 || !size || suffix[1])
        return as::X64Next;
    if (!x64_general_operands(o, size))
        return x64_operands_refused(a);
    if (op == as::X64Op::Mov)
        return x64_mov(a, size, o);
    return as::x64_alu(a, static_cast<int>(op), size, o, 2);
}

int x64_i_int(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- integer instructions: the full name, then stem + suffix ---- */
    {
        static const auto alu = std::to_array<const char *const>(
            {"add", "or", "adc", "sbb", "and", "sub", "xor", "cmp"});
        static const auto sh = std::to_array<const char *const>(
            {"rol", "ror", "rcl", "rcr", "shl", "shr", "sal", "sar"});
        const char *m = mn;
        int k = 0;

        for (int pass = 0; pass < 2; pass++) {
            if (pass) {
                if (!as::split_sfx(mn, stem.data(), &sz))
                    break;
                m = stem.data();
            }
            for (k = 0; k < 8; k++)
                if (m[0] == alu[static_cast<size_t>(k)][0] &&
                    mnemonic_is(m, alu[static_cast<size_t>(k)])) {
                    if (nops != 2)
                        return as::error_report(a, "invalid operand count");
                    int size = as::x64_size(a, sz, &o[0], &o[1]);
                    if (!x64_general_operands(o, size))
                        return x64_operands_refused(a);
                    return as::x64_alu(a, k, size, o, nops);
                }
            for (k = 0; k < 8; k++)
                if (m[0] == sh[static_cast<size_t>(k)][0] &&
                    mnemonic_is(m, sh[static_cast<size_t>(k)])) {
                    as::XOp *d = &o[nops - 1];
                    int s = as::x64_size(a, sz, d, d), digit = k == 6 ? 4 : k;

                    if (nops > 2 || !x64_general_or_memory(d, s))
                        return x64_operands_refused(a);
                    if (nops == 1)
                        return as::x64_emit_form(
                            a,
                            as::XForm{.w = s == 8,
                                      .opsz16 = s == 2,
                                      .op = s == 1 ? common::text_bytes("\xd0")
                                                   : common::text_bytes("\xd1"),
                                      .nop = 1,
                                      .reg = digit,
                                      .rm = d,
                                      .rex8 = as::rex8(d)});
                    if (x64_is_shift_count(&o[0]))
                        return as::x64_emit_form(
                            a,
                            as::XForm{.w = s == 8,
                                      .opsz16 = s == 2,
                                      .op = s == 1 ? common::text_bytes("\xd2")
                                                   : common::text_bytes("\xd3"),
                                      .nop = 1,
                                      .reg = digit,
                                      .rm = d,
                                      .rex8 = as::rex8(d)});
                    {
                        int64_t c = 0;
                        as::Value v = o[0].v;

                        if (o[0].kind != as::XkImm || !as::isconst(a, &v, &c))
                            return as::error_report(a, "invalid shift count");
                        if (c == 1)
                            return as::x64_emit_form(
                                a,
                                as::XForm{
                                    .w = s == 8,
                                    .opsz16 = s == 2,
                                    .op = s == 1 ? common::text_bytes("\xd0")
                                                 : common::text_bytes("\xd1"),
                                    .nop = 1,
                                    .reg = digit,
                                    .rm = d,
                                    .rex8 = as::rex8(d)});
                        return as::x64_emit_form(
                            a,
                            as::XForm{.w = s == 8,
                                      .opsz16 = s == 2,
                                      .op = s == 1 ? common::text_bytes("\xc0")
                                                   : common::text_bytes("\xc1"),
                                      .nop = 1,
                                      .reg = digit,
                                      .rm = d,
                                      .rex8 = as::rex8(d),
                                      .imm = c,
                                      .isz = 1});
                    }
                }
            if (mnemonic_is(m, "mov") && nops == 2) {
                if (!x64_general_operands(o, as::x64_size(a, sz, &o[0], &o[1])))
                    return x64_operands_refused(a);
                return x64_mov(a, sz, o);
            }
            if (mnemonic_is(m, "movabs") && nops == 2)
                return x64_movabs(a, sz, o);
            if (mnemonic_is(m, "lea") && nops == 2) {
                int z = 0;
                if (sz) {
                    z = sz;
                } else {
                    z = as::opsize(&o[1]);
                }

                if (o[0].kind == as::XkReg || !x64_general_load(o, z))
                    return x64_operands_refused(a);
                return x64_lea(a, z, o);
            }
            if (mnemonic_is(m, "test") && nops == 2) {
                as::XOp *s = &o[0], *d = &o[1];
                int z = as::x64_size(a, sz, s, d);

                a->x64_operand_size = z;
                if (!x64_general_operands(o, z))
                    return x64_operands_refused(a);
                if (s->kind == as::XkMem)
                    s = &o[1], d = &o[0];
                if (s->kind == as::XkImm)
                    return x64_test_immediate(a, z, s, d);
                return x64_test_register(a, z, s, d);
            }
            {
                static const struct {
                    const char *n;
                    uint8_t d;
                } un[] = {
                    {.n = "not", .d = 2},  {.n = "neg", .d = 3},
                    {.n = "mul", .d = 4},  {.n = "div", .d = 6},
                    {.n = "idiv", .d = 7},
                };

                for (auto entry : un)
                    if (mnemonic_is(m, entry.n) && nops == 1) {
                        int z = as::x64_size(a, sz, &o[0], &o[0]);

                        if (!x64_general_or_memory(&o[0], z))
                            return x64_operands_refused(a);
                        return as::x64_emit_form(
                            a,
                            as::XForm{.w = z == 8,
                                      .opsz16 = z == 2,
                                      .op = z == 1 ? common::text_bytes("\xf6")
                                                   : common::text_bytes("\xf7"),
                                      .nop = 1,
                                      .reg = entry.d,
                                      .rm = &o[0],
                                      .rex8 = as::rex8(&o[0])});
                    }
                if ((mnemonic_is(m, "inc") || mnemonic_is(m, "dec")) &&
                    nops == 1) {
                    int z = as::x64_size(a, sz, &o[0], &o[0]);

                    if (!x64_general_or_memory(&o[0], z))
                        return x64_operands_refused(a);
                    return as::x64_emit_form(
                        a, as::XForm{.w = z == 8,
                                     .opsz16 = z == 2,
                                     .op = z == 1 ? common::text_bytes("\xfe")
                                                  : common::text_bytes("\xff"),
                                     .nop = 1,
                                     .reg = m[0] == 'd',
                                     .rm = &o[0],
                                     .rex8 = as::rex8(&o[0])});
                }
            }
            if (mnemonic_is(m, "imul"))
                return x64_imul(a, sz, o, nops);
            if ((mnemonic_is(m, "push") || mnemonic_is(m, "pop")) &&
                nops == 1) {
                int pop = m[1] == 'o';

                if (sz == 1 || sz == 4 || (pop && o[0].kind == as::XkImm))
                    return x64_operands_refused(a);
                if (o[0].kind == as::XkReg)
                    return x64_stack_register(a, sz, pop != 0, o);
                if (o[0].kind == as::XkImm && !pop) {
                    int64_t c = 0;
                    auto f = as::XForm{.opsz16 = sz == 2, .immsgn = 1};
                    uint8_t immediate_size = 4;

                    if (sz == 2)
                        a->x64_operand_size = immediate_size = 2;
                    int sym = as::x64_imm(a, &o[0], &f, &c);

                    f.imm = c;
                    if (!sym && as::fits8(c))
                        f.op = common::text_bytes(R"(j)"), f.nop = 1, f.isz = 1;
                    else
                        f.op = common::text_bytes(R"(h)"), f.nop = 1,
                        f.isz = immediate_size;
                    return as::x64_emit(a, &f);
                }
                if (o[0].kind == as::XkExpr)
                    o[0].kind = as::XkMem;
                return as::x64_emit_form(
                    a, as::XForm{.opsz16 = sz == 2,
                                 .op = pop ? common::text_bytes("\x8f")
                                           : common::text_bytes("\xff"),
                                 .nop = 1,
                                 .reg = pop ? 0 : 6,
                                 .rm = &o[0]});
            }
            if ((mnemonic_is(m, "bsf") || mnemonic_is(m, "bsr") ||
                 mnemonic_is(m, "popcnt") || mnemonic_is(m, "lzcnt") ||
                 mnemonic_is(m, "tzcnt")) &&
                nops == 2) {
                int z = as::x64_size(a, sz, &o[0], &o[1]);
                uint8_t op = 0;
                if (m[0] == 'p') {
                    op = 0xb8;
                } else if (m[0] == 'l') {
                    op = 0xbd;
                } else if (m[0] == 't') {
                    op = 0xbc;
                } else if (m[2] == 'f') {
                    op = 0xbc;
                } else {
                    op = 0xbd;
                }
                std::array<uint8_t, 2> ops = {0x0f, op};

                if (!x64_general_load(o, z))
                    return x64_operands_refused(a);
                return as::x64_emit_form(
                    a, as::XForm{.w = z == 8,
                                 .opsz16 = z == 2,
                                 .rep = m[0] == 'b' ? 0 : 0xf3,
                                 .op = ops.data(),
                                 .nop = 2,
                                 .reg = o[1].reg,
                                 .rm = &o[0]});
            }
            if (mnemonic_is(m, "bswap") && nops == 1) {
                int z = as::x64_size(a, sz, &o[0], &o[0]);

                if ((z != 4 && z != 8) || !x64_is_general(&o[0], z))
                    return x64_operands_refused(a);
                return as::x64_emit_form(
                    a, as::XForm{.w = z == 8,
                                 .op = common::text_bytes("\x0f\xc8"),
                                 .nop = 2,
                                 .oreg = o[0].reg + 1});
            }
            if (mnemonic_is(m, "xchg") && nops == 2) {
                int z = as::x64_size(a, sz, &o[0], &o[1]);
                /* MC: ModRM.reg is the second register, or the one that is */
                as::XOp *r = &o[1], *x = &o[0];

                if (!x64_general_pair(o, z))
                    return x64_operands_refused(a);
                if (r->kind != as::XkReg)
                    r = &o[0], x = &o[1];
                /* (90 does not clear the upper half of %rax, as this one does) */
                bool clears = z == 4 && r->reg == 0 && x->reg == 0;
                if (z != 1 && x->kind == as::XkReg && !clears &&
                    (r->reg == 0 || x->reg == 0)) {
                    /* the accumulator form 90+r */
                    int other = 0;
                    if (r->reg == 0) {
                        other = static_cast<int>(x->reg);
                    } else {
                        other = static_cast<int>(r->reg);
                    }

                    /* (MC: %rax with itself is nop) */
                    return as::x64_emit_form(
                        a, as::XForm{.w = z == 8 && other,
                                     .opsz16 = z == 2,
                                     .op = common::text_bytes("\x90"),
                                     .nop = 1,
                                     .oreg = other + 1});
                }
                return as::x64_emit_form(
                    a, as::XForm{.w = z == 8,
                                 .opsz16 = z == 2,
                                 .op = z == 1 ? common::text_bytes("\x86")
                                              : common::text_bytes("\x87"),
                                 .nop = 1,
                                 .reg = r->reg,
                                 .rm = x,
                                 .rex8 = as::rex8(r) || as::rex8(x)});
            }
            if ((mnemonic_is(m, "cmpxchg") || mnemonic_is(m, "xadd")) &&
                nops == 2) {
                int z = as::x64_size(a, sz, &o[0], &o[1]);
                std::array<uint8_t, 2> ops = {
                    0x0f, static_cast<uint8_t>((m[1] == 'm' ? 0xb0 : 0xc0) +
                                               (z != 1))};

                if (!x64_is_general(&o[0], z) || !x64_general_pair(o, z))
                    return x64_operands_refused(a);
                return as::x64_emit_form(
                    a, as::XForm{.w = z == 8,
                                 .opsz16 = z == 2,
                                 .op = ops.data(),
                                 .nop = 2,
                                 .reg = o[0].reg,
                                 .rm = &o[1],
                                 .rex8 = as::rex8(&o[0]) || as::rex8(&o[1])});
            }
        }
    }
    return as::X64Next;
}

int x64_i_movx(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- movz/movs: movzbl, movsbq, movslq ... ---- */
    if ((!strncmp(mn, "movz", 4) || !strncmp(mn, "movs", 4)) && nops == 2 &&
        o[1].kind == as::XkReg && o[1].cls == as::XrGpr &&
        (strlen(mn) == 5 || strlen(mn) == 6)) {
        int from = as::sfxsize(mn[4]),
            to = mn[5] ? as::sfxsize(mn[5]) : o[1].size, sx = mn[3] == 's';

        if (from && from < to && to == o[1].size &&
            (from < 4 || (from == 4 && sx))) {
            if (!x64_general_or_memory(&o[0], from))
                return x64_operands_refused(a);
            return x64_mov_extend(a, from, to, sx, o);
        }
    }
    /* AT&T movzx/movsx with register operands: the widths are the registers' (a memory source is ambiguous, as MC) */
    if ((mnemonic_is(mn, "movzx") || mnemonic_is(mn, "movsx")) && nops == 2 &&
        o[0].kind == as::XkReg && o[0].cls == as::XrGpr &&
        o[1].kind == as::XkReg && o[1].cls == as::XrGpr) {
        int from = o[0].size, to = o[1].size, sx = mn[3] == 's';

        if (from < to && (from < 4 || (from == 4 && sx)))
            return x64_mov_extend(a, from, to, sx, o);
    }
    return as::error_report(a, "invalid instruction mnemonic '%s'", mn);
}

/* Scalar ModRM instructions from compiler records have a known width and
 * register class. Write their numeric operands straight to the fragment.
 * Symbolic displacements and immediates still use the relocation encoder. */
static bool x64_numeric_modrm(as::Context *a, as::X64Op op, int size,
                              const as::XOp *o)
{
    if (o[0].kind == as::XkImm || a->x64_lock_prefix)
        return false;
    bool extend = op == as::X64Op::Movsx || op == as::X64Op::Movzx;
    bool load = extend || o[0].kind == as::XkMem;
    int selected = 0;
    if (load) {
        selected = 0;
    } else {
        selected = 1;
    }
    const as::XOp *rm = &o[selected];
    int selected_2 = 0;
    if (load) {
        selected_2 = 1;
    } else {
        selected_2 = 0;
    }
    const as::XOp *reg = &o[selected_2];
    bool memory = rm->kind == as::XkMem;
    if (memory && (static_cast<unsigned>(rm->base) >= 16 || rm->v.add ||
                   rm->v.sub || rm->mod || rm->addr32 || rm->seg))
        return false;

    uint8_t opcode = 0;
    bool escape = false;
    if (op <= as::X64Op::Cmp)
        opcode = static_cast<uint8_t>(static_cast<int>(op) * 8 + 2 * load +
                                      (size != 1));
    else if (op == as::X64Op::Mov)
        opcode = 0x88 + 2 * load + (size != 1);
    else if (op == as::X64Op::Test)
        opcode = 0x84 + (size != 1);
    else if (op == as::X64Op::Lea)
        opcode = 0x8d;
    else if (extend) {
        escape = size != 4;
        if (escape) {
            opcode = static_cast<uint8_t>(
                (op == as::X64Op::Movsx ? 0xbe : 0xb6) + (size == 2));
        } else {
            opcode = 0x63;
        }
    } else {
        return false;
    }

    int width = 0;
    if (extend) {
        width = static_cast<int>(reg->size);
    } else {
        width = size;
    }
    unsigned base = 0;
    if (memory) {
        base = static_cast<unsigned>(rm->base);
    } else {
        base = rm->reg;
    }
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
        if (!displacement && (base & 7) != 5) {
            mod = 0;
        } else if (as::fits8(displacement)) {
            mod = 1;
        } else {
            mod = 2;
        }
        if (mod == 2) {
            disp_size = 4;
        } else {
            disp_size = mod;
        }
    }
    bool emit_rex = rex != 0x40 || byte_rex;
    size_t length = (width == 2) + emit_rex + escape + 2 + sib + disp_size;
    uint32_t frag = a->fragment_current;
    obj::elf_code(a->object, frag);
    uint8_t *p = obj::elf_grow(a->object, frag, length);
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
        unsigned shift = 0;
        if (rm->scale == 8) {
            shift = 3;
        } else if (rm->scale == 4) {
            shift = 2;
        } else {
            shift = rm->scale == 2;
        }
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
int x64_op(as::Context *a, as::X64Op op, int size, as::XOp *o)
{
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    a->x64_operand_size = 0;
    if (x64_numeric_modrm(a, op, size, o))
        return 0;
    if (op <= as::X64Op::Cmp)
        return as::x64_alu(a, static_cast<int>(op), size, o, 2);
    if (op == as::X64Op::Test && o[0].kind == as::XkImm)
        return x64_test_immediate(a, size, &o[0], &o[1]);
    if (op == as::X64Op::Test)
        return x64_test_register(a, size, &o[0], &o[1]);
    if (op == as::X64Op::Mov)
        return x64_mov(a, size, o);
    if (op == as::X64Op::Lea)
        return x64_lea(a, size, o);
    if (op == as::X64Op::Movsx || op == as::X64Op::Movzx)
        return x64_mov_extend(a, size, o[1].size, op == as::X64Op::Movsx, o);
    return as::error_report(a, "invalid structured integer operation");
}

/* A numeric MOVI record has a GPR destination and no relocation. A
 * signed imm32 uses C7 /0 at 64 bits; B8+r carries the other immediates. */
int x64_mov_immediate(as::Context *a, int reg, int size, int64_t value)
{
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    a->x64_operand_size = 0;
    bool sign_extend = size != 4 && as::fits32(value);
    bool imm64 =
        size != 4 && !sign_extend && static_cast<uint64_t>(value) > UINT32_MAX;
    auto rex = static_cast<uint8_t>(0x40 | ((sign_extend || imm64) ? 8 : 0) |
                                    (reg >> 3));
    uint32_t frag = a->fragment_current;
    obj::elf_code(a->object, frag);
    size_t length = (rex != 0x40) + 1 + sign_extend + (imm64 ? 8 : 4);
    uint8_t *p = obj::elf_grow(a->object, frag, length);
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

int x64_direct_branch(as::Context *a, int condition, uint32_t symbol, int mod)
{
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    a->x64_operand_size = 0;
    if (condition >= 0 && a->variables.empty() &&
        !(obj::elf_symp(a->object, symbol)->flags & obj::EsymAbs))
        return as::variable_item_label_branch_add(a, condition, symbol);
    return as::x64_branch(a, condition, as::symbol_value(a, symbol, 0), mod);
}

int x64_condition(as::Context *a, as::X64ConditionOp op, int condition,
                  int size, as::XOp *operands)
{
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    a->x64_operand_size = 0;
    return x64_condition_encode(a, condition, size, operands, op);
}

/* ---- BMI1, BMI2 (VEX on general registers), ADX and MOVBE ---- */

/* How a VEX instruction's AT&T operands fill ModRM and VEX.vvvv. */
enum class X64BmiForm : uint8_t {
    X64BmiSources,   /* r/m, vvvv, reg (andn, mulx, pdep, pext) */
    X64BmiCount,     /* vvvv, r/m, reg (bzhi, bextr, shlx, shrx, sarx) */
    X64BmiGroup,     /* r/m, vvvv; the digit in ModRM.reg (blsi ...) */
    X64BmiImmediate, /* imm8, r/m, reg (rorx) */
};
using enum X64BmiForm;

struct X64Bmi {
    const char *name;
    X64BmiForm form;
    uint8_t map, prefix, opcode, digit;
};

static const auto x64_bmi_instructions = std::to_array<const struct X64Bmi>({
    {.name = "andn",
     .form = as::X64BmiSources,
     .map = 0x38,
     .prefix = 0,
     .opcode = 0xf2,
     .digit = 0},
    {.name = "mulx",
     .form = as::X64BmiSources,
     .map = 0x38,
     .prefix = 0xf2,
     .opcode = 0xf6,
     .digit = 0},
    {.name = "pdep",
     .form = as::X64BmiSources,
     .map = 0x38,
     .prefix = 0xf2,
     .opcode = 0xf5,
     .digit = 0},
    {.name = "pext",
     .form = as::X64BmiSources,
     .map = 0x38,
     .prefix = 0xf3,
     .opcode = 0xf5,
     .digit = 0},
    {.name = "bzhi",
     .form = as::X64BmiCount,
     .map = 0x38,
     .prefix = 0,
     .opcode = 0xf5,
     .digit = 0},
    {.name = "bextr",
     .form = as::X64BmiCount,
     .map = 0x38,
     .prefix = 0,
     .opcode = 0xf7,
     .digit = 0},
    {.name = "shlx",
     .form = as::X64BmiCount,
     .map = 0x38,
     .prefix = 0x66,
     .opcode = 0xf7,
     .digit = 0},
    {.name = "sarx",
     .form = as::X64BmiCount,
     .map = 0x38,
     .prefix = 0xf3,
     .opcode = 0xf7,
     .digit = 0},
    {.name = "shrx",
     .form = as::X64BmiCount,
     .map = 0x38,
     .prefix = 0xf2,
     .opcode = 0xf7,
     .digit = 0},
    {.name = "blsr",
     .form = as::X64BmiGroup,
     .map = 0x38,
     .prefix = 0,
     .opcode = 0xf3,
     .digit = 1},
    {.name = "blsmsk",
     .form = as::X64BmiGroup,
     .map = 0x38,
     .prefix = 0,
     .opcode = 0xf3,
     .digit = 2},
    {.name = "blsi",
     .form = as::X64BmiGroup,
     .map = 0x38,
     .prefix = 0,
     .opcode = 0xf3,
     .digit = 3},
    {.name = "rorx",
     .form = as::X64BmiImmediate,
     .map = 0x3a,
     .prefix = 0xf2,
     .opcode = 0xf0,
     .digit = 0},
});

/* mn is name, with no suffix or the one of a 32- or 64-bit operation: that
 * size, from the suffix or else from the register operand reg; 0 otherwise */
static int x64_name_size(const char *mn, const char *name, const as::XOp *reg)
{
    size_t n = strlen(name);

    if (strncmp(mn, name, n))
        return 0;
    if (!mn[n]) {
        if (as::opsize(reg) == 4 || as::opsize(reg) == 8)
            return as::opsize(reg);
        return 0;
    }
    if (mn[n + 1] || (mn[n] != 'l' && mn[n] != 'q') ||
        as::opsize(reg) != as::sfxsize(mn[n]))
        return 0;
    return as::sfxsize(mn[n]);
}

static int x64_bmi_vex(as::Context *a, const struct X64Bmi *in, int size,
                       as::XOp *o)
{
    std::array<uint8_t, 3> opcode = {0x0f, in->map, in->opcode};
    auto f = as::XForm{.w = size == 8,
                       .opsz16 = in->prefix == 0x66,
                       .op = opcode.data(),
                       .nop = 3,
                       .vex = 1};
    as::XOp *rm = &o[0], *extra = nullptr, *reg = nullptr;

    if (in->prefix != 0x66)
        f.rep = in->prefix;
    switch (in->form) {
    case as::X64BmiSources:
        extra = &o[1], reg = &o[2];
        break;
    case as::X64BmiCount:
        extra = &o[0], rm = &o[1], reg = &o[2];
        break;
    case as::X64BmiGroup:
        extra = &o[1];
        break;
    case as::X64BmiImmediate: {
        int64_t value = 0;

        rm = &o[1], reg = &o[2];
        if (o[0].kind != as::XkImm)
            return x64_operands_refused(a);
        f.isz = 1;
        as::x64_imm(a, &o[0], &f, &value);
        f.imm = value;
        break;
    }
    }
    if (!x64_general_or_memory(rm, size) ||
        (extra && !x64_is_general(extra, size)) ||
        (reg && !x64_is_general(reg, size)))
        return x64_operands_refused(a);
    f.rm = rm;
    f.reg = in->digit;
    if (reg)
        f.reg = reg->reg;
    if (extra)
        f.vvvv = extra->reg;
    return as::x64_emit(a, &f);
}

/* adcx/adox r/m, reg: 66/f3 0f 38 f6 */
static int x64_adx(as::Context *a, int prefix, int size, as::XOp *o)
{
    std::array<uint8_t, 3> opcode = {0x0f, 0x38, 0xf6};
    auto f = as::XForm{.w = size == 8,
                       .opsz16 = prefix == 0x66,
                       .op = opcode.data(),
                       .nop = 3,
                       .reg = o[1].reg,
                       .rm = &o[0]};

    if (prefix != 0x66)
        f.rep = prefix;
    if (!x64_general_load(o, size))
        return x64_operands_refused(a);
    return as::x64_emit(a, &f);
}

/* movbe[wlq] m, reg (0f 38 f0) and reg, m (f1) */
static int x64_movbe(as::Context *a, const char *suffix, as::XOp *o)
{
    std::array<uint8_t, 3> opcode = {0x0f, 0x38, 0xf0};
    as::XOp *memory = &o[0], *reg = &o[1];

    if (o[0].kind == as::XkReg) {
        reg = &o[0], memory = &o[1];
        opcode[2] = 0xf1;
    }
    if (memory->kind == as::XkExpr)
        memory->kind = as::XkMem;
    int size = as::opsize(reg);

    if (memory->kind != as::XkMem || size < 2 ||
        (*suffix && (suffix[1] || as::sfxsize(*suffix) != size)))
        return x64_operands_refused(a);
    return as::x64_emit_form(a, as::XForm{.w = size == 8,
                                          .opsz16 = size == 2,
                                          .op = opcode.data(),
                                          .nop = 3,
                                          .reg = reg->reg,
                                          .rm = memory});
}

int x64_i_bmi(as::Context *a, char *mn, as::XOp *o, int nops)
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

        if (in.form == as::X64BmiGroup)
            operands = 2;
        if (nops != operands)
            continue;
        int size = x64_name_size(mn, in.name, &o[nops - 1]);

        if (size)
            return x64_bmi_vex(a, &in, size, o);
    }
    return as::X64Next;
}

} // namespace as

} // extern "C++"
