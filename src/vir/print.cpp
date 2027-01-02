/*
 * print.c: VIR's text form, printing (SPEC-vir.md 11).
 *
 * The text is the reference everyone reads and the tests compare (src/test/vir): constants inline
 * with a `:type` suffix exactly where the position does not fix the type (11.5), values and blocks
 * named v0.. and b0.. in order of appearance (11.6), instruction flags in the order of 11.3.
 * Printing and parsing are inverses: printing the parse of a text gives the text back
 * (`virtest` and `vtest vir` check the round trip), so a change here is a change of the
 * format and goes with parse.c and the spec.  Printing reads the opcode table (opcode-table.c) and never
 * changes the function.
 */
#include <algorithm>
#include <array>
#include <ctype.h>
#include "common/attributes.h"
#include "vir-internal.h"
#include "common/span.h"

namespace vir
{

/* print_function_unit's renaming: the function's symbol references (not unit indices) as unit symbols */
struct PrintSymbols {
    common::vector<uint32_t>
        references; /* collecting: every reference seen; then sorted, unique: unit symbol i is references[i] */
    common::vector<uint32_t> asms; /* the same for asm template ids */
    bool collecting{};
    vir::Unit *unit{}; /* the signatures, interned while collecting */
};

struct PrintState {
    common::Buffer *buffer{};
    const vir::Unit *unit{};
    const vir::Function *function{};
    const uint32_t
        *names{}; /* value index -> N of vN (vir::BLOCK_NONE: none) */
    vir::PrintSymbols *symbols =
        nullptr; /* print_function_unit: references renamed to unit symbols */
};

static std::array<const char *const, vir::target_count> target_names = {
    "none",          "x86_64-linux", "arm64-linux", "arm64-darwin",
    "arm64-windows", "wasm32",       "wasm64"};

const char *target_name(vir::Target t)
{
    if (std::to_underlying(t) < vir::target_count) {
        return vir::target_names[std::to_underlying(t)];
    }
    return "none";
}

static void print_append(vir::PrintState *p, const char *s)
{
    common::buffer_string_append(p->buffer, s);
}

VFORMAT(2, 3)
static void print_append_format(vir::PrintState *p, const char *fmt, ...)
{
    std::array<char, 512> t;
    va_list ap;
    int n = 0;

    va_start(ap, fmt);
    n = vsnprintf(t.data(), sizeof(t), fmt, ap);
    va_end(ap);
    unsigned long selected = 0;
    if (n < static_cast<int>(sizeof(t))) {
        selected = static_cast<size_t>(n);
    } else {
        selected = sizeof(t) - 1;
    }
    common::buffer_append(p->buffer, t.data(), selected);
}

/* ---------------- numbers and strings ---------------- */

static void print_hexfloat_format(char *o, uint64_t bits, int ebits, int mbits)
{
    uint64_t mant = bits & ((static_cast<uint64_t>(1) << mbits) - 1);
    int e = static_cast<int>((bits >> mbits) &
                             ((static_cast<uint64_t>(1) << ebits) - 1)),
        sign = static_cast<int>(bits >> (mbits + ebits)) & 1;
    int bias = (1 << (ebits - 1)) - 1;

    if (e == 0 && mant == 0) {
        const char *selected = nullptr;
        if (sign) {
            selected = "-";
        } else {
            selected = "";
        }
        sprintf(o, "%s0x0p+0", selected);
    } else if (e == 0 || e == (1 << ebits) - 1) {
        sprintf(o, "bits:0x%llx", static_cast<unsigned long long>(bits));
    } else {
        int nd = (mbits + 3) / 4;
        std::array<char, 20> digs;

        mant <<= nd * 4 - mbits;
        for (int i = nd - 1; i >= 0; i--, mant >>= 4)
            digs[static_cast<size_t>(i)] = "0123456789abcdef"[mant & 15];
        digs[static_cast<size_t>(nd)] = 0;
        while (nd && digs[static_cast<size_t>(nd - 1)] == '0')
            digs[static_cast<size_t>(--nd)] = 0;
        const char *selected_2 = nullptr;
        if (sign) {
            selected_2 = "-";
        } else {
            selected_2 = "";
        }
        const char *selected_3 = nullptr;
        if (nd) {
            selected_3 = ".";
        } else {
            selected_3 = "";
        }
        sprintf(o,
                "%s0x1%s%s"
                "p%+d",
                selected_2, selected_3, digs.data(), e - bias);
    }
}

static void print_string_append(vir::PrintState *p, const char *s)
{
    common::buffer_append(p->buffer, "\"", 1);
    for (const auto *c = reinterpret_cast<const unsigned char *>(s); *c; c++) {
        if (*c == '"' || *c == '\\')
            vir::print_append_format(p, "\\%c", *c);
        else if (*c == '\n')
            vir::print_append(p, "\\n");
        else if (*c == '\t')
            vir::print_append(p, "\\t");
        else if (*c >= 32 && *c < 127)
            common::buffer_append(p->buffer, c, 1);
        else
            vir::print_append_format(p, "\\%03o", *c);
    }
    common::buffer_append(p->buffer, "\"", 1);
}

static void print_bytes_append(vir::PrintState *p, const char *s, uint64_t n)
{
    common::buffer_append(p->buffer, "\"", 1);
    for (auto entry : common::vspan(s, n)) {
        auto c = static_cast<unsigned char>(entry);

        if (c == '"' || c == '\\')
            vir::print_append_format(p, "\\%c", c);
        else if (c == '\n')
            vir::print_append(p, "\\n");
        else if (c == '\t')
            vir::print_append(p, "\\t");
        else if (c >= 32 && c < 127)
            common::buffer_append(p->buffer, &c, 1);
        else
            vir::print_append_format(p, "\\%03o", c);
    }
    common::buffer_append(p->buffer, "\"", 1);
}

/* ---------------- signatures and groups ---------------- */

void print_group(common::Buffer *b, uint32_t w0, uint32_t w1)
{
    switch (vir::group_kind(w0)) {
    case vir::VirGroupNone:
        common::buffer_string_append(b, "none");
        break;
    case vir::VirGroupSret:
        common::buffer_string_append(b, "sret");
        if (vir::group_flags(w0) & vir::GROUP_SCALABLE)
            common::buffer_format_append(b, ":scalable %u",
                                         vir::group_size(w1));
        break;
    case vir::VirGroupMem:
        common::buffer_format_append(b, "mem %u align %u", vir::group_size(w1),
                                     1u << vir::group_align_log2(w1));
        if (vir::group_flags(w0) & vir::GROUP_SCALABLE)
            common::buffer_string_append(b, " scalable");
        break;
    default:
        if (vir::group_piece_count(w0) == 0) /* an empty record (x86-64) */
            common::buffer_string_append(b, "empty");
        if (vir::group_flags(w0) & vir::GROUP_SECOND_WORD)
            common::buffer_string_append(b, "pad:");
        if (vir::group_flags(w0) & vir::GROUP_SIMD)
            common::buffer_string_append(b, "simd:");
        for (uint32_t i = 0; i < vir::group_piece_count(w0); i++) {
            uint32_t c = vir::group_class(w0, i);

            const char *selected = nullptr;
            if (i) {
                selected = ":";
            } else {
                selected = "";
            }
            const char *selected_2 = nullptr;
            if (c == vir::VirClassInt) {
                selected_2 = "int";
            } else if (c == vir::VirClassF32) {
                selected_2 = "f32";
            } else if (c == vir::VirClassV128) {
                selected_2 = "v128";
            } else if (c == vir::VirClassV256) {
                selected_2 = "v256";
            } else if (c == vir::VirClassV512) {
                selected_2 = "v512";
            } else if (c == vir::VirClassF64) {
                selected_2 = "f64";
            } else if (c == vir::VirClassExternref) {
                selected_2 = "externref";
            } else {
                selected_2 = "?";
            }
            common::buffer_format_append(b, "%s%s", selected, selected_2);
        }
        /* (what is above a value of at most 4 bytes in its register is not specified) */
        if (vir::group_piece_count(w0) == 1 &&
            vir::group_class(w0, 0) == vir::VirClassInt &&
            vir::group_size(w1) && vir::group_size(w1) <= 4)
            common::buffer_format_append(b, " %u", vir::group_size(w1));
        break;
    }
}

void print_signature(common::Buffer *b, const uint32_t *w)
{
    uint32_t ng = vir::signature_group_count(w[0]);

    common::buffer_string_append(b, "(");
    for (uint32_t i = 0; i < ng; i++) {
        if (i)
            common::buffer_string_append(b, ", ");
        vir::print_group(b, w[3 + 2 * i], w[4 + 2 * i]);
    }
    if (vir::signature_is_variadic(w[0]))
        common::buffer_string_append(b, ng ? ", ..." : "...");
    common::buffer_string_append(b, ") -> ");
    vir::print_group(b, w[1], w[2]);
}

static uint32_t print_signature_words(const uint32_t *w)
{
    return 3 + 2 * vir::signature_group_count(w[0]);
}

/* the unit's index of the signature at extra offset off, or ~0 */
static uint32_t print_signature_index(const vir::PrintState *p, uint32_t off)
{
    const vir::Function *f = p->function;
    const vir::Unit *u = p->unit;

    if (p->symbols && p->symbols->collecting && off != 0 &&
        off < f->extra_count &&
        static_cast<uint64_t>(off) +
                vir::print_signature_words(&f->extra[off]) <=
            f->extra_count)
        return vir::unit_signature_words_intern(
            p->symbols->unit, &f->extra[off],
            vir::print_signature_words(&f->extra[off]));
    if (!u || off == 0 || off >= f->extra_count ||
        static_cast<uint64_t>(off) +
                vir::print_signature_words(&f->extra[off]) >
            f->extra_count)
        return vir::BLOCK_NONE;
    for (uint32_t i = 0; i < u->signatures.size(); i++)
        if (u->signatures[i].count ==
                vir::print_signature_words(&f->extra[off]) &&
            !memcmp(&u->signature_words[u->signatures[i].offset],
                    &f->extra[off],
                    static_cast<size_t>(u->signatures[i].count) * 4))
            return i;
    return vir::BLOCK_NONE;
}

/* ---------------- operands ---------------- */

/* print_function_unit: v recorded while collecting, else its position in the sorted list */
static uint32_t print_rename(common::vector<uint32_t> *list, bool collecting,
                             uint32_t v)
{
    if (collecting) {
        list->push_back(v);
        return v;
    }
    return static_cast<uint32_t>(
        std::lower_bound(list->begin(), list->end(), v) - list->begin());
}

static void print_symbol_append(vir::PrintState *p, uint32_t s, int64_t add)
{
    vir::PrintSymbols *y = p->symbols;

    if (y)
        s = vir::print_rename(&y->references, y->collecting, s);
    if (p->unit && s < p->unit->symbols.size())
        vir::print_append_format(p, "@%s", p->unit->symbols[s].name);
    else
        vir::print_append_format(p, "@s%u", s);
    if (add)
        vir::print_append_format(p, "%+lld", static_cast<long long>(add));
}

static void print_constant_append(vir::PrintState *p, const vir::Insn *c)
{
    uint64_t v = static_cast<uint64_t>(c->b) | static_cast<uint64_t>(c->c)
                                                   << 32;
    std::array<char, 48> t;

    switch (c->op) {
    case vir::Op::Iconst:
        if (c->type == vir::Type::I32)
            vir::print_append_format(p, "%d", static_cast<int32_t>(c->b));
        else if (c->type == vir::Type::Ptr)
            vir::print_append_format(p, "0x%llx",
                                     static_cast<unsigned long long>(v));
        else
            vir::print_append_format(p, "%lld", static_cast<long long>(v));
        break;
    case vir::Op::Fconst:
        if (c->type == vir::Type::F32)
            vir::print_hexfloat_format(t.data(), c->b, 8, 23);
        else
            vir::print_hexfloat_format(t.data(), v, 11, 52);
        vir::print_append(p, t.data());
        break;
    case vir::Op::Symaddr:
        vir::print_symbol_append(p, c->a, static_cast<int64_t>(v));
        break;
    case vir::Op::Slotaddr:
        vir::print_append_format(p, "$%u", c->a);
        if (v)
            vir::print_append_format(p, "%+lld", static_cast<long long>(v));
        break;
    case vir::Op::Labeladdr:
        vir::print_append_format(p, "&b%u", c->a);
        break;
    default:
        break;
    }
}

/* an operand: a value name or an inline constant; typed: the suffix is required */
static void print_value_append(vir::PrintState *p, uint32_t v, bool typed)
{
    const vir::Function *f = p->function;

    if (v >= f->insn_count) {
        vir::print_append_format(p, "v?%u", v);
    } else if (vir::opcode_is_constant(f->insns[v].op)) {
        vir::print_constant_append(p, &f->insns[v]);
        if (typed)
            vir::print_append_format(
                p, ":%s", vir::type_name_or_unknown(f->insns[v].type));
    } else if (p->names[v] == vir::BLOCK_NONE) {
        vir::print_append_format(p, "v?%u", v);
    } else {
        vir::print_append_format(p, "v%u", p->names[v]);
    }
}

static bool print_value_is_constant(const vir::PrintState *p, uint32_t v)
{
    return v < p->function->insn_count &&
           vir::opcode_is_constant(p->function->insns[v].op);
}

/* operand k (0 a, 1 b, 2 c) of in: does the text need the type suffix? */
static bool print_type_is_needed(const vir::PrintState *p, const vir::Insn *in,
                                 uint32_t k)
{
    uint32_t other = 0;
    if (k == 0) {
        other = in->b;
    } else {
        other = in->a;
    }

    vir::Type fixed = vir::operand_type_fixed(in->op, in->type, k);

    /* a shift count may differ from the default */
    if (k == 1 &&
        (in->op == vir::Op::Shl || in->op == vir::Op::Lshr ||
         in->op == vir::Op::Ashr) &&
        vir::print_value_is_constant(p, in->b))
        return p->function->insns[in->b].type != fixed;
    if (fixed != vir::Type::Void)
        return false;
    if ((in->op == vir::Op::Icmp || in->op == vir::Op::Fcmp) &&
        !vir::print_value_is_constant(p, other))
        return false;
    return true;
}

static void print_operand_append(vir::PrintState *p, const vir::Insn *in,
                                 uint32_t k)
{
    uint32_t v = 0;
    if (k == 0) {
        v = in->a;
    } else if (k == 1) {
        v = in->b;
    } else {
        v = in->c;
    }

    vir::print_value_append(p, v,
                            vir::print_value_is_constant(p, v) &&
                                vir::print_type_is_needed(p, in, k));
}

/* ---------------- instructions ---------------- */

static void print_flags_append(vir::PrintState *p, const vir::Insn *in)
{
    uint32_t fl = in->flags;
    vir::Op op = in->op;

    switch (op) {
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::Shl:
    case vir::Op::Neg:
        if (fl & vir::VirInsnFlagNsw)
            vir::print_append(p, " nsw");
        if (fl & vir::VirInsnFlagNuw)
            vir::print_append(p, " nuw");
        break;
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        if (fl & vir::VirInsnFlagExact)
            vir::print_append(p, " exact");
        break;
    case vir::Op::Param:
    case vir::Op::Ret:
        if (fl & vir::VirInsnFlagNarrowByte)
            vir::print_append(p, " byte");
        if (fl & vir::VirInsnFlagNarrowHalf)
            vir::print_append(p, " half");
        if (fl & vir::VirInsnFlagMs)
            vir::print_append(p, " signed");
        if (op == vir::Op::Param && (fl & vir::VirInsnFlagNonnull))
            vir::print_append(p, " nonnull");
        if (op == vir::Op::Param && vir::insn_align_log2(fl))
            vir::print_append_format(p, " align %u",
                                     1u << vir::insn_align_log2(fl));
        break;
    case vir::Op::I2p:
        if (fl & vir::VirInsnFlagExposed)
            vir::print_append(p, " exposed");
        break;
    case vir::Op::Clz:
    case vir::Op::Ctz:
        if (fl & vir::VirInsnFlagNz)
            vir::print_append(p, " nz");
        break;
    case vir::Op::Fma:
        if (fl & vir::VirInsnFlagNegp)
            vir::print_append(p, " negp");
        if (fl & vir::VirInsnFlagNegc)
            vir::print_append(p, " negc");
        if (fl & vir::VirInsnFlagContracted)
            vir::print_append(p, " contracted");
        break;
    case vir::Op::Fmin:
    case vir::Op::Fmax:
        if (fl & vir::VirInsnFlagNumber)
            vir::print_append(p, " number");
        break;
    case vir::Op::Load:
    case vir::Op::Store:
    case vir::Op::Aload:
    case vir::Op::Astore:
    case vir::Op::Axchg:
    case vir::Op::Axadd:
    case vir::Op::Acas:
        if ((op == vir::Op::Aload || op == vir::Op::Astore) &&
            (fl & vir::VirInsnFlagRelaxed))
            vir::print_append(p, " relaxed");
        if (op == vir::Op::Astore && (fl & vir::VirInsnFlagRelease))
            vir::print_append(p, " release");
        if (fl & vir::VirInsnFlagVol)
            vir::print_append(p, " volatile");
        if (vir::insn_align_log2(fl))
            vir::print_append_format(p, " align %u",
                                     1u << vir::insn_align_log2(fl));
        if (op == vir::Op::Load && in->b)
            vir::print_append_format(p, " tag %u", in->b);
        if (op == vir::Op::Load && vir::load_facts(in->c).zeros)
            vir::print_append_format(p, " zeros %u",
                                     vir::load_facts(in->c).zeros);
        if (op == vir::Op::Load && vir::load_facts(in->c).bits)
            vir::print_append_format(p, " bits %u",
                                     vir::load_facts(in->c).bits);
        if (op == vir::Op::Store && in->c)
            vir::print_append_format(p, " tag %u", in->c);
        break;
    case vir::Op::Wasmeffect:
        vir::print_append_format(p, " row %u", fl);
        break;
    case vir::Op::Fround:
        if (fl < vir::rounding_mode_names.size())
            vir::print_append_format(p, " %s", vir::rounding_mode_names[fl]);
        break;
    case vir::Op::Neon:
        if (fl & vir::VirInsnFlagInto)
            vir::print_append(p, " into");
        break;
    case vir::Op::Neoninto:
        vir::print_append_format(p, " form %u", fl);
        break;
    case vir::Op::Memcpy:
    case vir::Op::Memset:
        if (vir::insn_align_log2(fl))
            vir::print_append_format(p, " align %u",
                                     1u << vir::insn_align_log2(fl));
        if (op == vir::Op::Memcpy &&
            vir::insn_source_align_log2(fl) != vir::insn_align_log2(fl))
            vir::print_append_format(p, " align %u",
                                     1u << vir::insn_source_align_log2(fl));
        if (op == vir::Op::Memcpy && (fl & vir::VirInsnFlagCopyVolatile))
            vir::print_append(p, " volatile");
        break;
    case vir::Op::Call:
    case vir::Op::Invoke:
        if (fl & vir::VirInsnFlagCallNoreturn)
            vir::print_append(p, " noreturn");
        if (fl & vir::VirInsnFlagCallPure)
            vir::print_append(p, " pure");
        if (fl & vir::VirInsnFlagCallConst)
            vir::print_append(p, " const");
        if (op == vir::Op::Call && (fl & vir::VirInsnFlagCallMusttail))
            vir::print_append(p, " musttail");
        if (fl & vir::VirInsnFlagCallAllocation)
            vir::print_append(p, " allocation");
        break;
    case vir::Op::Barrier:
        if (fl < sizeof vir::barrier_kind_names /
                     sizeof *vir::barrier_kind_names &&
            *vir::barrier_kind_names[fl]) {
            vir::print_append(p, " ");
            vir::print_append(p, vir::barrier_kind_names[fl]);
        }
        break;
    case vir::Op::Br:
        if (fl & vir::VirInsnFlagFinite)
            vir::print_append(p, " finite");
        break;
    case vir::Op::Trap:
        if (fl & vir::VirInsnFlagUnreachable)
            vir::print_append(p, " unreachable");
        break;
    case vir::Op::Brif:
        if (fl & vir::VirInsnFlagLikely)
            vir::print_append(p, " likely");
        if (fl & vir::VirInsnFlagUnlikely)
            vir::print_append(p, " unlikely");
        break;
    default:
        break;
    }
}

static const char *print_condition_name(vir::Op op, uint32_t cc, char *t)
{
    if ((op == vir::Op::Icmp || op == vir::Op::Vicmp) && cc < 10)
        return vir::integer_condition_names[cc];
    if ((op == vir::Op::Fcmp || op == vir::Op::Vfcmp) && cc < 8)
        return vir::float_condition_names[cc];
    sprintf(t, "cc%u", cc);
    return t;
}

static void print_group_append(vir::PrintState *p, uint32_t off)
{
    const vir::Function *f = p->function;

    if (off && static_cast<uint64_t>(off) + 2 <= f->extra_count)
        vir::print_group(p->buffer, f->extra[off], f->extra[off + 1]);
    else
        vir::print_append(p, "?");
}

static void print_list_values_append(vir::PrintState *p, uint32_t base,
                                     uint32_t n, const uint32_t *tys)
{
    const vir::Function *f = p->function;

    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = 0;
        if (static_cast<uint64_t>(base) + i < f->extra_count) {
            v = f->extra[base + i];
        } else {
            v = 0;
        }

        if (i)
            vir::print_append(p, ", ");
        vir::print_value_append(
            p, v, vir::print_value_is_constant(p, v) && !(tys && tys[i]));
    }
}

