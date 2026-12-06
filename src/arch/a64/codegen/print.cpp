/* vcc code generator: printer: records -> assembly text */
#include <array>
#include "../../../codegen/codegen-internal.h"

/* ---------------- printer: records -> assembly text ---------------- */

VPRIV void a64_print_label(common::tbuf *b, uint32_t fid, uint32_t l)
{
    common::vtext_string_append(b, ".LBB");
    common::vtext_hex_digits_append(b, fid);
    common::vtext_char_append(b, '_');
    common::vtext_hex_digits_append(b, l);
}

static void a64_print_move_immediate(common::tbuf *b, int rd, int x, uint64_t v)
{
    int nz = 0, nf = 0, chunks = x ? 4 : 2;
    bool first = true, neg;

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

        int selected;
        if (neg) {
            selected = 0xffff;
        } else {
            selected = 0;
        }
        if (h == selected)
            continue;
        if (first) {
            const char *selected_2;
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

static const char a64_load_names[2][4][3][8] = {
    {{"ldrb", "ldrsb", "ldrsb"},
     {"ldrh", "ldrsh", "ldrsh"},
     {"ldr", "ldrsw", "ldr"},
     {"ldr", "ldr", "ldr"}},
    {{"ldurb", "ldursb", "ldursb"},
     {"ldurh", "ldursh", "ldursh"},
     {"ldur", "ldursw", "ldur"},
     {"ldur", "ldur", "ldur"}},
};
static const char a64_store_names[2][4][8] = {
    {"strb", "strh", "str", "str"}, {"sturb", "sturh", "stur", "stur"}};

static inline int a64_print_load_is_wide(const a64_record *i)
{
    return i->size == 3 ||
           ((i->opcode == A64_OP_LD || i->opcode == A64_OP_LDX ||
             i->opcode == A64_OP_LDLO) &&
            i->condition == 1);
}

static void a64_print_memory(common::tbuf *b, const a64_record *i)
{
    int64_t off = i->immediate;
    int sz = i->size, scaled, base = i->rn;
    int x = i->opcode == A64_OP_ST ? sz == 3 : a64_print_load_is_wide(i),
        v = i->opcode == A64_OP_LDF || i->opcode == A64_OP_STF;

    scaled = off >= 0 && (off & ((1 << sz) - 1)) == 0 && (off >> sz) < 4096;
    if (!scaled && !(off >= -256 && off < 256)) {
        a64_print_move_immediate(b, R_X17, 1, static_cast<uint64_t>(off));
        common::vtext_string_append(b, "\tadd\tx17, ");
        a64_register_name_append(b, base, 1);
        common::vtext_string_append(b, ", x17\n");
        base = R_X17;
        off = 0;
        scaled = 1;
    }
    common::vtext_char_append(b, '\t');
    if (i->opcode == A64_OP_ST || i->opcode == A64_OP_STF)
        common::vtext_name_append(b, a64_store_names[!scaled][sz]);
    else
        common::vtext_name_append(
            b, a64_load_names[!scaled][sz][v ? 0 : i->condition]);
    common::vtext_char_append(b, '\t');
    if (v) {
        char selected;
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

// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
static const char a64_alu_names[][8] = {
    [A64_OP_ADD] = "add",     [A64_OP_SUB] = "sub",
    [A64_OP_ADDS] = "adds",   [A64_OP_SUBS] = "subs",
    [A64_OP_AND] = "and",     [A64_OP_ORR] = "orr",
    [A64_OP_EOR] = "eor",     [A64_OP_ANDS] = "ands",
    [A64_OP_BIC] = "bic",     [A64_OP_ORN] = "orn",
    [A64_OP_ADC] = "adc",     [A64_OP_SBC] = "sbc",
    [A64_OP_ADCS] = "adcs",   [A64_OP_SBCS] = "sbcs",
    [A64_OP_ADDI] = "add",    [A64_OP_SUBI] = "sub",
    [A64_OP_ADDSI] = "adds",  [A64_OP_SUBSI] = "subs",
    [A64_OP_ANDI] = "and",    [A64_OP_ORRI] = "orr",
    [A64_OP_EORI] = "eor",    [A64_OP_ANDSI] = "ands",
    [A64_OP_MADD] = "madd",   [A64_OP_MSUB] = "msub",
    [A64_OP_SDIV] = "sdiv",   [A64_OP_UDIV] = "udiv",
    [A64_OP_SMULH] = "smulh", [A64_OP_UMULH] = "umulh",
    [A64_OP_LSLV] = "lsl",    [A64_OP_LSRV] = "lsr",
    [A64_OP_ASRV] = "asr",    [A64_OP_SBFM] = "sbfm",
    [A64_OP_UBFM] = "ubfm",   [A64_OP_BFM] = "bfm",
    [A64_OP_CSEL] = "csel",   [A64_OP_CSINC] = "csinc",
    [A64_OP_CSINV] = "csinv", [A64_OP_CSNEG] = "csneg",
    [A64_OP_CLZ] = "clz",     [A64_OP_CLS] = "cls",
    [A64_OP_RBIT] = "rbit",   [A64_OP_REV] = "rev",
    [A64_OP_REV16] = "rev16", [A64_OP_REV32] = "rev32",
};

static void a64_print_three_registers(common::tbuf *b, const char *mn,
                                      const a64_record *i)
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

static void a64_print_add_immediate(common::tbuf *b, const a64_record *i)
{
    int op = i->opcode;
    int64_t v = i->immediate;
    bool flags = op == A64_OP_ADDSI || op == A64_OP_SUBSI;
    bool sub = op == A64_OP_SUBI || op == A64_OP_SUBSI;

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
        const char *mn;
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
    a64_print_move_immediate(b, R_X17, i->size, static_cast<uint64_t>(v));
    common::vtext_char_append(b, '\t'),
        common::vtext_string_append(b, sub ? (flags ? "subs" : "sub")
                                           : (flags ? "adds" : "add")),
        common::vtext_char_append(b, '\t');
    a64_register_name_append(b, i->rd, i->size);
    common::vtext_string_append(b, ", ");
    a64_register_name_append(b, i->rn, i->size);
    const char *selected;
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

    for (auto entry : sp)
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

VPRIV void a64_record_print(cc::Context *c, common::tbuf *b,
                            const a64_record *i, uint32_t fid, const char *raw)
{
    switch (i->opcode) {
    case A64_OP_LABEL:
        a64_print_label(b, fid, i->label);
        common::vtext_string_append(b, ":\n");
        return;
    case A64_OP_RAW:
        if (i->condition) /* inline asm between clang's markers (bench/vcc-fpcheck.py) */
            common::vtext_string_append(b, "\t//APP\n");
        common::vtext_append(b, raw + i->offset, i->reference);
        common::vtext_char_append(b, '\n');
        if (i->condition)
            common::vtext_string_append(b, "\t//NO_APP\n");
        return;
    case A64_OP_ADD:
    case A64_OP_SUB:
    case A64_OP_ADDS:
    case A64_OP_SUBS:
    case A64_OP_AND:
    case A64_OP_ORR:
    case A64_OP_EOR:
    case A64_OP_ANDS:
    case A64_OP_BIC:
    case A64_OP_ORN:
    case A64_OP_ADC:
    case A64_OP_SBC:
    case A64_OP_ADCS:
    case A64_OP_SBCS:
        if (i->condition >= 8) { /* extended register */
            static const char xn[8][5] = {"uxtb", "uxth", "uxtw", "uxtx",
                                          "sxtb", "sxth", "sxtw", "sxtx"};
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
                common::vtext_string_append(b, xn[o]);
            if (i->shift)
                common::vtext_string_append(b, " #"),
                    common::vtext_unsigned_append(b, i->shift);
            common::vtext_char_append(b, '\n');
            return;
        }
        a64_print_three_registers(b, a64_alu_names[i->opcode], i);
        if (i->shift) {
            const char *selected;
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
    case A64_OP_ADDI:
    case A64_OP_SUBI:
    case A64_OP_ADDSI:
    case A64_OP_SUBSI:
        a64_print_add_immediate(b, i);
        return;
    case A64_OP_ANDI:
    case A64_OP_ORRI:
    case A64_OP_EORI:
    case A64_OP_ANDSI:
        common::vtext_char_append(b, '\t');
        common::vtext_name_append(b, a64_alu_names[i->opcode]);
        common::vtext_char_append(b, '\t');
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, i->size);
        common::vtext_string_append(b, ", #");
        uint64_t selected_2;
        if (i->size) {
            selected_2 = static_cast<uint64_t>(i->immediate);
        } else {
            selected_2 = static_cast<uint32_t>(i->immediate);
        }
        common::vtext_hex_prefixed_append(b, selected_2);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_MOVI:
        a64_print_move_immediate(b, i->rd, i->size,
                                 static_cast<uint64_t>(i->immediate));
        return;
    case A64_OP_MOV:
        common::vtext_string_append(b, "\tmov\t");
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, i->size);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_MADD:
    case A64_OP_MSUB:
        a64_print_three_registers(b, a64_alu_names[i->opcode], i);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->ra, i->size);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_SDIV:
    case A64_OP_UDIV:
    case A64_OP_SMULH:
    case A64_OP_UMULH:
    case A64_OP_LSLV:
    case A64_OP_LSRV:
    case A64_OP_ASRV:
        a64_print_three_registers(b, a64_alu_names[i->opcode], i);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_SBFM:
    case A64_OP_UBFM:
    case A64_OP_BFM:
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
    case A64_OP_CSEL:
    case A64_OP_CSINC:
    case A64_OP_CSINV:
    case A64_OP_CSNEG:
        a64_print_three_registers(b, a64_alu_names[i->opcode], i);
        common::vtext_string_append(b, ", ");
        common::vtext_name_append(b, a64_condition_names[i->condition]);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_CLZ:
    case A64_OP_CLS:
    case A64_OP_RBIT:
    case A64_OP_REV:
    case A64_OP_REV16:
    case A64_OP_REV32:
        common::vtext_char_append(b, '\t');
        common::vtext_name_append(b, a64_alu_names[i->opcode]);
        common::vtext_char_append(b, '\t');
        a64_register_name_append(b, i->rd, i->size);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, i->size);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_LD:
    case A64_OP_ST:
    case A64_OP_LDF:
    case A64_OP_STF:
        a64_print_memory(b, i);
        return;
    case A64_OP_SMADDL:
    case A64_OP_UMADDL: {
        const char *selected_3;
        if (i->opcode == A64_OP_SMADDL) {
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
    case A64_OP_LDX:
    case A64_OP_STX:
        common::vtext_char_append(b, '\t');
        const char *selected_4;
        if (i->opcode == A64_OP_STX) {
            selected_4 = a64_store_names[0][i->size];
        } else {
            selected_4 = a64_load_names[0][i->size][i->condition];
        }
        common::vtext_name_append(b, selected_4);
        common::vtext_char_append(b, '\t');
        a64_register_name_append(
            b, i->rd,
            i->opcode == A64_OP_STX ? i->size == 3 : a64_print_load_is_wide(i));
        common::vtext_string_append(b, ", [");
        a64_register_name_append(b, i->rn, 1);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rm, i->ra == 3);
        if (i->ra != 3)
            common::vtext_string_append(b, i->ra == 6 ? ", sxtw" : ", uxtw");
        else if (i->shift)
            common::vtext_string_append(b, ", lsl");
        if (i->shift) {
            common::vtext_string_append(b, " #");
            common::vtext_signed_append(b, i->size);
        }
        common::vtext_string_append(b, "]\n");
        return;
    case A64_OP_LDP:
    case A64_OP_STP: {
        const char *selected_5;
        if (i->opcode == A64_OP_LDP) {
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
            const char *selected_6;
            if (i->condition == 1) {
                selected_6 = "]!\n";
            } else {
                selected_6 = "]\n";
            }
            common::vtext_string_append(b, selected_6);
        }
        return;
    case A64_OP_ADRP:
        common::vtext_string_append(b, "\tadrp\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        codegen_reference_offset_append(c, b, i->reference, i->offset);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_ADDLO:
        common::vtext_string_append(b, "\tadd\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        a64_register_name_append(b, i->rn, 1);
        common::vtext_string_append(b, ", :lo12:");
        codegen_reference_offset_append(c, b, i->reference, i->offset);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_LDLO:
    case A64_OP_STLO:
        common::vtext_char_append(b, '\t');
        const char *selected_7;
        if (i->opcode == A64_OP_STLO) {
            selected_7 = a64_store_names[0][i->size];
        } else {
            selected_7 = a64_load_names[0][i->size][i->condition];
        }
        common::vtext_string_append(b, selected_7);
        common::vtext_char_append(b, '\t');
        a64_register_name_append(b, i->rd,
                                 i->opcode == A64_OP_STLO
                                     ? i->size == 3
                                     : a64_print_load_is_wide(i));
        common::vtext_string_append(b, ", [");
        a64_register_name_append(b, i->rn, 1);
        common::vtext_string_append(b, ", :lo12:");
        codegen_reference_offset_append(c, b, i->reference, i->offset);
        common::vtext_string_append(b, "]\n");
        return;
    case A64_OP_LDGOT:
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
    case A64_OP_JTE:
        common::vtext_string_append(b, "\t.word\t");
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '-');
        a64_print_label(b, fid, i->reference);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_ADR:
        common::vtext_string_append(b, "\tadr\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_B:
        common::vtext_string_append(b, "\tb\t");
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_BC:
        common::vtext_string_append(b, "\tb.");
        common::vtext_name_append(b, a64_condition_names[i->condition]);
        common::vtext_char_append(b, '\t');
        a64_print_label(b, fid, i->label);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_CBZ:
    case A64_OP_CBNZ: {
        const char *selected_8;
        if (i->opcode == A64_OP_CBZ) {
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
    case A64_OP_TBZ:
    case A64_OP_TBNZ: {
        const char *selected_9;
        if (i->opcode == A64_OP_TBZ) {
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
    case A64_OP_TAIL:
        if (!i->condition)
            return;
        /* symbol quoting is identical for bl and b. */
        __attribute__((fallthrough));
    case A64_OP_BL: {
        const char *selected_10;
        if (i->opcode == A64_OP_TAIL) {
            selected_10 = "\tb\t";
        } else {
            selected_10 = "\tbl\t";
        }
        common::vtext_string_append(b, selected_10);
        size_t at = b->n;

        codegen_reference_name_append(c, b, i->reference);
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
    case A64_OP_BLR:
    case A64_OP_BR: {
        const char *selected_11;
        if (i->opcode == A64_OP_BLR) {
            selected_11 = "\tblr\t";
        } else {
            selected_11 = "\tbr\t";
        }
        common::vtext_string_append(b, selected_11);
    }
        a64_register_name_append(b, i->rn, 1);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_RET:
        common::vtext_string_append(b, "\tret\n");
        return;
    case A64_OP_BRK:
        common::vtext_string_append(b, "\tbrk\t#");
        common::vtext_hex_prefixed_append(b,
                                          static_cast<uint64_t>(i->immediate));
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_PRFM:
        common::vtext_string_append(b, "\tprfm\tpldl1keep, [");
        a64_register_name_append(b, i->rn, 1);
        common::vtext_string_append(b, "]\n");
        return;
    case A64_OP_MRS:
        common::vtext_string_append(b, "\tmrs\t");
        a64_register_name_append(b, i->rd, 1);
        common::vtext_string_append(b, ", ");
        common::vtext_string_append(b, c->strs[i->reference].s);
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_NOP:
        return;
    case A64_OP_WORD:
        common::vtext_string_append(b, "\t.inst\t");
        common::vtext_hex_prefixed_append(b,
                                          static_cast<uint32_t>(i->immediate));
        common::vtext_char_append(b, '\n');
        return;
    case A64_OP_TLV: {
        /* ELF: the sequences of obj.c; x0 = the address */
        static const char *const seq[4][7] = {
            {"\tadrp\tx0, :vcc_tlvp:", "\n\tldr\tx0, [x0, :vcc_tlvp_lo12:",
             "]\n\tldr\tx16, [x0]\n\tblr\tx16\n"},
            {"\tmrs\tx1, TPIDR_EL0\n\tadd\tx0, x1, :tprel_hi12:",
             "\n\tadd\tx0, x0, :tprel_lo12_nc:", "\n"},
            {"\tmrs\tx1, TPIDR_EL0\n\tadrp\tx0, :gottprel:",
             "\n\tldr\tx0, [x0, :gottprel_lo12:", "]\n\tadd\tx0, x1, x0\n"},
            {"\tadrp\tx0, :tlsdesc:", "\n\tldr\tx1, [x0, :tlsdesc_lo12:",
             "]\n\tadd\tx0, x0, :tlsdesc_lo12:", "\n\t.tlsdesccall\t",
             "\n\tblr\tx1\n\tmrs\tx1, TPIDR_EL0\n\tadd\tx0, x1, x0\n"},
        };
        int selected_12;
        if (i->condition < 4) {
            selected_12 = static_cast<int>(i->condition);
        } else {
            selected_12 = 0;
        }
        const char *const *q = seq[selected_12];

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
