/* vcc code generator: printer: records -> assembly text */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* ---------------- printer: records -> assembly text ---------------- */

void a64_print_label(common::Buffer *b, uint32_t fid, uint32_t l)
{
    common::vtext_string_append(b, ".LBB");
    common::vtext_hex_digits_append(b, fid);
    common::vtext_char_append(b, '_');
    common::vtext_hex_digits_append(b, l);
}

static void a64_print_move_immediate(common::Buffer *b, int rd, int x,
                                     uint64_t v)
{
    int nz = 0, nf = 0, chunks = x ? 4 : 2;
    bool first = true, neg = false;

    if (!x)
        v &= 0xffffffffu;
    for (int i = 0; i < chunks; i++) {
        auto h = static_cast<uint16_t>(v >> (16 * i));

        nz += h != 0;
        nf += h == 0xffff;
    }
    if (nz <= 1 || (chunks - nf) <= 1 ||
        a64_logical_immediate_is_encodable(v, x)) {
        common::vtext_string_append(b, "\tmov\t");
        a64_register_name_append(b, rd, x);
        common::vtext_string_append(b, ", #");
        if (x)
            common::vtext_hex_prefixed_append(b, v);
        else
            common::vtext_hex_prefixed_append(b, static_cast<uint32_t>(v));
        common::vtext_char_append(b, '\n');
        return;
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
            const char *selected_2 = nullptr;
            if (neg) {
                selected_2 = "\tmovn\t";
            } else {
                selected_2 = "\tmovz\t";
            }
            common::vtext_string_append(b, selected_2);
            if (neg) {
                h = static_cast<uint16_t>(~h);
            }
            first = false;
        } else {
            common::vtext_string_append(b, "\tmovk\t");
        }
        a64_register_name_append(b, rd, x);
        common::vtext_string_append(b, ", #");
        common::vtext_unsigned_append(b, h);
        if (i) {
            common::vtext_string_append(b, ", lsl #");
            common::vtext_unsigned_append(b, static_cast<uint64_t>(16 * i));
        }
        common::vtext_char_append(b, '\n');
    }
    if (first)
        a64_print_move_immediate(b, rd, x, 0);
}

static constexpr std::array<std::array<std::array<std::array<char, 8>, 3>, 4>,
                            2>
    a64_load_names = {{{{{{{"ldrb"}, {"ldrsb"}, {"ldrsb"}}},
                         {{{"ldrh"}, {"ldrsh"}, {"ldrsh"}}},
                         {{{"ldr"}, {"ldrsw"}, {"ldr"}}},
                         {{{"ldr"}, {"ldr"}, {"ldr"}}}}},
                       {{{{{"ldurb"}, {"ldursb"}, {"ldursb"}}},
                         {{{"ldurh"}, {"ldursh"}, {"ldursh"}}},
                         {{{"ldur"}, {"ldursw"}, {"ldur"}}},
                         {{{"ldur"}, {"ldur"}, {"ldur"}}}}}}};
static constexpr std::array<std::array<std::array<char, 8>, 4>, 2>
    a64_store_names = {{{{{"strb"}, {"strh"}, {"str"}, {"str"}}},
                        {{{"sturb"}, {"sturh"}, {"stur"}, {"stur"}}}}};

static inline int a64_print_load_is_wide(const A64Record *i)
{
    return i->size == 3 || ((i->opcode == A64OpLd || i->opcode == A64OpLdx ||
                             i->opcode == A64OpLdlo) &&
                            i->condition == 1);
}