static void print_insn_append(vir::PrintState *p, const vir::Insn *in,
                              uint32_t idx)
{
    const vir::OpcodeInfo *oi = &vir::opcode_info(in->op);
    const vir::Function *f = p->function;
    std::array<char, 16> t;
    uint32_t ne = f->extra_count, nop = 0;

    vir::print_append(p, "  ");
    if (!oi->name) {
        vir::print_append_format(p, "op%u", static_cast<unsigned>(in->op));
        return;
    }
    if (in->type != vir::Type::Void && p->names[idx] != vir::BLOCK_NONE)
        vir::print_append_format(p, "v%u:%s = ", p->names[idx],
                                 vir::type_name_or_unknown(in->type));
    switch (oi->form) {
    case vir::VirFormCc:
        vir::print_append_format(
            p, "%s.%s ", oi->name,
            vir::print_condition_name(in->op, in->flags & 15, t.data()));
        vir::print_operand_append(p, in, 0);
        vir::print_append(p, ", ");
        vir::print_operand_append(p, in, 1);
        if (in->op == vir::Op::Fcmp && in->flags & vir::VirInsnFlagSignals)
            vir::print_append(p, " signals");
        return;
    case vir::VirFormExt: {
        int selected = 0;
        if (in->flags & vir::VirInsnFlagMs) {
            selected = 's';
        } else {
            selected = 'u';
        }
        vir::print_append_format(
            p, "ext.%u%c ", 1u << vir::insn_width_log2(in->flags), selected);
    }
        vir::print_operand_append(p, in, 0);
        return;
    case vir::VirFormLoad:
        vir::print_append_format(p, "load.%u",
                                 1u << vir::insn_width_log2(in->flags));
        if (in->type == vir::Type::I32 || in->type == vir::Type::I64 ||
            (in->flags & vir::VirInsnFlagMs))
            vir::print_append_format(
                p, "%c", in->flags & vir::VirInsnFlagMs ? 's' : 'u');
        vir::print_append(p, " ");
        vir::print_operand_append(p, in, 0);
        vir::print_flags_append(p, in);
        return;
    case vir::VirFormStore:
        vir::print_append_format(p, "store.%u ",
                                 1u << vir::insn_width_log2(in->flags));
        vir::print_operand_append(p, in, 0);
        vir::print_append(p, ", ");
        vir::print_operand_append(p, in, 1);
        vir::print_flags_append(p, in);
        return;
    case vir::VirFormAtom:
        vir::print_append_format(p, "%s.%u ", oi->name,
                                 1u << vir::insn_width_log2(in->flags));
        for (uint32_t k = 0;
             k < 3 && oi->operand_kinds[k] != vir::VirOperandKindNone; k++) {
            if (k)
                vir::print_append(p, ", ");
            vir::print_operand_append(p, in, k);
        }
        vir::print_flags_append(p, in);
        return;
    case vir::VirFormMemcpy:
        vir::print_append_format(p, "%s ", oi->name);
        vir::print_operand_append(p, in, 0);
        vir::print_append(p, ", ");
        vir::print_operand_append(p, in, 1);
        vir::print_append(p, ", ");
        vir::print_operand_append(p, in, 2);
        vir::print_flags_append(p, in);
        return;
    case vir::VirFormParam:
        if (in->a == vir::GROUP_RESULT)
            vir::print_append_format(p, "param 0xffff.%u", in->b);
        else
            vir::print_append_format(p, "param %u.%u", in->a, in->b);
        vir::print_flags_append(p, in);
        if (in->c)
            vir::print_append_format(p, " readable %u", in->c);
        return;
    case vir::VirFormVshuffle:
        vir::print_append(p, "vshuffle ");
        vir::print_operand_append(p, in, 0);
        vir::print_append(p, ", ");
        vir::print_operand_append(p, in, 1);
        for (uint32_t k = 0;
             k < 16 && uint64_t{in->c} + 4 <= p->function->extra_count; k++)
            vir::print_append_format(
                p, ", %u",
                p->function->extra[in->c + k / 4] >> (k % 4 * 8) & 0xff);
        return;
    case vir::VirFormVconst: {
        const uint32_t n = vir::type_size(in->type) / 4;
        vir::print_append(p, "vconst");
        for (uint32_t k = 0;
             k < n && uint64_t{in->a} + n <= p->function->extra_count; k++) {
            if (k)
                vir::print_append(p, ",");
            vir::print_append_format(p, " 0x%x", p->function->extra[in->a + k]);
        }
        return;
    }
    case vir::VirFormData: {
        vir::print_append(p, "data");
        const uint32_t n =
            in->a < p->function->extra_count ? p->function->extra[in->a] : 0;
        for (uint32_t k = 0;
             k < n && uint64_t{in->a} + n < p->function->extra_count; k++) {
            if (k)
                vir::print_append(p, ",");
            vir::print_append_format(p, " 0x%x",
                                     p->function->extra[in->a + 1 + k]);
        }
        return;
    }
    case vir::VirFormTls:
        vir::print_append_format(p, "tlsaddr ");
        vir::print_symbol_append(p, in->a, 0);
        vir::print_append_format(p, ", %u", in->b);
        return;
    case vir::VirFormVaarg:
        vir::print_append(p, "va_arg ");
        vir::print_operand_append(p, in, 0);
        vir::print_append(p, ", ");
        vir::print_group_append(p, in->b);
        return;
    case vir::VirFormCall:
    case vir::VirFormInvoke: {
        uint32_t si = vir::print_signature_index(p, in->b),
                 n = in->c < ne ? f->extra[in->c] : 0;
        bool invoke = oi->form == vir::VirFormInvoke;

        const char *selected_2 = nullptr;
        if (invoke) {
            selected_2 = "invoke ";
        } else {
            selected_2 = "call ";
        }
        vir::print_append(p, selected_2);
        vir::print_operand_append(p, in, 0);
        if (si != vir::BLOCK_NONE)
            vir::print_append_format(p, " %%s%u (", si);
        else
            vir::print_append(p, " %?? (");
        if (static_cast<uint64_t>(in->c) + 1 + n > ne)
            n = 0;
        vir::print_list_values_append(p, in->c + 1, n, nullptr);
        vir::print_append(p, ")");
        if (invoke) {
            if (static_cast<uint64_t>(in->c) + 3 + n <= ne)
                vir::print_append_format(p, " -> b%u unwind b%u",
                                         f->extra[in->c + 1 + n],
                                         f->extra[in->c + 2 + n]);
            else
                vir::print_append(p, " -> b? unwind b?");
        }
        vir::print_flags_append(p, in);
        return;
    }
    case vir::VirFormLandingpad: {
        /* extra[a]: flags (bit 0 cleanup), the clause count, then per clause its type's symbol + 1 (0: catch-all) */
        uint32_t n = 0;

        vir::print_append(p, "landingpad");
        if (static_cast<uint64_t>(in->a) + 2 <= ne) {
            n = f->extra[in->a + 1];
            if (f->extra[in->a] & 1)
                vir::print_append(p, " cleanup");
            if (static_cast<uint64_t>(in->a) + 2 + n > ne)
                n = 0;
        }
        for (uint32_t i = 0; i < n; i++) {
            uint32_t t2 = f->extra[in->a + 2 + i];

            if (t2 & vir::LANDINGPAD_FILTER) {
                uint32_t m = t2 & ~vir::LANDINGPAD_FILTER;

                vir::print_append(p, " filter(");
                for (uint32_t j = 0; j < m && i + 1 < n; j++) {
                    if (j)
                        vir::print_append(p, " ");
                    i++;
                    vir::print_symbol_append(p, f->extra[in->a + 2 + i] - 1, 0);
                }
                vir::print_append(p, ")");
            } else if (t2) {
                vir::print_append(p, " catch ");
                vir::print_symbol_append(p, t2 - 1, 0);
            } else
                vir::print_append(p, " catchall");
        }
        return;
    }
    case vir::VirFormSymbol:
        vir::print_append_format(p, "%s ", oi->name);
        vir::print_symbol_append(p, in->a, 0);
        return;
    case vir::VirFormAsm:
    case vir::VirFormAsmgoto: {
        uint32_t no = 0, ni = 0, b = in->b, id = in->a;
        vir::PrintSymbols *y = p->symbols;

        if (y)
            id = vir::print_rename(&y->asms, y->collecting, id);
        vir::print_append_format(p, "%s !%u outs(", oi->name, id);
        if (static_cast<uint64_t>(b) + 2 <= ne) {
            no = f->extra[b];
            ni = f->extra[b + 1];
        }
        if (static_cast<uint64_t>(b) + 2 + no + 2 * static_cast<uint64_t>(ni) >
            ne)
            no = ni = 0;
        for (uint32_t i = 0; i < no; i++)
            vir::print_append_format(p, "%s%u", i ? ", " : "",
                                     f->extra[b + 2 + i]);
        vir::print_append(p, ") ins(");
        for (uint32_t i = 0; i < ni; i++) {
            uint32_t d = f->extra[b + 2 + no + 2 * i],
                     v = f->extra[b + 3 + no + 2 * i];

            const char *selected_3 = nullptr;
            if (i) {
                selected_3 = ", ";
            } else {
                selected_3 = "";
            }
            vir::print_append_format(p, "%s%u ", selected_3, d);
            vir::print_value_append(p, v, vir::print_value_is_constant(p, v));
        }
        vir::print_append(p, ")");
        if (oi->form == vir::VirFormAsmgoto) {
            uint32_t n = 0;
            if (in->c < ne) {
                n = f->extra[in->c];
            } else {
                n = 0;
            }

            if (static_cast<uint64_t>(in->c) + 2 + n > ne)
                n = 0, nop = 1;
            uint32_t selected_4 = 0;
            if (nop) {
                selected_4 = 0;
            } else {
                selected_4 = f->extra[in->c + 1];
            }
            vir::print_append_format(p, " -> b%u [", selected_4);
            for (uint32_t i = 0; i < n; i++)
                vir::print_append_format(p, "%sb%u", i ? ", " : "",
                                         f->extra[in->c + 2 + i]);
            vir::print_append(p, "]");
        }
        return;
    }
    case vir::VirFormBr: {
        uint32_t n = 0;
        if (in->a < f->block_count) {
            n = f->blocks[in->a].parameter_count;
        } else {
            n = 0;
        }

        vir::print_append_format(p, "br b%u", in->a);
        if (n && static_cast<uint64_t>(in->c) + n <= ne) {
            vir::print_append(p, "(");
            for (uint32_t i = 0; i < n; i++) {
                uint32_t v = f->extra[in->c + i];
                vir::Type want = vir::Type::Void;
                if (f->blocks[in->a].first + i < f->insn_count)
                    want = f->insns[f->blocks[in->a].first + i].type;
                bool typed =
                    vir::print_value_is_constant(p, v) &&
                    (want == vir::Type::Void || !vir::type_is_valid(want) ||
                     f->insns[v].type != want);

                if (i)
                    vir::print_append(p, ", ");
                vir::print_value_append(p, v, typed);
            }
            vir::print_append(p, ")");
        }
        vir::print_flags_append(p, in);
        return;
    }
    case vir::VirFormSwitch: {
        uint32_t n = 0;
        if (in->c < ne)
            n = f->extra[in->c];
        vir::Type ty = vir::Type::Void;
        if (in->a < f->insn_count)
            ty = f->insns[in->a].type;
        uint32_t st = vir::switch_stride(ty);

        if (static_cast<uint64_t>(in->c) + 1 + static_cast<uint64_t>(n) * st >
            ne)
            n = 0;
        vir::print_append(p, "switch ");
        vir::print_operand_append(p, in, 0);
        vir::print_append_format(p, ", b%u [", in->b);
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t *w = &f->extra[in->c + 1 + i * st];
            uint64_t lo = 0, hi = 0;
            bool wide = ty == vir::Type::I64;

            if (wide) {
                lo = static_cast<uint64_t>(w[0]) | static_cast<uint64_t>(w[1])
                                                       << 32;
            } else {
                lo = w[0];
            }
            if (wide) {
                hi = static_cast<uint64_t>(w[2]) | static_cast<uint64_t>(w[3])
                                                       << 32;
            } else {
                hi = w[1];
            }
            if (i)
                vir::print_append(p, ", ");
            if (wide)
                vir::print_append_format(p, "%lld", static_cast<long long>(lo));
            else
                vir::print_append_format(p, "%d", static_cast<int32_t>(lo));
            if (hi != lo) {
                if (wide)
                    vir::print_append_format(p, "..%lld",
                                             static_cast<long long>(hi));
                else
                    vir::print_append_format(p, "..%d",
                                             static_cast<int32_t>(hi));
            }
            vir::print_append_format(p, ": b%u", w[st - 1]);
        }
        vir::print_append(p, "]");
        return;
    }
    case vir::VirFormSuspend:
        vir::print_append_format(p, "suspend b%u", in->a);
        return;
    case vir::VirFormIbr: {
        uint32_t n = 0;
        if (in->c < ne) {
            n = f->extra[in->c];
        } else {
            n = 0;
        }

        if (static_cast<uint64_t>(in->c) + 1 + n > ne)
            n = 0;
        vir::print_append(p, "ibr ");
        vir::print_operand_append(p, in, 0);
        vir::print_append(p, " [");
        for (uint32_t i = 0; i < n; i++)
            vir::print_append_format(p, "%sb%u", i ? ", " : "",
                                     f->extra[in->c + 1 + i]);
        vir::print_append(p, "]");
        return;
    }
    case vir::VirFormRet: {
        uint32_t n = 0;
        if (in->c < ne) {
            n = f->extra[in->c];
        } else {
            n = 0;
        }

        if (static_cast<uint64_t>(in->c) + 1 + n > ne)
            n = 0;
        vir::print_append(p, "ret");
        if (n)
            vir::print_append(p, " ");
        vir::print_list_values_append(p, in->c + 1, n, nullptr);
        vir::print_flags_append(p, in);
        return;
    }
    case vir::VirFormNone:
        vir::print_append(p, oi->name);
        vir::print_flags_append(p, in);
        return;
    default:
        break;
    }
    /* VIR_FORM_STD: the operands the table lists, in order */
    vir::print_append(p, oi->name);
    for (uint32_t k = 0; k < 3; k++) {
        uint32_t kd = oi->operand_kinds[k], v = k == 0   ? in->a
                                                : k == 1 ? in->b
                                                         : in->c;

        if (kd == vir::VirOperandKindNone)
            continue;
        vir::print_append(p, nop++ ? ", " : " ");
        if (kd == vir::VirOperandKindImm)
            vir::print_append_format(p, "%u", v);
        else if (kd == vir::VirOperandKindBlk)
            vir::print_append_format(p, "b%u", v);
        else
            vir::print_operand_append(p, in, k);
    }
    vir::print_flags_append(p, in);
}

/* ---------------- functions and units ---------------- */

/* `  dbg N = v3`, a typed constant, or none (D5a) */
static void print_debug_value_append(vir::PrintState *p,
                                     const vir::DebugValue *d)
{
    vir::print_append_format(p, "  dbg %u = ", d->variable);
    if (d->value) {
        vir::print_value_append(p, d->value, false);
    } else if (d->constant.op == vir::Op::Slotaddr &&
               (d->constant.flags & vir::VIR_DEBUG_VALUE_MEMORY)) {
        vir::print_append(p, "mem ");
        vir::print_constant_append(p, &d->constant);
    } else if (d->constant.op != vir::Op::Nop) {
        vir::print_constant_append(p, &d->constant);
        vir::print_append_format(p, ":%s",
                                 vir::type_name_or_unknown(d->constant.type));
    } else {
        vir::print_append(p, "none");
    }
    vir::print_append(p, "\n");
}

static void print_function_append(vir::PrintState *p, const vir::Function *f)
{
    const vir::Unit *u = p->unit;
    uint32_t si = vir::print_signature_index(p, f->signature);

    vir::print_append_format(p, "func ");
    vir::print_symbol_append(p, f->symbol, 0);
    if (si != vir::BLOCK_NONE)
        vir::print_append_format(p, " %%s%u", si);
    else
        vir::print_append(p, " %??");
    if (f->flags & vir::VirFunctionFlagNofp)
        vir::print_append(p, " nofp");
    if (f->flags & vir::VirFunctionFlagFenv)
        vir::print_append(p, " fenv");
    if (f->flags & vir::VirFunctionFlagNullinvalid)
        vir::print_append(p, " nullinvalid");
    if (f->flags & vir::VirFunctionFlagNoreturn)
        vir::print_append(p, " noreturn");
    if (f->flags & vir::VirFunctionFlagLocal)
        vir::print_append(p, " local");
    if (f->flags & vir::VirFunctionFlagExposure)
        vir::print_append(p, " exposure");
    if (f->flags & vir::VirFunctionFlagEh) {
        vir::print_append(p, " personality ");
        vir::print_symbol_append(p, f->personality, 0);
    }
    vir::print_append(p, " {\n");
    (void)u;
    for (uint32_t i = 0; i < f->slot_count; i++) {
        const vir::Slot *s = &f->slot[i];

        vir::print_append_format(p, "  slot $%u size %llu align %u", i,
                                 static_cast<unsigned long long>(s->size),
                                 s->align);
        if (s->hint != INT64_MIN)
            vir::print_append_format(p, " hint %lld",
                                     static_cast<long long>(s->hint));
        if (s->flags & vir::VirSlotFlagParam)
            vir::print_append(p, " param");
        if (s->flags & vir::VirSlotFlagExposed)
            vir::print_append(p, " exposed");
        if (s->flags & vir::VirSlotFlagPinned)
            vir::print_append(p, " pinned");
        if (s->flags & vir::VirSlotFlagEarly)
            vir::print_append(p, " early");
        if (s->flags & vir::VirSlotFlagBuffer)
            vir::print_append(p, " buffer");
        if (s->flags & vir::VirSlotFlagArray)
            vir::print_append(p, " array");
        vir::print_append(p, "\n");
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t np = 0;

        vir::print_append_format(p, "b%u", b);
        for (uint32_t i = k->first;
             i < k->first + k->insn_count && i < f->insn_count; i++) {
            if (vir::opcode_is_constant(f->insns[i].op))
                continue;
            if (f->insns[i].op != vir::Op::Bparam || np >= k->parameter_count)
                break;
            vir::print_append(p, np++ ? ", " : "(");
            const char *selected = nullptr;
            if (vir::type_is_valid(f->insns[i].type)) {
                selected = vir::type_name(f->insns[i].type);
            } else {
                selected = "?";
            }
            vir::print_append_format(p, "v%u:%s", p->names[i], selected);
        }
        if (np)
            vir::print_append(p, ")");
        if (k->flags & vir::VirBlockFlagLoop)
            vir::print_append(p, " loop");
        if (k->flags & vir::VirBlockFlagAddr)
            vir::print_append(p, " addr");
        if (k->flags & vir::VirBlockFlagCold)
            vir::print_append(p, " cold");
        if (k->flags & vir::VirBlockFlagLpad)
            vir::print_append(p, " lpad");
        if (k->flags & vir::VirBlockFlagShort)
            vir::print_append(p, " short");
        if (k->flags & vir::VirBlockFlagWideRest)
            vir::print_append(p, " widerest");
        vir::print_append(p, ":\n");
        {
            uint32_t skip = np, dv = vir::debug_value_first(f, k->first);

            for (uint32_t i = k->first;
                 i < k->first + k->insn_count && i < f->insn_count; i++) {
                if (vir::opcode_is_constant(f->insns[i].op))
                    continue;
                if (skip) {
                    skip--;
                    continue;
                }
                for (; dv < f->debug_value_count &&
                       f->debug_values[dv].before <= i;
                     dv++)
                    vir::print_debug_value_append(p, &f->debug_values[dv]);
                vir::print_insn_append(p, &f->insns[i], i);
                vir::print_append(p, "\n");
            }
        }
    }
    vir::print_append(p, "}\n");
}