static void a64_print_memory(common::Buffer *b, const A64Record *i)
{
    int64_t off = i->immediate;
    int sz = i->size, scaled = 0, base = i->rn;
    int x = i->opcode == A64OpSt ? sz == 3 : a64_print_load_is_wide(i),
        v = i->opcode == A64OpLdf || i->opcode == A64OpStf;

    scaled = off >= 0 && (off & ((1 << sz) - 1)) == 0 && (off >> sz) < 4096;
    if (!scaled && !(off >= -256 && off < 256)) {
        a64_print_move_immediate(b, RX17, 1, static_cast<uint64_t>(off));
        common::vtext_string_append(b, "\tadd\tx17, ");
        a64_register_name_append(b, base, 1);
        common::vtext_string_append(b, ", x17\n");
        base = RX17;
        off = 0;
        scaled = 1;
    }
    common::vtext_char_append(b, '\t');
    if (i->opcode == A64OpSt || i->opcode == A64OpStf)
        common::vtext_name_append(
            b, a64_store_names[!scaled][static_cast<size_t>(sz)].data());
    else
        common::vtext_name_append(
            b, a64_load_names[!scaled][static_cast<size_t>(sz)]
                             [v ? 0 : i->condition]
                                 .data());
    common::vtext_char_append(b, '\t');
    if (v) {
        char selected = 0;
        if (sz == 3) {
            selected = 'd';
        } else {
            selected = 's';
        }
        common::vtext_char_append(b, selected);
        common::vtext_unsigned_append(b, i->rd);
    } else {
        a64_register_name_append(b, i->rd, x);
    }
    common::vtext_string_append(b, ", [");
    a64_register_name_append(b, base, 1);
    if (off) {
        common::vtext_string_append(b, ", #");
        common::vtext_signed_append(b, off);
    }
    common::vtext_string_append(b, "]\n");
}

/* A mnemonic padded with NULs to the 8 bytes vtext_name_append reads. */
struct A64Mnemonic {
    std::array<char, 8> text{};
    constexpr A64Mnemonic() = default;
    constexpr A64Mnemonic(const char *name)
    {
        for (size_t n = 0; name[n]; n++)
            text[n] = name[n];
    }
    constexpr operator const char *() const
    {
        return text.data();
    }
};

static constexpr auto a64_alu_names =
    common::indexed_table<codegen::A64Mnemonic, A64OpStf + 1>(
        {{A64OpAdd, "add"},     {A64OpSub, "sub"},     {A64OpAdds, "adds"},
         {A64OpSubs, "subs"},   {A64OpAnd, "and"},     {A64OpOrr, "orr"},
         {A64OpEor, "eor"},     {A64OpAnds, "ands"},   {A64OpBic, "bic"},
         {A64OpOrn, "orn"},     {A64OpAdc, "adc"},     {A64OpSbc, "sbc"},
         {A64OpAdcs, "adcs"},   {A64OpSbcs, "sbcs"},   {A64OpAddi, "add"},
         {A64OpSubi, "sub"},    {A64OpAddsi, "adds"},  {A64OpSubsi, "subs"},
         {A64OpAndi, "and"},    {A64OpOrri, "orr"},    {A64OpEori, "eor"},
         {A64OpAndsi, "ands"},  {A64OpMadd, "madd"},   {A64OpMsub, "msub"},
         {A64OpSdiv, "sdiv"},   {A64OpUdiv, "udiv"},   {A64OpSmulh, "smulh"},
         {A64OpUmulh, "umulh"}, {A64OpLslv, "lsl"},    {A64OpLsrv, "lsr"},
         {A64OpAsrv, "asr"},    {A64OpSbfm, "sbfm"},   {A64OpUbfm, "ubfm"},
         {A64OpBfm, "bfm"},     {A64OpCsel, "csel"},   {A64OpCsinc, "csinc"},
         {A64OpCsinv, "csinv"}, {A64OpCsneg, "csneg"}, {A64OpClz, "clz"},
         {A64OpCls, "cls"},     {A64OpRbit, "rbit"},   {A64OpRev, "rev"},
         {A64OpRev16, "rev16"}, {A64OpRev32, "rev32"}});

static void a64_print_three_registers(common::Buffer *b, const char *mn,
                                      const A64Record *i)
{
    common::vtext_char_append(b, '\t');
    common::vtext_name_append(b, mn);
    common::vtext_char_append(b, '\t');
    a64_register_name_append(b, i->rd, i->size);
    common::vtext_string_append(b, ", ");
    a64_register_name_append(b, i->rn, i->size);
    common::vtext_string_append(b, ", ");
    a64_register_name_append(b, i->rm, i->size);
}