/* the names v0.. in order of appearance, then the function */
static void print_function_state(vir::PrintState *p)
{
    const vir::Function *f = p->function;
    uint32_t *nm = f->scratch, n = 0;

    p->names = nm;
    for (uint32_t i = 0; i < f->insn_count; i++)
        nm[i] = vir::BLOCK_NONE;
    for (const auto &block : f->blocks_range())
        for (uint32_t i = block.first;
             i < block.first + block.insn_count && i < f->insn_count; i++)
            if (!vir::opcode_is_constant(f->insns[i].op) &&
                f->insns[i].type != vir::Type::Void)
                nm[i] = n++;
    vir::print_function_append(p, f);
}

void print_function(common::Buffer *b, const vir::Unit *u,
                    const vir::Function *f)
{
    vir::PrintState p = {
        .buffer = b, .unit = u, .function = f, .names = nullptr};

    vir::print_function_state(&p);
}

/* a symbol name as the parser reads one (letters, digits, `_`, `.`, `$`) */
static void print_symbol_name_clean(char *s)
{
    for (; *s; s++)
        if (!isalnum(static_cast<unsigned char>(*s)) && *s != '_' &&
            *s != '.' && *s != '$')
            *s = '_';
}

/* sorted, without repeats */
static void print_unique(common::vector<uint32_t> *v)
{
    std::sort(v->begin(), v->end(),
              [](uint32_t a, uint32_t c) { return a < c; });
    v->resize(
        static_cast<size_t>(std::unique(v->begin(), v->end()) - v->begin()));
}