static void a64_print_add_immediate(common::Buffer *b, const A64Record *i)
{
    int op = i->opcode;
    int64_t v = i->immediate;
    bool flags = op == A64OpAddsi || op == A64OpSubsi;
    bool sub = op == A64OpSubi || op == A64OpSubsi;

    /* Flipping ADD/SUB at signed minimum changes the overflow flag. */
    if (v < 0 && v != INT64_MIN &&
        (i->size || !flags ||
         static_cast<uint32_t>(v) != UINT32_C(0x80000000))) {
        v = -v;
        sub = !sub;
    }
    if (!i->size)
        v &= 0xffffffff;
    if (v >= 0 && (v < 4096 || ((v & 0xfff) == 0 && v < (1 << 24)) ||
                   (!flags && v < (1 << 24)))) {
        const char *mn = nullptr;
        if (sub) {
            if (flags) {
                mn = "subs";
            } else {
                mn = "sub";
            }
        } else if (flags) {
            mn = "adds";
        } else {
            mn = "add";
        }
        int rn = i->rn;

        if (v >= 4096 && (v & 0xfff)) {
            common::vtext_char_append(b, '\t'),
                common::vtext_string_append(b, mn),
                common::vtext_char_append(b, '\t');
            a64_register_name_append(b, i->rd, i->size);
            common::vtext_string_append(b, ", ");
            a64_register_name_append(b, rn, i->size);
            common::vtext_string_append(b, ", #"),
                common::vtext_signed_append(b, v >> 12),
                common::vtext_string_append(b, ", lsl #12\n");
            rn = i->rd;
            v &= 0xfff;
        }
        common::vtext_char_append(b, '\t'), common::vtext_string_append(b, mn),
            common::vtext_char_append(b, '\t');
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, rn, i->size);
        if ((v & 0xfff) == 0 && v)
            common::vtext_string_append(b, ", #"),
                common::vtext_signed_append(b, v >> 12),
                common::vtext_string_append(b, ", lsl #12\n");
        else
            common::vtext_string_append(b, ", #"),
                common::vtext_signed_append(b, v),
                common::vtext_char_append(b, '\n');
        return;
    }
    a64_print_move_immediate(b, RX17, i->size, static_cast<uint64_t>(v));
    common::vtext_char_append(b, '\t'),
        common::vtext_string_append(b, sub ? (flags ? "subs" : "sub")
                                           : (flags ? "adds" : "add")),
        common::vtext_char_append(b, '\t');
    a64_register_name_append(b, i->rd, i->size);
    common::vtext_string_append(b, ", ");
    a64_register_name_append(b, i->rn, i->size);
    const char *selected = nullptr;
    if (i->size) {
        selected = ", x17\n";
    } else {
        selected = ", w17\n";
    }
    common::vtext_string_append(b, selected);
}

/* a register name (x0, w30, b1, q7, v31, sp, xzr, ...) */
static bool a64_print_text_is_register(const char *p, size_t n)
{
    static const auto sp = std::to_array<const char *const>(
        {"sp", "wsp", "xzr", "wzr", "lr", "fp"});

    for (const auto *entry : sp)
        if (n == strlen(entry) && !memcmp(p, entry, n))
            return true;
    if (n < 2 || n > 3 || !strchr("bhsdqvwxz", p[0]) || p[1] < '0' ||
        p[1] > '9')
        return false;
    auto r = static_cast<unsigned>(p[1] - '0');

    if (n == 3) {
        if (p[2] < '0' || p[2] > '9' || p[1] == '0')
            return false;
        r = r * 10 + (static_cast<unsigned>(p[2] - '0'));
    }
    return r < 32;
}

void a64_record_print(cc::Unit *c, common::Buffer *b, const A64Record *i,
                      uint32_t fid, const char *raw)
{
    switch (i->opcode) {
    case A64OpLabel:
        a64_print_label(b, fid, i->label);
        common::vtext_string_append(b, ":\n");
        return;
    case A64OpRaw:
        if (i->condition) /* inline asm between clang's markers (src/scripts/vcc-fpcheck.py) */
            common::vtext_string_append(b, "\t//APP\n");
        common::vtext_append(b, raw + i->offset, i->reference);
        common::vtext_char_append(b, '\n');
        if (i->condition)
            common::vtext_string_append(b, "\t//NO_APP\n");
        return;
    case A64OpAdd:
    case A64OpSub:
    case A64OpAdds:
    case A64OpSubs:
    case A64OpAnd:
    case A64OpOrr:
    case A64OpEor:
    case A64OpAnds:
    case A64OpBic:
    case A64OpOrn:
    case A64OpAdc:
    case A64OpSbc:
    case A64OpAdcs:
    case A64OpSbcs:
        if (i->condition >= 8) { /* extended register */
            static constexpr std::array<std::array<char, 5>, 8> xn = {
                {{"uxtb"},
                 {"uxth"},
                 {"uxtw"},
                 {"uxtx"},
                 {"sxtb"},
                 {"sxth"},
                 {"sxtw"},
                 {"sxtx"}}};
            int o = i->condition - 8;

            common::vtext_char_append(b, '\t'),
                common::vtext_name_append(b, a64_alu_names[i->opcode]),
                common::vtext_char_append(b, '\t');
            a64_register_name_append(b, i->rd, i->size),
                common::vtext_string_append(b, ", ");
            a64_register_name_append(b, i->rn, i->size),
                common::vtext_string_append(b, ", ");
            a64_register_name_append(b, i->rm, (o & 3) == 3),
                common::vtext_string_append(b, ", "),
                common::vtext_string_append(b,
                                            xn[static_cast<size_t>(o)].data());
            if (i->shift)
                common::vtext_string_append(b, " #"),
                    common::vtext_unsigned_append(b, i->shift);
            common::vtext_char_append(b, '\n');
            return;
        }
        a64_print_three_registers(b, a64_alu_names[i->opcode], i);
        if (i->shift) {
            const char *selected = nullptr;
            if (i->condition == 0) {
                selected = ", lsl #";
            } else if (i->condition == 1) {
                selected = ", lsr #";
            } else {
                selected = ", asr #";
            }
            common::vtext_string_append(b, selected);
            common::vtext_unsigned_append(b, i->shift);
        }
        common::vtext_char_append(b, '\n');
        return;
    case A64OpAddi:
    case A64OpSubi:
    case A64OpAddsi:
    case A64OpSubsi:
        a64_print_add_immediate(b, i);
        return;
    case A64OpAndi:
    case A64OpOrri:
    case A64OpEori:
    case A64OpAndsi:
        common::vtext_char_append(b, '\t');
        common::vtext_name_append(b, a64_alu_names[i->opcode]);
        common::vtext_char_append(b, '\t');
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, i->size);
        common::vtext_string_append(b, ", #");
        {
            uint64_t selected_2 = 0;
            if (i->size) {
                selected_2 = static_cast<uint64_t>(i->immediate);
            } else {
                selected_2 = static_cast<uint32_t>(i->immediate);
            }
            common::vtext_hex_prefixed_append(b, selected_2);
            common::vtext_char_append(b, '\n');
            return;
        }
    case A64OpMovi:
        a64_print_move_immediate(b, i->rd, i->size,
                                 static_cast<uint64_t>(i->immediate));
        return;
    case A64OpMov:
        common::vtext_string_append(b, "\tmov\t");
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, i->size);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpMadd:
    case A64OpMsub:
        a64_print_three_registers(b, a64_alu_names[i->opcode], i);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->ra, i->size);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpSdiv:
    case A64OpUdiv:
    case A64OpSmulh:
    case A64OpUmulh:
    case A64OpLslv:
    case A64OpLsrv:
    case A64OpAsrv:
        a64_print_three_registers(b, a64_alu_names[i->opcode], i);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpSbfm:
    case A64OpUbfm:
    case A64OpBfm:
        common::vtext_char_append(b, '\t');
        common::vtext_name_append(b, a64_alu_names[i->opcode]);
        common::vtext_char_append(b, '\t');
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, i->size);
        common::vtext_string_append(b, ", #");
        common::vtext_unsigned_append(b, static_cast<uint64_t>(i->immediate));
        common::vtext_string_append(b, ", #");
        common::vtext_unsigned_append(b, i->shift);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpCsel:
    case A64OpCsinc:
    case A64OpCsinv:
    case A64OpCsneg:
        a64_print_three_registers(b, a64_alu_names[i->opcode], i);
        common::vtext_string_append(b, ", ");
        common::vtext_name_append(b, a64_condition_names[i->condition].data());
        common::vtext_char_append(b, '\n');
        return;
    case A64OpClz:
    case A64OpCls:
    case A64OpRbit:
    case A64OpRev:
    case A64OpRev16:
    case A64OpRev32:
        common::vtext_char_append(b, '\t');
        common::vtext_name_append(b, a64_alu_names[i->opcode]);
        common::vtext_char_append(b, '\t');
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, i->size);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpLd:
    case A64OpSt:
    case A64OpLdf:
    case A64OpStf:
        a64_print_memory(b, i);
        return;
    case A64OpSmaddl:
    case A64OpUmaddl: {
        const char *selected_3 = nullptr;
        if (i->opcode == A64OpSmaddl) {
            selected_3 = "\tsmaddl\t";
        } else {
            selected_3 = "\tumaddl\t";
        }
        common::vtext_string_append(b, selected_3);
    }
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, 0);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rm, 0);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->ra, 1);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpLdx:
    case A64OpStx:
        common::vtext_char_append(b, '\t');
        {
            const char *selected_4 = nullptr;
            if (i->opcode == A64OpStx) {
                selected_4 = a64_store_names[0][i->size].data();
            } else {
                selected_4 = a64_load_names[0][i->size][i->condition].data();
            }
            common::vtext_name_append(b, selected_4);
            common::vtext_char_append(b, '\t');
            a64_register_name_append(b, i->rd,
                                     i->opcode == A64OpStx
                                         ? i->size == 3
                                         : a64_print_load_is_wide(i));
            common::vtext_string_append(b, ", [");
            a64_register_name_append(b, i->rn, 1);
            common::vtext_string_append(b, ", ");
            a64_register_name_append(b, i->rm, i->ra == 3);
            if (i->ra != 3)
                common::vtext_string_append(b,
                                            i->ra == 6 ? ", sxtw" : ", uxtw");
            else if (i->shift)
                common::vtext_string_append(b, ", lsl");
            if (i->shift) {
                common::vtext_string_append(b, " #");
                common::vtext_signed_append(b, i->size);
            }
            common::vtext_string_append(b, "]\n");
            return;
        }
    case A64OpLdp:
    case A64OpStp: {
        const char *selected_5 = nullptr;
        if (i->opcode == A64OpLdp) {
            selected_5 = "\tldp\t";
        } else {
            selected_5 = "\tstp\t";
        }
        common::vtext_string_append(b, selected_5);
    }
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->ra, 1);
        common::vtext_string_append(b, ", [");
        a64_register_name_append(b, i->rn, 1);
        if (i->condition == 2) {
            common::vtext_string_append(b, "], #");
            common::vtext_signed_append(b, i->immediate);
            common::vtext_char_append(b, '\n');
        } else {
            if (i->immediate) {
                common::vtext_string_append(b, ", #");
                common::vtext_signed_append(b, i->immediate);
            }
            const char *selected_6 = nullptr;
            if (i->condition == 1) {
                selected_6 = "]!\n";
            } else {
                selected_6 = "]\n";
            }
            common::vtext_string_append(b, selected_6);
        }
        return;
    case A64OpAdrp:
        common::vtext_string_append(b, "\tadrp\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        codegen_code_reference_append(c, b, i->reference, i->offset);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpAddlo:
        common::vtext_string_append(b, "\tadd\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, 1);
        common::vtext_string_append(b, ", :lo12:");
        codegen_code_reference_append(c, b, i->reference, i->offset);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpLdlo:
    case A64OpStlo:
        common::vtext_char_append(b, '\t');
        {
            const char *selected_7 = nullptr;
            if (i->opcode == A64OpStlo) {
                selected_7 = a64_store_names[0][i->size].data();
            } else {
                selected_7 = a64_load_names[0][i->size][i->condition].data();
            }
            common::vtext_string_append(b, selected_7);
            common::vtext_char_append(b, '\t');
            a64_register_name_append(b, i->rd,
                                     i->opcode == A64OpStlo
                                         ? i->size == 3
                                         : a64_print_load_is_wide(i));
            common::vtext_string_append(b, ", [");
            a64_register_name_append(b, i->rn, 1);
            common::vtext_string_append(b, ", :lo12:");
            codegen_code_reference_append(c, b, i->reference, i->offset);
            common::vtext_string_append(b, "]\n");
            return;
        }
    case A64OpLdgot:
        if (target_is_windows(c)) { /* a pointer: __imp_NAME, .refptr.NAME */
            uint32_t s =
                codegen_symbol_canonical(c, reference_index(i->reference));
            const char *prefix = ".refptr.";
            if (sym_win64_indirect(c, i->reference) == Win64Imp)
                prefix = "__imp_";
            common::vtext_string_append(b, "\tadrp\t");
            a64_register_name_append(b, i->rd, 1);
            common::vtext_string_append(b, ", ");
            codegen_symbol_name_append(c, b, s, prefix);
            common::vtext_string_append(b, "\n\tldr\t");
            a64_register_name_append(b, i->rd, 1);
            common::vtext_string_append(b, ", [");
            a64_register_name_append(b, i->rd, 1);
            common::vtext_string_append(b, ", :lo12:");
            codegen_symbol_name_append(c, b, s, prefix);
            common::vtext_string_append(b, "]\n");
            return;
        }
        common::vtext_string_append(b, "\tadrp\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", :got:");
        codegen_reference_name_append(c, b, i->reference);
        common::vtext_string_append(b, "\n\tldr\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", [");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", :got_lo12:");
        codegen_reference_name_append(c, b, i->reference);
        common::vtext_string_append(b, "]\n");
        return;
    case A64OpJte:
        common::vtext_string_append(b, "\t.word\t");
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '-');
        a64_print_label(b, fid, i->reference);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpAdr:
        common::vtext_string_append(b, "\tadr\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpB:
        common::vtext_string_append(b, "\tb\t");
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpBc:
        common::vtext_string_append(b, "\tb.");
        common::vtext_name_append(b, a64_condition_names[i->condition].data());
        common::vtext_char_append(b, '\t');
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpCbz:
    case A64OpCbnz: {
        const char *selected_8 = nullptr;
        if (i->opcode == A64OpCbz) {
            selected_8 = "\tcbz\t";
        } else {
            selected_8 = "\tcbnz\t";
        }
        common::vtext_string_append(b, selected_8);
    }
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", ");
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpTbz:
    case A64OpTbnz: {
        const char *selected_9 = nullptr;
        if (i->opcode == A64OpTbz) {
            selected_9 = "\ttbz\t";
        } else {
            selected_9 = "\ttbnz\t";
        }
        common::vtext_string_append(b, selected_9);
    }
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", #");
        common::vtext_unsigned_append(b, i->shift);
        common::vtext_string_append(b, ", ");
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpTail:
        if (!i->condition)
            return;
        /* symbol quoting is identical for bl and b. */
        [[fallthrough]];
    case A64OpBl: {
        const char *selected_10 = nullptr;
        if (i->opcode == A64OpTail) {
            selected_10 = "\tb\t";
        } else {
            selected_10 = "\tbl\t";
        }
        common::vtext_string_append(b, selected_10);
        size_t at = b->n;

        codegen_code_reference_append(c, b, i->reference);
        if (a64_print_text_is_register(b->p + at, b->n - at)) {
            /* "bl b1" is a register operand to the assembler (llvm-mc too): quote it */
            size_t n = b->n - at;

            common::vtext_char_append(b, '"');
            common::vtext_char_append(b, '"');
            memmove(b->p + at + 1, b->p + at, n);
            b->p[at] = '"';
        }
        common::vtext_char_append(b, '\n');
        return;
    }
    case A64OpBlr:
    case A64OpBr: {
        const char *selected_11 = nullptr;
        if (i->opcode == A64OpBlr) {
            selected_11 = "\tblr\t";
        } else {
            selected_11 = "\tbr\t";
        }
        common::vtext_string_append(b, selected_11);
    }
        a64_register_name_append(b, i->rn, 1);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpRet:
        common::vtext_string_append(b, "\tret\n");
        return;
    case A64OpBrk:
        common::vtext_string_append(b, "\tbrk\t#");
        common::vtext_hex_prefixed_append(b,
                                          static_cast<uint64_t>(i->immediate));
        common::vtext_char_append(b, '\n');
        return;
    case A64OpPrfm:
        common::vtext_string_append(b, "\tprfm\tpldl1keep, [");
        a64_register_name_append(b, i->rn, 1);
        common::vtext_string_append(b, "]\n");
        return;
    case A64OpMrs:
        common::vtext_string_append(b, "\tmrs\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        common::vtext_string_append(b, c->strs[i->reference].s);
        common::vtext_char_append(b, '\n');
        return;
    case A64OpNop:
        return;
    case A64OpWord:
        common::vtext_string_append(b, "\t.inst\t");
        common::vtext_hex_prefixed_append(b,
                                          static_cast<uint32_t>(i->immediate));
        common::vtext_char_append(b, '\n');
        return;
    case A64OpTlv: {
        if (i->condition == A64TlsWindows) {
            common::vtext_string_append(b, "\tadrp\tx0, _tls_index\n"
                                           "\tldr\tw0, [x0, :lo12:_tls_index]\n"
                                           "\tldr\tx1, [x18, #88]\n"
                                           "\tldr\tx0, [x1, x0, lsl #3]\n"
                                           "\tadd\tx0, x0, :secrel_hi12:");
            codegen_reference_name_append(c, b, i->reference);
            common::vtext_string_append(b, "\n\tadd\tx0, x0, :secrel_lo12:");
            codegen_reference_name_append(c, b, i->reference);
            common::vtext_char_append(b, '\n');
            return;
        }
        /* ELF: the sequences of obj.c; x0 = the address */
        static constexpr std::array<std::array<const char *, 7>, 4> seq = {
            {{"\tadrp\tx0, :vcc_tlvp:", "\n\tldr\tx0, [x0, :vcc_tlvp_lo12:",
              "]\n\tldr\tx16, [x0]\n\tblr\tx16\n"},
             {"\tmrs\tx1, TPIDR_EL0\n\tadd\tx0, x1, :tprel_hi12:",
              "\n\tadd\tx0, x0, :tprel_lo12_nc:", "\n"},
             {"\tmrs\tx1, TPIDR_EL0\n\tadrp\tx0, :gottprel:",
              "\n\tldr\tx0, [x0, :gottprel_lo12:", "]\n\tadd\tx0, x1, x0\n"},
             {"\tadrp\tx0, :tlsdesc:", "\n\tldr\tx1, [x0, :tlsdesc_lo12:",
              "]\n\tadd\tx0, x0, :tlsdesc_lo12:", "\n\t.tlsdesccall\t",
              "\n\tblr\tx1\n\tmrs\tx1, TPIDR_EL0\n\tadd\tx0, x1, x0\n"}}};
        int selected_12 = 0;
        if (i->condition < 4) {
            selected_12 = static_cast<int>(i->condition);
        } else {
            selected_12 = 0;
        }
        const char *const *q = seq[static_cast<size_t>(selected_12)].data();

        for (int k = 0; q[k + 1]; k++) {
            common::vtext_string_append(b, q[k]);
            codegen_reference_name_append(c, b, i->reference);
        }
        for (int k = 0; q[k]; k++)
            if (!q[k + 1])
                common::vtext_string_append(b, q[k]);
        return;
    }
    default:
        common::vtext_string_append(b, "\t// ?\n");
        return;
    }
}
} // namespace codegen

} // extern "C++"