void print_function_unit(common::Buffer *b, vir::Target target,
                         const vir::Function *f, const vir::UnitNamer *name)
{
    vir::Unit u;
    vir::PrintSymbols y = {
        .references = {}, .asms = {}, .collecting = true, .unit = &u};
    common::Buffer scratch = {.p = nullptr};
    vir::PrintState p = {.buffer = &scratch,
                         .unit = nullptr,
                         .function = f,
                         .names = nullptr,
                         .symbols = &y};

    vir::unit_init(&u);
    u.version = 1;
    u.target = target;
    vir::print_function_state(&p); /* collects the references and signatures */
    free(scratch.p);
    vir::print_unique(&y.references);
    vir::print_unique(&y.asms);
    y.collecting = false;
    u.asms.resize(y.asms.size());
    for (uint32_t i = 0; i < y.asms.size(); i++)
        name->asm_template(name->context, y.asms[i], &u, &u.asms[i]);
    u.symbols.resize(y.references.size());
    for (uint32_t i = 0; i < y.references.size(); i++) {
        std::array<char, 200> t = {};
        size_t len = 0;
        char *nm = nullptr;

        /* (the last byte stays the terminator whatever the callback writes) */
        name->symbol(name->context, y.references[i], t.data(), t.size() - 1);
        print_symbol_name_clean(t.data());
        if (!t[0])
            snprintf(t.data(), t.size(), "s%u", y.references[i]);
        len = strlen(t.data());
        nm = static_cast<char *>(u.memory.allocate(len + 16));
        memcpy(nm, t.data(), len + 1);
        /* names must be distinct: a suffix until no earlier name is this one (the reference, so
           that it is the same after a pass that dropped another symbol) */
        for (uint32_t suffix = y.references[i], k = 0; k < i;) {
            if (strcmp(u.symbols[k].name, nm)) {
                k++;
                continue;
            }
            snprintf(nm + len, 16, ".%u", suffix++);
            k = 0;
        }
        vir::SymbolKind kind = vir::SymbolKind::Extern;
        if (y.references[i] == f->symbol)
            kind = vir::SymbolKind::Function;
        u.symbols[i] = {.name = nm,
                        .kind = kind,
                        .align = 0,
                        .item_count = 0,
                        .item_first = 0,
                        .line = 0,
                        .column = 0};
    }
    if (name->is_constant) {
        common::buffer_string_append(b, "; constants");
        for (uint32_t i = 0; i < y.references.size(); i++)
            if (name->is_constant(name->context, y.references[i]))
                common::buffer_format_append(b, " %s", u.symbols[i].name);
        common::buffer_string_append(b, "\n");
    }
    vir::print_unit(b, &u);
    p.buffer = b;
    p.unit = &u;
    vir::print_append(&p, "\n");
    vir::print_function_state(&p);
    y.references.release();
    y.asms.release();
    vir::unit_free(&u);
}

static void print_items_append(vir::PrintState *p, const vir::Unit *u,
                               const vir::UnitSymbol *s)
{
    for (uint32_t i = 0; i < s->item_count; i++) {
        const vir::Item *it = &u->item[s->item_first + i];

        const char *selected = nullptr;
        if (i) {
            selected = ", ";
        } else {
            selected = " ";
        }
        vir::print_append(p, selected);
        if (it->type == 0xff) {
            vir::print_append_format(
                p, "zero %llu", static_cast<unsigned long long>(it->value));
        } else if (it->type == 0xfe) {
            vir::print_append(p, "bytes ");
            vir::print_bytes_append(p, it->bytes, it->value);
        } else if (vir::item_type(it) == vir::Type::I32) {
            vir::print_append_format(p, "i32 %d",
                                     static_cast<int32_t>(it->value));
        } else if (vir::item_type(it) == vir::Type::I64) {
            vir::print_append_format(p, "i64 %lld",
                                     static_cast<long long>(it->value));
        } else if (vir::item_type(it) == vir::Type::F32 ||
                   vir::item_type(it) == vir::Type::F64) {
            std::array<char, 48> t;

            int ebits = 0;
            if (vir::item_type(it) == vir::Type::F32) {
                ebits = 8;
            } else {
                ebits = 11;
            }
            int mbits = 0;
            if (vir::item_type(it) == vir::Type::F32) {
                mbits = 23;
            } else {
                mbits = 52;
            }
            vir::print_hexfloat_format(t.data(), it->value, ebits, mbits);
            vir::print_append_format(
                p, "%s %s", vir::type_name(vir::item_type(it)), t.data());
        } else if (it->symbol) {
            vir::print_append(p, "ptr ");
            vir::print_symbol_append(p, it->symbol - 1,
                                     static_cast<int64_t>(it->value));
        } else {
            vir::print_append_format(
                p, "ptr 0x%llx", static_cast<unsigned long long>(it->value));
        }
    }
}

void print_unit(common::Buffer *b, const vir::Unit *u)
{
    vir::PrintState p = {
        .buffer = b, .unit = u, .function = nullptr, .names = nullptr};

    vir::print_append_format(&p, "vir %u\ntarget %s\n", u->version,
                             vir::target_name(u->target));
    for (const auto &symbol : u->symbols)
        if (symbol.kind == vir::SymbolKind::Extern)
            vir::print_append_format(&p, "extern @%s\n", symbol.name);
    for (const auto &symbol : u->symbols) {
        const vir::UnitSymbol *s = &symbol;

        if (s->kind != vir::SymbolKind::Data &&
            s->kind != vir::SymbolKind::ThreadData)
            continue;
        const char *selected = nullptr;
        if (s->kind == vir::SymbolKind::ThreadData) {
            selected = "tdata";
        } else {
            selected = "data";
        }
        vir::print_append_format(&p, "%s @%s align %u = {", selected, s->name,
                                 s->align);
        vir::print_items_append(&p, u, s);
        vir::print_append(&p, " }\n");
    }
    for (uint32_t i = 0; i < u->signatures.size(); i++) {
        vir::print_append_format(&p, "sig %%s%u = ", i);
        vir::print_signature(b, &u->signature_words[u->signatures[i].offset]);
        vir::print_append(&p, "\n");
    }
    for (uint32_t i = 0; i < u->asms.size(); i++) {
        const vir::UnitAsm *a = &u->asms[i];

        vir::print_append_format(&p, "asm !%u ", i);
        vir::print_string_append(&p, a->asm_template);
        vir::print_append(&p, " outs(");
        for (uint32_t k = 0; k < a->output_count; k++) {
            const char *selected_2 = nullptr;
            if (k) {
                selected_2 = ", ";
            } else {
                selected_2 = "";
            }
            vir::print_append(&p, selected_2);
            vir::print_string_append(&p, a->outputs[k]);
        }
        vir::print_append(&p, ") ins(");
        for (uint32_t k = 0; k < a->input_count; k++) {
            const char *selected_3 = nullptr;
            if (k) {
                selected_3 = ", ";
            } else {
                selected_3 = "";
            }
            vir::print_append(&p, selected_3);
            vir::print_string_append(&p, a->inputs[k]);
        }
        vir::print_append(&p, ") clobber(");
        for (uint32_t k = 0; k < a->clobber_count; k++) {
            const char *selected_4 = nullptr;
            if (k) {
                selected_4 = ", ";
            } else {
                selected_4 = "";
            }
            vir::print_append(&p, selected_4);
            vir::print_string_append(&p, a->clobbers[k]);
        }
        vir::print_append(&p, ")");
        if (a->labels)
            vir::print_append_format(&p, " labels %u", a->labels);
        vir::print_append(&p, "\n");
    }
    for (uint32_t i = 0; i < u->functions.size(); i++) {
        vir::Function f{};

        vir::function_load(&f, u, i);
        vir::print_append(&p, "\n");
        vir::print_function(b, u, &f);
    }
}

} // namespace vir
