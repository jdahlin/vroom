/* vcc code generator, x86-64: two-address form and the AT&T printer (x64.cppm) */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string_view>
#include "common/fail.h"
#include "common/literal.h"

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

/* ---------------- two-address form ---------------- */

/* Operand constraints indexed by the record's byte-sized opcode. */
enum { X64Tied = 1, X64TiedCommutative };
// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
static constexpr auto x64_two_address_kind =
    common::indexed_table<uint8_t, 256>({{X64OpAdd, X64TiedCommutative},
                                         {X64OpSub, X64Tied},
                                         {X64OpAnd, X64TiedCommutative},
                                         {X64OpOr, X64TiedCommutative},
                                         {X64OpXor, X64TiedCommutative},
                                         {X64OpImul, X64TiedCommutative},
                                         {X64OpAdc, X64TiedCommutative},
                                         {X64OpSbb, X64Tied},
                                         {X64OpAddi, X64Tied},
                                         {X64OpSubi, X64Tied},
                                         {X64OpAndi, X64Tied},
                                         {X64OpOri, X64Tied},
                                         {X64OpXori, X64Tied},
                                         {X64OpShli, X64Tied},
                                         {X64OpShri, X64Tied},
                                         {X64OpSari, X64Tied},
                                         {X64OpRoli, X64Tied},
                                         {X64OpShl, X64Tied},
                                         {X64OpShr, X64Tied},
                                         {X64OpSar, X64Tied},
                                         {X64OpNeg, X64Tied},
                                         {X64OpNot, X64Tied},
                                         {X64OpBswap, X64Tied},
                                         {X64OpCrc32, X64Tied},
                                         {X64OpCmov, X64Tied},
                                         {X64OpFadd, X64TiedCommutative},
                                         {X64OpFsub, X64Tied},
                                         {X64OpFmul, X64TiedCommutative},
                                         {X64OpFdiv, X64Tied},
                                         {X64OpFxor, X64TiedCommutative},
                                         {X64OpFequal, X64TiedCommutative}});

/*
 * r0 = r1 op r2 as x86 has it, r0 = r0 op r2: a mov in front when r0 != r1;
 * a commutative op whose result is its second operand swaps instead, and
 * a non-commutative one takes the second operand through r11.
 */
/* A setcc writes one byte and waits for whatever made the rest of its register, which may be a
   long time ago and slow (the last search of a tree, whose loads missed the cache).  Right behind
   a compare that does not read the register, `xor r, r` in front of the compare breaks that and
   leaves nothing to extend, as clang and gcc do.  Whether the last of the n records o is such a
   compare; it is one further on then. */
static bool x64_setcc_zero_first(const CodegenContext *e, Record *o, uint32_t n,
                                 uint8_t result)
{
    if (!n)
        return false;
    const RecordEffects compare = x64_record_effects(e, &o[n - 1]);

    if (compare.defines || compare.branch != RecordBranchNone ||
        !(compare.flags & RecordEffectWritesFlags) ||
        (compare.flags & (RecordEffectReadsFlags | RecordEffectBarrier)) ||
        (compare.used & UINT64_C(1) << result))
        return false;
    o[n] = o[n - 1];
    o[n - 1] =
        VCC_LITERAL(Record, .opcode = X64OpXor, .size = 4,
                    .registers = {result, result, result, X64RegisterNone});
    return true;
}

void x64_two_address_convert(CodegenContext *e)
{
    bool copies = e->unit->options->opt >= 1 && !e->unit->cleanups_disabled;
    /* (as clang's instruction selection folds a load into its reader, at every level) */
    bool folds = !e->unit->cleanups_disabled;
    X64LoweringContext *context = e->x64_context;
    uint32_t n = 0;
    Record *o = context->two_address_records;

    uint32_t j = 0;

    context->frame_free = x64_framefree_candidate(e);
    /* the indexed loads read once by an addition, from the last: the address registers of a load
       are not written before its reader, and a later load into one of them is folded already */
    for (uint32_t k = context->record_count; folds && k-- > 0;)
        if (context->records[k].opcode == X64OpLdx &&
            (codegen::x64_load_call_fold_at(e, k) ||
             codegen::x64_load_operand_fold_at(e, k)))
            context->records[k].registers[2] = X64IndexedLoadFolded;
    for (uint32_t k = 0; k < context->record_count; k++) {
        const Record *i = &context->records[k];

        if (!e->debug_rows.empty())
            codegen_debug_rows_remap(
                e, &j, k, n); /* (-g rows: to the first record emitted for k) */
        if (copies && i->opcode == X64OpMov && x64_copy_forward_at(e, k))
            continue;
        if (context->frame_free && !x64_framefree_record(e, i))
            context->frame_free = false;
        if (x64_indexed_load_is_folded(i))
            continue; /* (its reader reads the memory) */
        if (folds && i->opcode == X64OpLd &&
            (codegen::x64_load_call_fold_at(e, k) ||
             codegen::x64_load_operand_fold_at(e, k)))
            continue; /* (its reader, later in records, reads the slot itself) */
        if (copies && i->opcode == X64OpExt && x64_extension_test_fold_at(e, k))
            continue;                 /* (the test reads the byte itself) */
        if (i->opcode == X64OpAlum) { /* r0 = r2 op [...]: r0 = r0 op [...] */
            if (i->registers[0] != i->registers[2])
                o[n++] = VCC_LITERAL(
                    Record, .opcode = X64OpMov, .size = 8,
                    .registers = {i->registers[0], i->registers[2],
                                  X64RegisterNone, X64RegisterNone});
            o[n] = *i;
            o[n++].registers[2] = i->registers[0];
            continue;
        }
        if (copies && i->opcode == X64OpSetcc &&
            x64_setcc_zero_first(e, o, n, i->registers[0])) {
            n++;
            o[n] = *i;
            o[n++].shift = X64SetccZeroed;
            continue;
        }
        unsigned kind = x64_two_address_kind[i->opcode];
        if (!kind || i->registers[0] == i->registers[1]) {
            o[n++] = *i;
            continue;
        }
        uint8_t rhs = i->registers[2];
        if (i->registers[2] != X64RegisterNone &&
            i->registers[0] == i->registers[2]) {
            if (kind == X64TiedCommutative) {
                rhs = i->registers[1];
            } else {
                int t = x64_register_is_xmm(i->registers[2]) ? Xmm15 : R11;

                o[n++] = VCC_LITERAL(Record, .opcode = X64OpMov, .size = 8,
                                     .registers = {(uint8_t)t, i->registers[2],
                                                   X64RegisterNone,
                                                   X64RegisterNone});
                o[n++] = VCC_LITERAL(
                    Record, .opcode = X64OpMov, .size = 8,
                    .registers = {i->registers[0], i->registers[1],
                                  X64RegisterNone, X64RegisterNone});
                rhs = static_cast<uint8_t>(t);
            }
        } else {
            o[n++] =
                VCC_LITERAL(Record, .opcode = X64OpMov, .size = 8,
                            .registers = {i->registers[0], i->registers[1],
                                          X64RegisterNone, X64RegisterNone});
        }
        o[n] = *i;
        o[n].registers[1] = i->registers[0];
        o[n++].registers[2] = rhs;
    }
    if (!e->debug_rows.empty())
        codegen_debug_rows_remap(e, &j, UINT32_MAX, n);
    context->two_address_records = context->records;
    context->records = o;
    context->record_count = n;
}

/* ---------------- printing ---------------- */

/* x64_register_names_*: x64.cppm */
static const auto x64_condition_names = std::to_array<const char *const>(
    {"o", "no", "b", "ae", "e", "ne", "be", "a", "s", "ns", "p", "np", "l",
     "ge", "le", "g"});

void x64_register_name_append(common::Buffer *b, int r, int sz)
{
    if (x64_register_is_xmm(r)) {
        if (sz == 64)
            common::vtext_string_append(b, "%zmm");
        else if (sz == 32)
            common::vtext_string_append(b, "%ymm");
        else
            common::vtext_string_append(b, "%xmm");
        common::vtext_unsigned_append(
            b, static_cast<uint64_t>(x64_vector_index(r)));
        return;
    }
    common::vtext_char_append(b, '%');
    const char *selected = nullptr;
    if (sz == 8) {
        selected = x64_register_names_64[r];
    } else if (sz == 4) {
        selected = x64_register_names_32[r];
    } else if (sz == 2) {
        selected = x64_register_names_16[r];
    } else {
        selected = x64_register_names_8[r];
    }
    common::vtext_string_append(b, selected);
}

static char x64_size_suffix(int sz)
{
    if (sz == 8) {
        return 'q';
    }
    if (sz == 4) {
        return 'l';
    }
    if (sz == 2) {
        return 'w';
    }
    return 'b';
}

void x64_label_name_append(common::Buffer *b, uint32_t s, uint32_t l)
{
    common::vtext_append(b, ".LBB", sizeof ".LBB" - 1);
    common::vtext_unsigned_append(b, s);
    common::vtext_char_append(b, '_');
    common::vtext_unsigned_append(b, l);
}

/* the function's pooled constant `entry` as a memory operand */
static void x64_float_constant_append(const CodegenContext *e,
                                      common::Buffer *b, uint32_t entry)
{
    common::vtext_string_append(b, ".LCPI");
    common::vtext_unsigned_append(b, e->walk_state->function_symbol);
    common::vtext_char_append(b, '_');
    common::vtext_unsigned_append(b, entry);
    common::vtext_string_append(b, "(%rip)");
}

static void x64_memory_operand_append(CodegenContext *e, common::Buffer *b,
                                      const Record *i)
{
    cc::Unit *c = e->compile_context;
    int base = i->registers[1];
    int64_t off = i->offset;
    if (base == X64RegisterFrame) {
        base = Rsp;
        off += e->x64_context->frame_size - 8 -
               e->x64_context->stack_pointer_delta;
    }

    /* Incoming stack arguments retain rbp; local slots use the realigned base. */
    if (base == Rbp && i->offset < 0 && e->walk_state->frame_alignment > 16)
        base = R12;
    else if (base == Rbp && i->offset < 0)
        off -= e->x64_context
                   ->wsave; /* (the Windows frame: below the save area) */
    if (i->registers[1] == Rip && !i->reference) {
        x64_float_constant_append(e, b, i->label);
        return;
    }
    if (i->registers[1] == Rip &&
        reference_kind(i->reference) == CodegenReferenceTlsLe) {
        common::vtext_string_append(b, "%fs:");
        codegen_reference_offset_append(
            c, b,
            reference_make(CodegenReferenceSymbol,
                           reference_index(i->reference)),
            0);
        common::vtext_string_append(b, "@TPOFF");
        if (i->offset > 0)
            common::vtext_char_append(b, '+');
        if (i->offset)
            common::vtext_signed_append(b, i->offset);
        return;
    }
    if (i->registers[1] == Rip) {
        codegen_code_reference_append(c, b, i->reference, i->offset);
        common::vtext_string_append(b, "(%rip)");
        return;
    }
    if (x64_record_is_thread_load(*i))
        common::vtext_string_append(b, "%fs:");
    if (off)
        common::vtext_signed_append(b, off);
    common::vtext_char_append(b, '(');
    x64_register_name_append(b, base, 8);
    if (i->opcode == X64OpLdx || i->opcode == X64OpStx ||
        i->opcode == X64OpStxi ||
        ((i->opcode == X64OpTestm || i->opcode == X64OpCmpm ||
          i->opcode == X64OpRmw || i->opcode == X64OpAlum ||
          i->opcode == X64OpCallm || i->opcode == X64OpJmpm ||
          i->opcode == X64OpTailcall) &&
         i->registers[3] != X64RegisterNone)) {
        common::vtext_char_append(b, ',');
        x64_register_name_append(b, i->registers[3], 8);
        common::vtext_char_append(b, ',');
        common::vtext_unsigned_append(b, 1u << i->shift);
    }
    common::vtext_char_append(b, ')');
}

const char *x64_bits_mnemonic(int opcode)
{
    switch (opcode) {
    case X64OpBsf:
        return "bsf";
    case X64OpBsr:
        return "bsr";
    case X64OpTzcnt:
        return "tzcnt";
    case X64OpLzcnt:
        return "lzcnt";
    case X64OpBlsr:
        return "blsr";
    case X64OpBlsi:
        return "blsi";
    case X64OpBlsmsk:
        return "blsmsk";
    default:
        return "popcnt";
    }
}

/* "\top" with the size suffix, then a tab */
static void x64_mnemonic_append(common::Buffer *b, const char *op, int sz)
{
    common::vtext_char_append(b, '\t');
    common::vtext_string_append(b, op);
    if (sz)
        common::vtext_char_append(b, x64_size_suffix(sz));
    common::vtext_char_append(b, '\t');
}

static void x64_immediate_append(common::Buffer *b, int64_t v)
{
    common::vtext_char_append(b, '$');
    common::vtext_signed_append(b, v);
}

/* the stack protector's guard into r11: %fs:40 (glibc's TCB), or as -mstack-protector-guard-* say */
static void x64_stack_guard_append(CodegenContext *e, common::Buffer *b)
{
    const cc::Options *o = e->unit->options;

    if (target_is_win64(e->compile_context) && !o->sp_sym && !o->sp_gs) {
        /* MinGW: libssp's variable, extern data through its .refptr. pointer as clang */
        common::vtext_string_append(b,
                                    "\tmovq\t.refptr.__stack_chk_guard(%rip), "
                                    "%r11\n\tmovq\t(%r11), %r11\n");
        std::atomic_store_explicit(&e->unit->stack_guard_refptr, 1,
                                   std::memory_order_relaxed);
    } else if (o->sp_sym)
        common::buffer_format_append(b, "\tmovq\t%%%s:%s(%%rip), %%r11\n",
                                     o->sp_gs ? "gs" : "fs", o->sp_sym);
    else
        common::buffer_format_append(b, "\tmovq\t%%%s:40, %%r11\n",
                                     o->sp_gs ? "gs" : "fs");
}

/* Prologue callee-save slots can follow a frame larger than disp32. */
static void x64_callee_save_access_append(CodegenContext *e, common::Buffer *b,
                                          int r, bool load)
{
    int64_t off = e->x64_context->callee_save_slots[r];
    int base = 0;
    if (e->walk_state->frame_alignment > 16) {
        base = R12;
    } else {
        base = Rbp;
    }
    if (e->x64_context->stack_pointer_frame) {
        base = Rsp;
        off += e->x64_context->frame_size - 8;
    }
    if (off < INT32_MIN || off > INT32_MAX) {
        common::vtext_string_append(b, "\tmovabsq\t$");
        common::vtext_signed_append(b, off);
        common::vtext_string_append(b, ", %r11\n\taddq\t");
        x64_register_name_append(b, base, 8);
        common::vtext_string_append(b, ", %r11\n");
        base = R11, off = 0;
    }
    common::vtext_string_append(b, "\tmovq\t");
    if (!load) {
        x64_register_name_append(b, r, 8);
        common::vtext_string_append(b, ", ");
    }
    if (off)
        common::vtext_signed_append(b, off);
    common::vtext_char_append(b, '(');
    x64_register_name_append(b, base, 8);
    common::vtext_char_append(b, ')');
    if (load) {
        common::vtext_string_append(b, ", ");
        x64_register_name_append(b, r, 8);
    }
    common::vtext_char_append(b, '\n');
}

/* CFA stays rbp+16, but a realigned save slot is addressed through r12. */
static void x64_callee_save_cfi_append(common::Buffer *b, int r, int64_t off)
{
    std::array<uint8_t, 10> leb;
    auto n =
        static_cast<unsigned>(common::leb128_signed_store(leb.data(), off));
    /* DW_CFA_expression (DWARF5 6.4.2.3), register (rbx/r12-r15), then a block: its length and the
       expression DW_OP_breg12 offset */
    /* DWARF's numbering of the general registers */
    static std::array<const uint8_t, 8> dwarf = {0, 2, 1, 3, 7, 6, 4, 5};
    auto number = static_cast<unsigned>(r);

    if (r < 8)
        number = dwarf[static_cast<size_t>(r)];
    common::buffer_format_append(b, "\t.cfi_escape 0x%x, %u, %u, 0x%x",
                                 unsigned{dwarf::DW_CFA_expression}, number,
                                 n + 1, dwarf::DW_OP_breg0 + 12U);
    for (auto entry : common::vspan(leb.data(), n))
        common::buffer_format_append(b, ", %u", static_cast<unsigned>(entry));
    common::vtext_char_append(b, '\n');
}

/* ---------------- the Windows frame (PLAN-win64.md WIN3) ---------------- */

#define XW_BIT(r) (UINT64_C(1) << (r))
/* callee-saved: Microsoft's rbx rsi rdi r12-r15 xmm6-xmm15; System V's rbx r12-r15 (rbp: the frame) */
#define XW_SYSV_CS                                                             \
    (XW_BIT(Rbx) | XW_BIT(R12) | XW_BIT(R13) | XW_BIT(R14) | XW_BIT(R15))
#define XW_MS_CS                                                               \
    (XW_SYSV_CS | XW_BIT(Rsi) | XW_BIT(Rdi) | (UINT64_C(0x3ff) << (Xmm0 + 6)))

/* the registers an asm text names (%rsi, %esi, %xmm7, %ymm7 ...): it may write them */
static uint64_t x64w_textregs(const char *p, size_t n)
{
    uint64_t m = 0;

    for (size_t k = 0; k + 1 < n; k++) {
        std::array<char, 8> nm;
        size_t j = 0;
        int r = 0;

        if (p[k] != '%')
            continue;
        while (j < sizeof nm - 1 && k + 1 + j < n &&
               ((p[k + 1 + j] >= 'a' && p[k + 1 + j] <= 'z') ||
                (p[k + 1 + j] >= '0' && p[k + 1 + j] <= '9')))
            nm[j] = p[k + 1 + j], j++;
        nm[j] = 0;
        if ((nm[0] == 'y' || nm[0] == 'z') && nm[1] == 'm' && nm[2] == 'm')
            nm[0] = 'x'; /* (a ymm/zmm write changes its xmm) */
        r = x64_asm_register_find(nm.data());
        if (r >= 0)
            m |= XW_BIT(r);
    }
    return m;
}

/* the registers the body's records write; a call writes what its callee's convention does not
   preserve */
uint64_t x64_registers_written(CodegenContext *e)
{
    X64LoweringContext *context = e->x64_context;
    uint64_t written = 0;

    for (const auto &entry :
         common::vspan(context->records, context->record_count)) {
        const Record *i = &entry;

        if (i->opcode == X64OpRaw) {
            written |= x64w_textregs(e->raw.p + i->offset, i->reference);
            continue;
        }
        const RecordEffects f = x64_record_effects(e, i);
        if ((f.flags & RecordEffectCall) &&
            (i->opcode == X64OpCall || i->opcode == X64OpCallr) &&
            i->shift == X64CalleeMicrosoft)
            continue; /* a Microsoft callee keeps them all */
        written |= f.defines;
    }
    return written;
}

/* the callee-saved registers (of the function's convention) the body writes: the Windows
   prologue saves them */
static uint64_t x64w_saves(CodegenContext *e)
{
    X64LoweringContext *context = e->x64_context;
    uint64_t def = context->csmask | x64_registers_written(e);

    if (e->walk_state->frame_alignment > 16)
        def |= XW_BIT(R12); /* the realigned frame base */
    if (x64_target_has_no_simd(e))
        def &= 0xffff; /* (a callee writes no vector register either) */
    return def & (context->msfn ? XW_MS_CS : XW_SYSV_CS);
}

/* the save area's size: the XMM registers first (16-aligned), then the GPRs */
static int64_t x64w_area(uint64_t saves)
{
    int nx = std::popcount(saves >> Xmm0), ng = std::popcount(saves & 0xffff);

    return (16 * nx + 8 * ng + 15) & ~static_cast<int64_t>(15);
}

/*
 * The prologue in the shape the Windows unwinder decodes: push rbp; one allocation for the save
 * area; the saves (mov, movaps); rbp = the entry's frame base (rsp + the area: .seh_setframe's
 * offset is at most 240, which the area never exceeds); .seh_endprologue.  The locals and any
 * realignment come after, in the body, where rbp is the frame register the unwinder reads.
 * Without seh (an ms_abi function on another OS) the same code without the directives.
 */
static void x64w_prologue(CodegenContext *e, common::Buffer *b, uint32_t s,
                          uint64_t saves, int64_t frame, uint32_t a)
{
    cc::Unit *c = e->compile_context;
    bool win = target_is_win64(c),
         seh = win && !c->o->no_seh; /* (seh: the unwind directives) */
    int64_t s_value = e->x64_context->wsave, off = 0;

    (void)s;
    const char *selected = nullptr;
    if (seh) {
        selected = "\tpushq\t%rbp\n\t.seh_pushreg %rbp\n";
    } else {
        selected = "\tpushq\t%rbp\n";
    }
    common::vtext_string_append(b, selected);
    if (s_value) {
        common::buffer_format_append(b, "\tsubq\t$%lld, %%rsp\n",
                                     static_cast<long long>(s_value));
        if (seh)
            common::buffer_format_append(b, "\t.seh_stackalloc %lld\n",
                                         static_cast<long long>(s_value));
        for (int r = Xmm0; r <= Xmm15; r++)
            if (saves & XW_BIT(r)) {
                common::buffer_format_append(
                    b, "\tmovaps\t%%xmm%d, %lld(%%rsp)\n", r - Xmm0,
                    static_cast<long long>(off));
                if (seh)
                    common::buffer_format_append(
                        b, "\t.seh_savexmm %%xmm%d, %lld\n", r - Xmm0,
                        static_cast<long long>(off));
                off += 16;
            }
        for (int r = 0; r < 16; r++)
            if (saves & XW_BIT(r)) {
                common::buffer_format_append(b, "\tmovq\t%%%s, %lld(%%rsp)\n",
                                             x64_register_names_64[r],
                                             static_cast<long long>(off));
                if (seh)
                    common::buffer_format_append(
                        b, "\t.seh_savereg %%%s, %lld\n",
                        x64_register_names_64[r], static_cast<long long>(off));
                off += 8;
            }
        common::buffer_format_append(b, "\tleaq\t%lld(%%rsp), %%rbp\n",
                                     static_cast<long long>(s_value));
    } else {
        common::vtext_string_append(b, "\tmovq\t%rsp, %rbp\n");
    }
    if (seh)
        common::buffer_format_append(
            b, "\t.seh_setframe %%rbp, %lld\n\t.seh_endprologue\n",
            static_cast<long long>(s_value));
    if (a > 16) {
        common::buffer_format_append(
            b, "\tandq\t$%lld, %%rsp\n\tmovq\t%%rsp, %%r12\n",
            -static_cast<long long>(a));
    }
    if (win && frame >= 4096) {
        /* a page or more: committed a page at a time (clang's sequence) */
        if (frame > UINT32_MAX)
            common::buffer_format_append(b, "\tmovabsq\t$%lld, %%rax\n",
                                         static_cast<long long>(frame));
        else
            common::buffer_format_append(b, "\tmovl\t$%lld, %%eax\n",
                                         static_cast<long long>(frame));
        /* MinGW's libgcc has ___chkstk_ms, MSVC's runtime __chkstk: one convention */
        const char *chkstk = "___chkstk_ms";
        if (e->unit->options->microsoft_abi)
            chkstk = "__chkstk";
        common::buffer_format_append(b, "\tcallq\t%s\n\tsubq\t%%rax, %%rsp\n",
                                     chkstk);
    } else if (frame > INT32_MAX) {
        common::buffer_format_append(
            b, "\tmovabsq\t$%lld, %%r11\n\tsubq\t%%r11, %%rsp\n",
            static_cast<long long>(frame));
    } else if (frame) {
        common::buffer_format_append(b, "\tsubq\t$%lld, %%rsp\n",
                                     static_cast<long long>(frame));
    }
}

/* the saved registers back, then the epilogue the unwinder recognizes: lea rsp from rbp, pop */
static void x64w_epilogue(CodegenContext *e, common::Buffer *b, uint64_t saves,
                          bool aftercall)
{
    bool seh =
        target_is_win64(e->compile_context) && !e->compile_context->o->no_seh;
    int64_t s = e->x64_context->wsave, off = 0;

    for (int r = Xmm0; r <= Xmm15; r++)
        if (saves & XW_BIT(r)) {
            common::buffer_format_append(b, "\tmovaps\t%lld(%%rbp), %%xmm%d\n",
                                         static_cast<long long>(off - s),
                                         r - Xmm0);
            off += 16;
        }
    for (int r = 0; r < 16; r++)
        if (saves & XW_BIT(r)) {
            common::buffer_format_append(b, "\tmovq\t%lld(%%rbp), %%%s\n",
                                         static_cast<long long>(off - s),
                                         x64_register_names_64[r]);
            off += 8;
        }
    if (seh && !saves && aftercall)
        common::vtext_string_append(
            b,
            "\tnop\n"); /* (a return address is never an epilogue's first instruction, as LLVM) */
    const char *selected = nullptr;
    if (seh) {
        selected = "\t.seh_startepilogue\n\tleaq\t0(%rbp), "
                   "%rsp\n\tpopq\t%rbp\n\t.seh_endepilogue\n";
    } else {
        selected = "\tleaq\t0(%rbp), %rsp\n\tpopq\t%rbp\n";
    }
    common::vtext_string_append(b, selected);
}

/* the function's jump tables (a label, then X64OpJte words) among the read-only data, as clang and GCC:
   what decodes .text (Windows' unwinder, BOLT, objtool) would read a table there as instructions */
static void x64_jump_tables_append(CodegenContext *e, common::Buffer *b,
                                   uint32_t s)
{
    X64LoweringContext *context = e->x64_context;
    bool any = false;

    for (uint32_t k = 0; k < context->record_count; k++) {
        const Record *i = &context->records[k];

        if (i->opcode == X64OpLabel && k + 1 < context->record_count &&
            context->records[k + 1].opcode == X64OpJte) {
            if (!any)
                codegen_jump_table_section_append(e->compile_context, b, s);
            any = true;
            common::vtext_string_append(b, "\t.p2align\t2\n");
            x64_label_name_append(b, s, i->label);
            common::vtext_string_append(b, ":\n");
        } else if (i->opcode == X64OpJte) {
            common::vtext_string_append(b, "\t.long\t");
            x64_label_name_append(b, s, i->label);
            common::vtext_char_append(b, '-');
            x64_label_name_append(b, s, i->reference);
            common::vtext_char_append(b, '\n');
        }
    }
    if (any)
        common::vtext_string_append(b, "\t.popsection\n");
}

/* Windows: the pointer a symbol is reached through (__imp_NAME, .refptr.NAME; the tail emits the
   .refptr. stubs this marks) */
static void x64w_indirect(CodegenContext *e, common::Buffer *b,
                          uint32_t reference)
{
    cc::Unit *c = e->compile_context;
    uint32_t s = codegen_symbol_canonical(c, reference_index(reference));

    const char *prefix = ".refptr.";
    if (sym_win64_indirect(c, reference) == Win64Imp) {
        prefix = "__imp_";
    } else if (e->unit->refptr &&
               !std::atomic_load_explicit(&e->unit->refptr[s],
                                          std::memory_order_relaxed)) {
        std::atomic_store_explicit(&e->unit->refptr[s], 1,
                                   std::memory_order_relaxed);
    }
    codegen_symbol_name_append(c, b, s, prefix);
}

/* R12 first keeps its incoming value at -8(%rbp), as for normal realignment. */
static std::array<const int, 14> x64_interrupt_saved_registers = {
    R12, Rax, Rcx, Rdx, Rbx, Rsi, Rdi, R8, R9, R10, R11, R13, R14, R15};

/* (an AVX function's go through the text, which is rewritten) */
static bool x64_record_uses_xmm(const Record *i)
{
    bool uses = false;
    for (uint8_t r : i->registers)
        uses = uses || (r != X64RegisterNone && x64_register_is_xmm(r));
    return uses;
}

/* preserve_all: vector register r to or from its frame slot */
static void x64_vector_save_append(CodegenContext *e, common::Buffer *b, int r,
                                   bool load)
{
    X64LoweringContext *context = e->x64_context;
    int64_t off = context->vector_save_slots[r];
    int base = Rbp;

    if (e->walk_state->frame_alignment > 16)
        base = R12;
    if (context->stack_pointer_frame) {
        base = Rsp;
        off += context->frame_size - 8;
    }
    const char *move = "movups", *bank = "xmm";

    if (context->vector_save_bytes == 32)
        move = "vmovups", bank = "ymm";
    common::buffer_format_append(b, "\t%s\t", move);
    if (!load)
        common::buffer_format_append(b, "%%%s%d, ", bank, r);
    common::buffer_format_append(b, "%lld(%%", static_cast<long long>(off));
    common::vtext_string_append(b, x64_register_names_64[base]);
    common::vtext_char_append(b, ')');
    if (load)
        common::buffer_format_append(b, ", %%%s%d", bank, r);
    common::vtext_char_append(b, '\n');
}

/* the end of a frame, in two parts: the stack protector's check and the callee-saved registers
   back, then the frame given up (not Windows' frame, x64w_epilogue) */
static void x64_epilogue_restores_append(CodegenContext *e, common::Buffer *b,
                                         uint32_t s, bool cfi)
{
    X64LoweringContext *context = e->x64_context;

    if (e->walk_state->stack_pointer_needed) {
        /* the canary's address: from r12 in a realigned frame */
        int64_t canary = e->walk_state->canary;
        const char *base = "%r12";

        if (e->walk_state->frame_alignment <= 16) {
            canary -= context->wsave;
            base = "%rbp";
        }
        x64_stack_guard_append(e, b);
        common::buffer_format_append(
            b, "\tcmpq\t%lld(%s), %%r11\n\tjne\t.Lspfail%u\n",
            static_cast<long long>(canary), base, s);
    }
    for (int r = 0; r < 16; r++)
        if (context->vector_save_slots[r]) {
            x64_vector_save_append(e, b, r, true);
            if (cfi)
                common::buffer_format_append(b, "\t.cfi_same_value %%xmm%d\n",
                                             r);
        }
    for (int r = 0; r < 16; r++)
        if (context->callee_save_slots[r]) {
            x64_callee_save_access_append(e, b, r, true);
            if (cfi)
                common::buffer_format_append(b, "\t.cfi_same_value %%%s\n",
                                             x64_register_names_64[r]);
        }
}

/* the bytes of a frame from rsp that its pushes made */
static int64_t x64_pushed_bytes(const X64LoweringContext *context)
{
    return int64_t{8} * std::popcount(context->pushed_registers);
}

/* the end of a frame from rsp: rsp raised, the pushed registers back.  Eight bytes are a pop into
   rcx, a byte for four, where nothing is in it: not the result, nor an argument of a tail call */
static void x64_pushed_frame_leave_append(const X64LoweringContext *context,
                                          common::Buffer *b, int64_t frame,
                                          bool cfi, bool is_tail_call)
{
    int64_t left = x64_pushed_bytes(context);
    const int64_t room = frame - left;
    const bool has_rcx = !is_tail_call && !context->callee_save_slots[Rcx] &&
                         !(context->result_registers >> Rcx & 1);

    if (room == 8 && has_rcx)
        common::vtext_string_append(b, "\tpopq\t%rcx\n");
    else if (room)
        common::buffer_format_append(b, "\taddq\t$%lld, %%rsp\n",
                                     static_cast<long long>(room));
    if (cfi && room)
        common::buffer_format_append(b, "\t.cfi_def_cfa_offset %lld\n",
                                     static_cast<long long>(left + 8));
    for (int r = 15; r >= 0; r--) {
        if (!(context->pushed_registers >> r & 1))
            continue;
        common::buffer_format_append(b, "\tpopq\t%%%s\n",
                                     x64_register_names_64[r]);
        left -= 8;
        if (cfi)
            common::buffer_format_append(b, "\t.cfi_def_cfa_offset %lld\n",
                                         static_cast<long long>(left + 8));
    }
}

static void x64_epilogue_leave_append(CodegenContext *e, common::Buffer *b,
                                      int64_t frame, bool cfi,
                                      bool is_tail_call)
{
    X64LoweringContext *context = e->x64_context;

    if (e->walk_state->frame_alignment > 16) {
        common::vtext_string_append(b, "\tmovq\t-8(%rbp), %r12\n");
        if (cfi)
            common::vtext_string_append(b, "\t.cfi_same_value %r12\n");
    }
    if (context->stack_pointer_frame) {
        x64_pushed_frame_leave_append(context, b, frame, cfi, is_tail_call);
    } else if (!context->frame_free) {
        if (!context->red_zone) /* (rsp is where the push of rbp left it) */
            common::vtext_string_append(b, "\tmovq\t%rbp, %rsp\n");
        common::vtext_string_append(
            b,
            cfi ? "\tpopq\t%rbp\n\t.cfi_def_cfa %rsp, 8\n" : "\tpopq\t%rbp\n");
    }
}

/* whether the epilogue changes the unwind table's rows: a function without a frame has the caller's
   all the way */
static bool x64_epilogue_has_rows(const CodegenContext *e, int64_t frame)
{
    const X64LoweringContext *context = e->x64_context;

    if (e->walk_state->frame_alignment > 16 ||
        (context->stack_pointer_frame ? frame != 0 : !context->frame_free))
        return true;
    for (int r = 0; r < 16; r++)
        if (context->vector_save_slots[r] || context->callee_save_slots[r])
            return true;
    return false;
}

/* musttail (X64_OP_TAILCALL): the epilogue in the body, then the jump; the frame's rows in the
   unwind table are kept aside for what follows (`keeps_rows`) */
static void x64_tail_call_append(CodegenContext *e, common::Buffer *b,
                                 const Record *i, uint32_t s, int64_t frame,
                                 bool cfi, bool keeps_rows, uint64_t wsaves,
                                 bool framed)
{
    cc::Unit *c = e->compile_context;

    /* (in front of the save point: the jump alone) */
    keeps_rows = keeps_rows && framed;
    if (keeps_rows)
        common::vtext_string_append(b, "\t.cfi_remember_state\n");
    if (framed)
        x64_epilogue_restores_append(e, b, s, cfi);
    if (e->x64_context->winframe) {
        /* Windows: the epilogue the unwinder recognizes, then the jump (as clang) */
        if (!e->x64_context->frame_free)
            x64w_epilogue(e, b, wsaves, true);
        if (!i->condition && codegen_symbol_needs_got(c, i->reference)) {
            common::vtext_string_append(b, "\tjmpq\t*");
            x64w_indirect(e, b, i->reference);
            common::vtext_string_append(b, "(%rip)");
            return;
        }
    } else if (framed)
        x64_epilogue_leave_append(e, b, frame, cfi, true);
    if (i->condition == 2) {
        common::vtext_string_append(b, "\tjmpq\t*");
        x64_memory_operand_append(e, b, i);
    } else if (i->condition && (e->unit->options->xcf & 4)) {
        /* -mretpoline-external-thunk */
        common::vtext_string_append(b, "\tjmp\t__x86_indirect_thunk_");
        common::vtext_string_append(b, x64_register_names_64[i->registers[1]]);
    } else if (i->condition) {
        common::vtext_string_append(b, "\tjmpq\t*");
        x64_register_name_append(b, i->registers[1], 8);
    } else {
        common::vtext_string_append(b, "\tjmp\t");
        codegen_code_reference_append(c, b, i->reference);
        if (c->o->pic &&
            (reference_kind(i->reference) == CodegenReferenceName ||
             codegen_symbol_needs_got(c, i->reference)))
            common::vtext_string_append(b, "@PLT");
    }
    if (keeps_rows)
        common::vtext_string_append(b, "\n\t.cfi_restore_state");
}

/* the return instruction, or the jump to the kernel's thunk that is one */
static void x64_return_append(const CodegenContext *e, common::Buffer *b)
{
    if (!(e->unit->options->xcf & 2)) {
        common::vtext_string_append(b, "\tretq");
        return;
    }
    if (e->unit->options->xcf & 8)
        common::vtext_string_append(b, "\tcs\n");
    common::vtext_string_append(b, "\tjmp\t__x86_return_thunk");
}

/* X64OpReturn: the epilogue in the body; the frame's rows are kept aside for the cold blocks */
static void x64_return_in_body_append(CodegenContext *e, common::Buffer *b,
                                      uint32_t s, int64_t frame, bool cfi,
                                      bool keeps_rows)
{
    if (keeps_rows)
        common::vtext_string_append(b, "\t.cfi_remember_state\n");
    x64_epilogue_restores_append(e, b, s, cfi);
    x64_epilogue_leave_append(e, b, frame, cfi, false);
    x64_return_append(e, b);
    if (keeps_rows)
        common::vtext_string_append(b, "\n\t.cfi_restore_state");
}

/* what a jump to the epilogue does as well itself: Return where that is the return alone, Pops where it only takes back
   what was pushed (up to seven registers, 15 bytes) */
enum class ShortEpilogue : uint8_t { None, Return, Pops };

static ShortEpilogue x64_epilogue_short(const CodegenContext *e, int64_t frame)
{
    const X64LoweringContext *context = e->x64_context;

    if (context->winframe || context->interrupt || x64_tail_ref(e) ||
        e->walk_state->stack_pointer_needed ||
        e->walk_state->frame_alignment > 16 ||
        (!context->stack_pointer_frame && !context->frame_free))
        return ShortEpilogue::None;
    for (int r = 0; r < 16; r++)
        if (context->vector_save_slots[r] || context->callee_save_slots[r])
            return ShortEpilogue::None;
    /* (the hidden result pointer goes to rax there) */
    uint32_t k = 0;
    while (k < context->record_count &&
           (context->records[k].opcode != X64OpLabel ||
            context->records[k].label != context->return_label))
        k++;
    while (k < context->record_count &&
           (context->records[k].opcode == X64OpLabel ||
            context->records[k].opcode == X64OpBarrier))
        k++;
    if (k < context->record_count && context->records[k].opcode != X64OpReturn)
        return ShortEpilogue::None;
    return context->stack_pointer_frame && frame ? ShortEpilogue::Pops
                                                 : ShortEpilogue::Return;
}

/* The jumps to an epilogue that is the return alone are returns, those to a label that stands with the return label (of a
   block nothing was left of) too.  (In the records: an object is made from them without this text.)  One of pops is made
   in place of the jumps in front of it alone: behind it stands what seldom runs.  5% of the taken jumps of CPython's json
   went to one; its text is 0.9% larger for it and its unwind tables 21% */
static void x64_returns_at_jumps(X64LoweringContext *context,
                                 ShortEpilogue epilogue)
{
    uint32_t first = 0;

    while (first < context->record_count &&
           (context->records[first].opcode != X64OpLabel ||
            context->records[first].label != context->return_label))
        first++;
    uint32_t end = first;
    while (first && context->records[first - 1].opcode == X64OpLabel)
        first--;
    while (end < context->record_count &&
           context->records[end].opcode == X64OpLabel)
        end++;
    uint32_t looked_at = context->record_count;
    if (epilogue == ShortEpilogue::Pops)
        looked_at = first;
    for (Record &jump : common::vspan(context->records, looked_at)) {
        if (jump.opcode != X64OpJmp)
            continue;
        bool returns = jump.label == context->return_label;
        for (uint32_t k = first; k < end && !returns; k++)
            returns = context->records[k].label == jump.label;
        if (!returns)
            continue;
        jump.opcode = X64OpReturn;
        jump.condition = epilogue == ShortEpilogue::Return;
    }
}

/* whether control reaches the epilogue at the function's end: not when it stands in the body, nor
   when the last record is a tail call's jump and nothing jumps to the return label */
static bool x64_end_is_reached(const CodegenContext *e)
{
    const X64LoweringContext *context = e->x64_context;
    uint32_t last = context->record_count;

    if (context->returns_in_body || context->frame_ends)
        return false;
    if (context->winframe || context->interrupt)
        return true;
    while (last && context->records[last - 1].opcode == X64OpLabel) {
        last--;
        if (context->records[last].label != context->return_label)
            return true;
    }
    if (!last || context->records[last - 1].opcode != X64OpTailcall)
        return true;
    for (uint32_t k = 0; k < last; k++) {
        const Record *i = &context->records[k];

        /* (an immediate is where another record has its label) */
        if (i->label == context->return_label && i->opcode != X64OpMovi)
            return true;
    }
    return false;
}

/* whether code that has the frame follows record k, a return or a tail call; `at_entry`: all code has it */
static bool x64_frame_goes_on(const CodegenContext *e, uint32_t k,
                              bool end_reached, bool at_entry)
{
    const X64LoweringContext *context = e->x64_context;

    if (end_reached || e->walk_state->stack_pointer_needed)
        return true;
    for (k++; k < context->record_count; k++)
        if (context->records[k].opcode != X64OpLabel)
            return at_entry || context->records[k].opcode != X64OpFrameless;
    return false;
}

/* the frame made: rsp lowered, the canary and the callee-saved registers stored, their rows */
static void x64_frame_make_append(CodegenContext *e, common::Buffer *b,
                                  int64_t frame, uint32_t a, bool cfi)
{
    X64LoweringContext *context = e->x64_context;

    int64_t pushed = 0;
    for (int r = 0; r < 16; r++) {
        if (!(context->pushed_registers >> r & 1))
            continue;
        common::buffer_format_append(b, "\tpushq\t%%%s\n",
                                     x64_register_names_64[r]);
        pushed += 8;
        if (cfi)
            common::buffer_format_append(
                b, "\t.cfi_def_cfa_offset %lld\n\t.cfi_offset %%%s, %lld\n",
                static_cast<long long>(pushed) + 8, x64_register_names_64[r],
                -static_cast<long long>(pushed) - 8);
    }
    frame -= pushed;
    if (context->winframe && !context->interrupt) {
        /* (x64w_prologue) */
    } else if (frame == 8 && context->stack_pointer_frame) {
        common::vtext_string_append(b, "\tpushq\t%rax\n");
    } else if (frame > INT32_MAX) {
        common::vtext_string_append(b, "\tmovabsq\t$");
        common::vtext_signed_append(b, frame);
        common::vtext_string_append(b, ", %r11\n\tsubq\t%r11, %rsp\n");
    } else if (frame) {
        common::vtext_string_append(b, "\tsubq\t$");
        common::vtext_signed_append(b, frame);
        common::vtext_string_append(b, ", %rsp\n");
    }
    if (cfi && context->stack_pointer_frame && frame)
        common::buffer_format_append(b, "\t.cfi_def_cfa_offset %lld\n",
                                     static_cast<long long>(frame + pushed) +
                                         8);
    if (e->walk_state->stack_pointer_needed) {
        /* -fstack-protector: the guard into the canary slot (r11: no argument lives there) */
        x64_stack_guard_append(e, b);
        const char *selected_4 = nullptr;
        if (a > 16) {
            selected_4 = "%r12";
        } else {
            selected_4 = "%rbp";
        }
        common::buffer_format_append(
            b, "\tmovq\t%%r11, %lld(%s)\n",
            static_cast<long long>(e->walk_state->canary -
                                   (a > 16 ? 0 : context->wsave)),
            selected_4);
    }
    for (int r = 0; r < 16; r++)
        if (context->callee_save_slots[r]) {
            x64_callee_save_access_append(e, b, r, false);
            if (cfi) {
                if (a > 16)
                    x64_callee_save_cfi_append(b, r,
                                               context->callee_save_slots[r]);
                else
                    common::buffer_format_append(
                        b, "\t.cfi_offset %%%s, %lld\n",
                        x64_register_names_64[r],
                        static_cast<long long>(context->callee_save_slots[r] -
                                               16));
            }
        }
    for (int r = 0; r < 16; r++)
        if (context->vector_save_slots[r]) {
            x64_vector_save_append(e, b, r, false);
            if (cfi) {
                if (a > 16)
                    x64_callee_save_cfi_append(b, 17 + r,
                                               context->vector_save_slots[r]);
                else
                    common::buffer_format_append(
                        b, "\t.cfi_offset %%xmm%d, %lld\n", r,
                        static_cast<long long>(context->vector_save_slots[r] -
                                               16));
            }
        }
}

/* whether the frame is made at the X64OpPrologue in the body: what runs in front of it, and behind
   the X64OpFrameless, uses no frame and no register it saves (a record that needed a temporary, or an allocation that had no
   other register).  Else it is made at the entry, and the returns in front have the epilogue */
static bool x64_frame_is_made_later(CodegenContext *e)
{
    X64LoweringContext *context = e->x64_context;
    uint64_t kept = 0;
    for (int r : {Rbx, Rbp, Rsp, R12, R13, R14, R15})
        kept |= uint64_t{1} << r;
    if (context->preserves_none)
        kept &= ~uint64_t{X64_PRESERVE_NONE_WRITTEN};
    static constexpr auto names = std::to_array<std::string_view>(
        {"%rbx", "%ebx", "%bx", "%bl", "%bh", "%rbp", "%ebp", "%bp", "%bpl",
         "%rsp", "%r12", "%r13", "%r14", "%r15", "\001"});
    uint32_t made = 0;

    while (made < context->record_count &&
           context->records[made].opcode != X64OpPrologue)
        made++;
    if (made == context->record_count)
        return false;
    bool later = true, saves = false, framed = false;
    for (uint32_t k = 0; k < context->record_count && later; k++) {
        const Record *i = &context->records[k];
        if (i->opcode == X64OpPrologue || i->opcode == X64OpFrameless)
            framed = i->opcode == X64OpPrologue;
        if (framed || i->opcode == X64OpFrameless)
            continue;
        const RecordEffects f = x64_record_effects(e, i);

        /* (a call that saves registers itself, below rsp) */
        if (i->opcode == X64OpAdjsp) {
            saves = i->condition == X64AdjustSaves;
            continue;
        }
        if (saves &&
            (i->opcode == X64OpCall || i->registers[1] == Rsp ||
             (i->opcode == X64OpCallr && !(kept >> i->registers[1] & 1))))
            continue;
        /* (a jump to another function: it has no epilogue there) */
        if (i->opcode == X64OpTailcall)
            continue;
        if (i->opcode != X64OpRaw) {
            uint64_t touched = f.used | f.defines;
            /* (an argument on the stack is above the frame, made or not) */
            if (i->opcode == X64OpLd && i->registers[1] == X64RegisterFrame &&
                i->offset > 0 && !(kept >> i->registers[0] & 1))
                touched = 0;
            later = !(touched & kept);
            continue;
        }
        const std::string_view text(e->raw.p + i->offset, i->reference);
        for (std::string_view name : names)
            later = later && !text.contains(name);
    }
    /* (behind the prologue the condition is 0 already) */
    for (uint32_t k = 0; k < context->record_count && !later; k++)
        if (context->records[k].opcode == X64OpReturn)
            context->records[k].condition = 0;
    return later;
}

/* X64OpAdjsp: rsp moved, for the arguments of a call or for the registers one saves itself */
static void x64_stack_adjust_append(CodegenContext *e, common::Buffer *b,
                                    const Record *i, bool cfi)
{
    X64LoweringContext *context = e->x64_context;
    int64_t bytes = i->immediate;

    /* (a call without a frame, or in one of no calls: only here it is known what aligns rsp) */
    if (i->condition &&
        (context->frame_size + 8 + (bytes < 0 ? -bytes : bytes)) % 16)
        bytes += bytes < 0 || i->condition == X64AdjustSaves ? -8 : 8;
    if (!bytes)
        return;
    common::vtext_string_append(b, bytes < 0 ? "\tsubq\t$" : "\taddq\t$");
    common::vtext_signed_append(b, bytes < 0 ? -bytes : bytes);
    common::vtext_string_append(b, ", %rsp");
    if (!context->stack_pointer_frame)
        return;
    context->stack_pointer_delta += bytes;
    /* (the offset itself, not .cfi_adjust_cfa_offset: that one counts from the last offset
       written, which .cfi_restore_state does not bring back) */
    if (cfi)
        common::buffer_format_append(
            b, "\n\t.cfi_def_cfa_offset %lld",
            static_cast<long long>(context->frame_size + 8 -
                                   context->stack_pointer_delta));
}

void x64_function_print(CodegenContext *e, common::Buffer *b, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    X64LoweringContext *context = e->x64_context;
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static constexpr auto alu =
        common::indexed_table<const char *, (X64OpNot) + 1>(
            {{X64OpAdd, "add"},  {X64OpSub, "sub"},  {X64OpAnd, "and"},
             {X64OpOr, "or"},    {X64OpXor, "xor"},  {X64OpImul, "imul"},
             {X64OpAdc, "adc"},  {X64OpSbb, "sbb"},  {X64OpAddi, "add"},
             {X64OpSubi, "sub"}, {X64OpAndi, "and"}, {X64OpOri, "or"},
             {X64OpXori, "xor"}, {X64OpShli, "shl"}, {X64OpShri, "shr"},
             {X64OpSari, "sar"}, {X64OpShl, "shl"},  {X64OpShr, "shr"},
             {X64OpSar, "sar"},  {X64OpRoli, "rol"}, {X64OpNeg, "neg"},
             {X64OpNot, "not"}});
    int64_t frame =
        (e->walk_state->frame_offset + 15) & ~static_cast<int64_t>(15);
    uint32_t a = e->walk_state->frame_alignment;
    /* (a realigned frame keeps the stack pointer aligned as much below it:
       a call's 32- or 64-byte aligned stack arguments) */
    if (a > 16)
        frame = common::align_up_power(frame, a);
    bool uintr = x86_feature_has(cc::x86_features_get(c, s), X86_FEATURE_UINTR);
    bool cfi =
        e->unit->options->cfi &&
        !context
             ->winframe; /* unwind tables: .cfi_* as clang writes them (Windows: .seh_*) */
    uint32_t dj = 0; /* -g: the next row */
    uint32_t tail = x64_tail_ref(e);
    size_t objitem = codegen_item_open(e, CodegenItemText);
    bool objcode = false;
    if (context->stack_pointer_frame) {
        const int64_t pushed = x64_pushed_bytes(context);
        const int64_t reserved =
            std::max<int64_t>(int64_t{8} * context->push_room - 8, 0);

        if (!e->has_calls && e->walk_state->frame_offset == reserved)
            frame =
                pushed; /* (nothing else in it, and no one to align it for) */
        else
            frame += 8;
    }
    codegen_frame_size_note(e, s, static_cast<uint64_t>(frame));
    context->red_zone = codegen::x64_frame_in_red_zone(e, frame);
    if (context->red_zone)
        frame = 0; /* (rbp-relative slots: below rsp, which stays put) */
    context->frame_size = frame;
    context->stack_pointer_delta = 0;
    ShortEpilogue epilogue = ShortEpilogue::None;
    if (e->unit->options->opt >= 1 && !e->unit->cleanups_disabled)
        epilogue = x64_epilogue_short(e, frame);
    if (epilogue == ShortEpilogue::Pops &&
        (e->unit->options->opt < 2 || e->unit->options->for_size))
        epilogue = ShortEpilogue::None;
    uint64_t wsaves = 0; /* the Windows frame's saved registers */
    bool seh = false, aftercall = false;
    context->wsave = 0;
    if (context->winframe && !context->interrupt) {
        if (context->stack_pointer_frame)
            codegen_fatal_report(e, e->current_location,
                                 "internal error: x86-64: a Windows frame "
                                 "without a frame pointer");
        wsaves = x64w_saves(e);
        if (wsaves)
            context->frame_free = false;
        context->wsave = x64w_area(wsaves);
        seh = target_is_win64(c) && !context->frame_free && !c->o->no_seh;
    }
    /* -g: the locals' offsets as x64_memory_operand_append writes them (DWARF registers r12 of a
       realigned frame, else rbp) */
    e->debug_record_is_empty = [](const CodegenContext *x, uint32_t k) {
        return x->x64_context->records[k].opcode == X64OpLabel;
    };
    if (!context->stack_pointer_frame && a > 16)
        codegen_debug_frame_store(e, s, 12, 0, 6);
    else if (!context->stack_pointer_frame)
        codegen_debug_frame_store(e, s, 6, -context->wsave, 0);
    else if (c->o->opt && c->o->cfi)
        /* (a frame from rsp, which outgoing arguments move: from the CFA; a slot at
           rsp + offset + frame - 8 is CFA - 16 + offset) */
        codegen_debug_frame_store(e, s, CODEGEN_DEBUG_CFA_FRAME_BASE, -16, 0);
    else if (
        c->o->opt) /* (the variables' registers and constants: no frame base) */
        codegen_debug_frame_store(e, s, CODEGEN_DEBUG_NO_FRAME_BASE, 0, 0);
    if (seh) {
        common::vtext_string_append(b, ".seh_proc ");
        codegen_symbol_name_append(c, b, s);
        common::vtext_char_append(b, '\n');
    }

    if (e->unit->options->debug) [[unlikely]] {
        /* the function's own line (its body's '{', column 0), as clang */
        uint32_t f = 0, l = 0, cl = 0;

        uint32_t selected = 0;
        selected = SymbolInfo::of(c, s, false).body_location(c);
        if (codegen_debug_location_get(e, selected, &f, &l, &cl))
            common::buffer_format_append(b, "\t.loc\t%u %u 0\n", f, l);
    }
    if (cfi)
        common::vtext_string_append(b, "\t.cfi_startproc\n");
    /* [ext:microsoft] a function with landing pads: its handler and the call-site table's RVA */
    bool ms_eh = seh && c->o->ms_eh && x64_eh_wanted(e);
    if (ms_eh)
        common::vtext_string_append(
            b, "\t.seh_handler\t__vccxx_handler, @unwind, @except\n");
    if ((cfi || ms_eh) && x64_eh_wanted(e))
        e->walk_state->eh_seen =
            static_cast<uint8_t *>(calloc(e->walk_state->eh_marks + 1, 1));
    if (cfi &&
        x64_eh_wanted(
            e)) /* (C++: its exception table, the personality routine's) */
        common::buffer_format_append(
            b,
            "\t.cfi_personality 155, "
            ".Lvcc_personality\n\t.cfi_lsda 27, .Lvcclsda%u\n",
            e->walk_state->function_symbol);
    if (e->unit->options->xcf & 1)
        common::vtext_string_append(b, "\tendbr64\n");
    for (int k = e->unit->options->pfe_m; k < e->unit->options->pfe_n; k++)
        common::vtext_string_append(b, "\tnop\n");
    if (context->interrupt) {
        int cfa = 0;
        if (context->interrupt == 2) {
            cfa = 24;
        } else {
            cfa = 16;
        }
        if (cfi) {
            common::vtext_string_append(b, "\t.cfi_signal_frame\n");
            int selected_2 = 0;
            if (uintr) {
                selected_2 = 8;
            } else {
                selected_2 = 16;
            }
            common::buffer_format_append(
                b, "\t.cfi_def_cfa %%rsp, %d\n\t.cfi_offset %%rsp, %d\n",
                cfa - 8, selected_2);
        }
        common::vtext_string_append(b, "\tpushq\t%rbp\n\tmovq\t%rsp, %rbp\n");
        if (cfi) {
            common::buffer_format_append(
                b, "\t.cfi_def_cfa %%rbp, %d\n\t.cfi_offset %%rbp, %d\n", cfa,
                -cfa);
            int selected_3 = 0;
            if (uintr) {
                selected_3 = 8;
            } else {
                selected_3 = 16;
            }
            common::buffer_format_append(b, "\t.cfi_offset %%rsp, %d\n",
                                         selected_3);
        }
        int off = 0;
        for (int r : x64_interrupt_saved_registers) {
            common::buffer_format_append(b, "\tpushq\t%%%s\n",
                                         x64_register_names_64[r]);
            off -= 8;
            if (cfi)
                common::buffer_format_append(b, "\t.cfi_offset %%%s, %d\n",
                                             x64_register_names_64[r],
                                             off - cfa);
        }
        common::buffer_format_append(b, "\tandq\t$-%u, %%rsp\n", a);
        if (!x64_target_has_no_simd(e)) {
            /* Keep the complete legacy FP state, including a possibly full x87
			   stack, MXCSR and all sixteen XMM registers. Reserve a multiple
			   of the local frame alignment so R12 stays suitably aligned. */
            uint32_t fpframe = 0;
            if (a > 512) {
                fpframe = a;
            } else {
                fpframe = 512;
            }
            common::buffer_format_append(b, "\tsubq\t$%u, %%rsp\n", fpframe);
            common::vtext_string_append(
                b, "\t.byte 0x48, 0x0f, 0xae, 0x04, 0x24 # "
                   "fxsave64 (%rsp)\n\tfninit\n\tfldcw\t(%rsp)\n");
        }
        common::vtext_string_append(b, "\tmovq\t%rsp, %r12\n\tcld\n");
        if (cfi && !x64_target_has_no_simd(e))
            for (int k = 0; k < 16; k++)
                x64_callee_save_cfi_append(b, 17 + k, 160 + 16 * k);
    } else if (context->winframe) {
        if (!context->frame_free)
            x64w_prologue(e, b, s, wsaves, frame, a);
    } else {
        if (!context->frame_free && !context->stack_pointer_frame)
            common::vtext_string_append(
                b, cfi ? "\tpushq\t%rbp\n\t.cfi_def_cfa_offset "
                         "16\n\t.cfi_offset %rbp, -16\n"
                         "\tmovq\t%rsp, %rbp\n\t.cfi_def_cfa_register %rbp\n"
                       : "\tpushq\t%rbp\n\tmovq\t%rsp, %rbp\n");
        if (a > 16) {
            common::vtext_string_append(b, "\tpushq\t%r12\n");
            if (cfi)
                common::vtext_string_append(b, "\t.cfi_offset %r12, -24\n");
            common::vtext_string_append(b, "\tandq\t$");
            common::vtext_signed_append(b, -static_cast<int64_t>(a));
            common::vtext_string_append(b, ", %rsp\n\tmovq\t%rsp, %r12\n");
        }
    }
    const bool at_entry = !x64_frame_is_made_later(e);
    if (at_entry)
        x64_frame_make_append(e, b, frame, a, cfi);
    else
        context->frame_size = 0;
    bool framed = at_entry; /* (what is printed runs with the frame) */
    if (epilogue != ShortEpilogue::None)
        x64_returns_at_jumps(context, epilogue);
    /* AVX: each record's text in VEX forms, but for the user's inline asm */
    bool vex = x86_feature_has(cc::x86_features_get(c, s), X86_FEATURE_AVX);
    bool user_text = false;
    size_t printed = SIZE_MAX; /* where the last record's text begins */
    const bool end_reached = x64_end_is_reached(e);
    const bool epilogue_has_rows = cfi && x64_epilogue_has_rows(e, frame);

    for (uint32_t k = 0; k < context->record_count; k++) {
        const Record *i = &context->records[k];
        int sz = i->size;

        if (vex && !user_text && printed != SIZE_MAX)
            x64_vex_rewrite(b, printed);
        printed = SIZE_MAX;
        user_text = i->opcode == X64OpRaw && i->shift == X64RawUser;

        if (i->opcode != X64OpLabel && i->opcode != X64OpTail)
            aftercall = i->opcode == X64OpCall || i->opcode == X64OpCallr ||
                        i->opcode == X64OpCallm;

        if (objcode && dj < e->debug_rows.size() &&
            e->debug_rows[dj].record_index == k) {
            codegen_item_close(e, objitem);
            objitem = codegen_item_open(e, CodegenItemText);
            objcode = false;
        }
        codegen::debug_rows_append(e, b, s, &dj, k);

        if (i->opcode == X64OpJte ||
            (i->opcode == X64OpLabel && k + 1 < context->record_count &&
             context->records[k + 1].opcode == X64OpJte))
            continue; /* (x64_jump_tables_append, after the function) */
        if (codegen_context_is_direct(e)) {
            Record encoded{};
            bool code = !(vex && x64_record_uses_xmm(i)) &&
                        x64_record_object_prepare(e, i, &encoded);
            if (code != objcode) {
                codegen_item_close(e, objitem);
                uint32_t kind = 0;
                if (code) {
                    kind = CodegenItemX64;
                } else {
                    kind = CodegenItemText;
                }
                objitem = codegen_item_open(e, kind);
                if (code) {
                    auto *h =
                        static_cast<uint32_t *>(codegen_item_room_need(e, 8));
                    h[0] = s;
                    h[1] = 0;
                }
                objcode = code;
            }
            if (code) {
                *static_cast<Record *>(
                    codegen_item_room_need(e, sizeof(Record))) = encoded;
                continue;
            }
        }

        printed = b->n; /* (after an object item's header) */
        switch (i->opcode) {
        case X64OpLabel:
            x64_label_name_append(b, s, i->label);
            common::vtext_string_append(b, ":\n");
            continue;
        case X64OpMov:
            if (x64_register_is_xmm(i->registers[0]) &&
                x64_register_is_xmm(i->registers[1]))
                common::vtext_string_append(b, sz == 64   ? "\tvmovdqa64\t"
                                               : sz == 32 ? "\tvmovaps\t"
                                                          : "\tmovaps\t");
            else if (x64_register_is_xmm(i->registers[0]) ||
                     x64_register_is_xmm(i->registers[1]))
                common::vtext_string_append(b,
                                            sz == 4 ? "\tmovd\t" : "\tmovq\t");
            else
                x64_mnemonic_append(b, "mov", sz);
            x64_register_name_append(b, i->registers[1], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpMovi: {
            int64_t v = i->immediate;

            if (sz == 4) {
                x64_mnemonic_append(b, "mov", 4);
                x64_immediate_append(b, static_cast<int32_t>(v));
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[0], 4);
            } else if (v >= INT32_MIN && v <= INT32_MAX) {
                x64_mnemonic_append(b, "mov", 8);
                x64_immediate_append(b, v);
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[0], 8);
            } else if (static_cast<uint64_t>(v) <= UINT32_MAX) {
                x64_mnemonic_append(b, "mov", 4);
                x64_immediate_append(b, v);
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[0], 4);
            } else {
                x64_mnemonic_append(b, "movabs", 8);
                x64_immediate_append(b, v);
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[0], 8);
            }
            break;
        }
        case X64OpLdx:
        case X64OpLd:
            if (x64_register_is_xmm(i->registers[0])) {
                const char *selected_5 = nullptr;
                if (sz == 4) {
                    selected_5 = "\tmovss\t";
                } else if (sz == 8) {
                    selected_5 = "\tmovsd\t";
                } else if (sz == 32) {
                    selected_5 = "\tvmovups\t";
                } else if (sz == 64) {
                    selected_5 = "\tvmovdqu64\t";
                } else {
                    selected_5 = "\tmovups\t";
                }
                common::vtext_string_append(b, selected_5);
                x64_memory_operand_append(e, b, i);
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[0], sz);
                break;
            }
            {
                // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
                static constexpr auto sx =
                    common::indexed_table<const char *, (8) + 1>(
                        {{1, "\tmovsbq\t"},
                         {2, "\tmovswq\t"},
                         {4, "\tmovslq\t"},
                         {8, "\tmovq\t"}});
                // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
                static constexpr auto zx =
                    common::indexed_table<const char *, (8) + 1>(
                        {{1, "\tmovzbl\t"},
                         {2, "\tmovzwl\t"},
                         {4, "\tmovl\t"},
                         {8, "\tmovq\t"}});

                const char *selected_6 = nullptr;
                if (i->condition) {
                    selected_6 = sx[sz];
                } else {
                    selected_6 = zx[sz];
                }
                common::vtext_string_append(b, selected_6);
                x64_memory_operand_append(e, b, i);
                common::vtext_string_append(b, ", ");
                int selected_7 = 0;
                if (i->condition || sz == 8) {
                    selected_7 = 8;
                } else {
                    selected_7 = 4;
                }
                x64_register_name_append(b, i->registers[0], selected_7);
                break;
            }
        case X64OpSti:
            x64_mnemonic_append(b, "mov", sz);
            x64_immediate_append(b, codegen::x64_store_immediate(i));
            common::vtext_string_append(b, ", ");
            x64_memory_operand_append(e, b, i);
            break;
        case X64OpStxi:
            x64_mnemonic_append(b, "mov", sz);
            x64_immediate_append(b, codegen::x64_indexed_store_immediate(i));
            common::vtext_string_append(b, ", ");
            x64_memory_operand_append(e, b, i);
            break;
        case X64OpStx:
        case X64OpSt:
            if (x64_register_is_xmm(i->registers[2]))
                common::vtext_string_append(b, sz == 4    ? "\tmovss\t"
                                               : sz == 8  ? "\tmovsd\t"
                                               : sz == 32 ? "\tvmovups\t"
                                               : sz == 64 ? "\tvmovdqu64\t"
                                                          : "\tmovups\t");
            else
                x64_mnemonic_append(b, "mov", sz);
            x64_register_name_append(b, i->registers[2], sz);
            common::vtext_string_append(b, ", ");
            x64_memory_operand_append(e, b, i);
            break;
        case X64OpLea:
            x64_mnemonic_append(b, "lea", sz);
            x64_memory_operand_append(e, b, i);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpLeascale:
            x64_mnemonic_append(b, "lea", sz);
            common::vtext_char_append(b, '(');
            x64_register_name_append(b, i->registers[1], 8);
            common::vtext_char_append(b, ',');
            x64_register_name_append(b, i->registers[2], 8);
            common::vtext_char_append(b, ',');
            common::vtext_unsigned_append(b, 1u << i->shift);
            common::vtext_string_append(b, "), ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpAdd:
        case X64OpSub:
        case X64OpAnd:
        case X64OpOr:
        case X64OpXor:
        case X64OpImul:
        case X64OpAdc:
        case X64OpSbb:
            x64_mnemonic_append(b, alu[i->opcode], sz);
            if (i->registers[2] == X64RegisterNone)
                x64_immediate_append(b, i->immediate);
            else
                x64_register_name_append(b, i->registers[2], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpAddi:
        case X64OpSubi:
        case X64OpAndi:
        case X64OpOri:
        case X64OpXori:
        case X64OpShli:
        case X64OpShri:
        case X64OpSari:
        case X64OpRoli:
            x64_mnemonic_append(b, alu[i->opcode], sz);
            x64_immediate_append(b, i->immediate);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpImuli:
            x64_mnemonic_append(b, "imul", sz);
            x64_immediate_append(b, i->immediate);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[1], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpShl:
        case X64OpShr:
        case X64OpSar:
            x64_mnemonic_append(b, alu[i->opcode], sz);
            common::vtext_string_append(b, "%cl, ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpNeg:
        case X64OpNot:
            x64_mnemonic_append(b, alu[i->opcode], sz);
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpCmp:
            x64_mnemonic_append(b, "cmp", sz);
            x64_register_name_append(b, i->registers[2], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[1], sz);
            break;
        case X64OpBt:
        case X64OpCmpi:
            if (i->opcode == X64OpBt)
                x64_mnemonic_append(b, "bt", sz);
            else
                x64_mnemonic_append(b, "cmp", sz);
            x64_immediate_append(b, i->immediate);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[1], sz);
            break;
        case X64OpTest:
            x64_mnemonic_append(b, "test", sz);
            x64_register_name_append(b, i->registers[1], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[1], sz);
            break;
        case X64OpTestr:
            x64_mnemonic_append(b, "test", sz);
            x64_register_name_append(b, i->registers[2], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[1], sz);
            break;
        case X64OpTesti:
            x64_mnemonic_append(b, "test", sz);
            x64_immediate_append(b, i->immediate);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[1], sz);
            break;
        case X64OpCmov:
            common::vtext_string_append(b, "\tcmov");
            common::vtext_string_append(b, x64_condition_names[i->condition]);
            common::vtext_char_append(b, x64_size_suffix(sz));
            common::vtext_char_append(b, '\t');
            x64_register_name_append(b, i->registers[2], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpCmpm:
            x64_mnemonic_append(b, "cmp", sz);
            if (i->condition) {
                x64_memory_operand_append(e, b, i);
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[2], sz);
            } else {
                if (i->registers[2] == X64RegisterNone)
                    x64_immediate_append(
                        b, sz == 1
                               ? static_cast<uint8_t>(x64_memory_immediate(i))
                           : sz == 2
                               ? static_cast<uint16_t>(x64_memory_immediate(i))
                               : static_cast<int32_t>(x64_memory_immediate(i)));
                else
                    x64_register_name_append(b, i->registers[2], sz);
                common::vtext_string_append(b, ", ");
                x64_memory_operand_append(e, b, i);
            }
            break;
        case X64OpAlum: {
            const char *name = "xor";

            if (i->condition >= X64OpFadd && i->condition <= X64OpFdiv) {
                static const auto fo = std::to_array<const char *const>(
                    {"add", "sub", "mul", "div"});
                common::vtext_char_append(b, '\t');
                common::vtext_string_append(b, fo[i->condition - X64OpFadd]);
                if (sz == 4)
                    common::vtext_string_append(b, "ss\t");
                else
                    common::vtext_string_append(b, "sd\t");
                x64_memory_operand_append(e, b, i);
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[0], 8);
                break;
            }

            if (i->condition == X64OpAdd)
                name = "add";
            else if (i->condition == X64OpSub)
                name = "sub";
            else if (i->condition == X64OpAnd)
                name = "and";
            else if (i->condition == X64OpOr)
                name = "or";
            else if (i->condition == X64OpImul)
                name = "imul";
            else if (i->condition == X64OpAdc)
                name = "adc";
            else if (i->condition == X64OpSbb)
                name = "sbb";
            x64_mnemonic_append(b, name, sz);
            x64_memory_operand_append(e, b, i);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], sz);
        } break;
        case X64OpRmw: {
            const char *name = "xor";

            if (i->condition == X64OpAdd)
                name = "add";
            else if (i->condition == X64OpSub)
                name = "sub";
            else if (i->condition == X64OpAnd)
                name = "and";
            else if (i->condition == X64OpOr)
                name = "or";
            x64_mnemonic_append(b, name, sz);
            if (i->registers[2] == X64RegisterNone) {
                if (sz == 1)
                    x64_immediate_append(
                        b, static_cast<int8_t>(x64_memory_immediate(i)));
                else if (sz == 2)
                    x64_immediate_append(
                        b, static_cast<int16_t>(x64_memory_immediate(i)));
                else
                    x64_immediate_append(
                        b, static_cast<int32_t>(x64_memory_immediate(i)));
            } else {
                x64_register_name_append(b, i->registers[2], sz);
            }
            common::vtext_string_append(b, ", ");
            x64_memory_operand_append(e, b, i);
        } break;
        case X64OpTestm:
            x64_mnemonic_append(b, "test", sz);
            {
                int64_t selected_8 = 0;
                if (sz == 1) {
                    selected_8 = static_cast<int64_t>(
                        static_cast<uint8_t>(x64_memory_immediate(i)));
                } else if (sz == 2) {
                    selected_8 = static_cast<int64_t>(
                        static_cast<uint16_t>(x64_memory_immediate(i)));
                } else {
                    selected_8 = static_cast<int32_t>(x64_memory_immediate(i));
                }
                x64_immediate_append(b, selected_8);
                common::vtext_string_append(b, ", ");
                x64_memory_operand_append(e, b, i);
                break;
            }
        case X64OpSetcc:
            common::vtext_string_append(b, "\tset");
            common::vtext_string_append(b, x64_condition_names[i->condition]);
            common::vtext_char_append(b, '\t');
            x64_register_name_append(b, i->registers[0], 1);
            if (i->shift == X64SetccZeroed)
                break;
            common::vtext_string_append(b, "\n\tmovzbl\t");
            x64_register_name_append(b, i->registers[0], 1);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], 4);
            break;
        case X64OpJmp:
            common::vtext_string_append(b, "\tjmp\t");
            x64_label_name_append(b, s, i->label);
            break;
        case X64OpJcc:
            common::vtext_string_append(b, "\tj");
            common::vtext_string_append(b, x64_condition_names[i->condition]);
            common::vtext_char_append(b, '\t');
            x64_label_name_append(b, s, i->label);
            break;
        case X64OpTail:
            continue; /* argument uses stay in records; branch follows the epilogue */
        case X64OpPrologue:
            if (at_entry)
                continue;
            framed = true;
            context->frame_size = frame;
            if (cfi && context->frame_ends)
                common::vtext_string_append(b, "\t.cfi_remember_state\n");
            x64_frame_make_append(e, b, frame, a, cfi);
            continue;
        case X64OpFrameless:
            if (at_entry)
                continue;
            framed = false;
            context->frame_size = 0;
            if (cfi)
                common::vtext_string_append(b, "\t.cfi_restore_state\n");
            continue;
        case X64OpReturn:
            if (i->condition) {
                x64_return_append(e, b);
                break;
            }
            x64_return_in_body_append(
                e, b, s, frame, cfi,
                epilogue_has_rows &&
                    x64_frame_goes_on(e, k, end_reached, at_entry));
            break;
        case X64OpTailcall:
            x64_tail_call_append(
                e, b, i, s, frame, cfi,
                epilogue_has_rows &&
                    x64_frame_goes_on(e, k, end_reached, at_entry),
                wsaves, framed);
            break;
        case X64OpCall:
            if (target_is_win64(c) &&
                codegen_symbol_needs_got(c, i->reference)) {
                common::vtext_string_append(b, "\tcallq\t*");
                x64w_indirect(e, b, i->reference);
                common::vtext_string_append(b, "(%rip)");
                break;
            }
            common::vtext_string_append(b, "\tcallq\t");
            codegen_code_reference_append(c, b, i->reference);
            if (c->o->pic &&
                (reference_kind(i->reference) == CodegenReferenceName ||
                 codegen_symbol_needs_got(c, i->reference)))
                common::vtext_string_append(b, "@PLT");
            break;
        case X64OpCallr:
            if (e->unit->options->xcf & 4) { /* -mretpoline-external-thunk */
                const char *selected_9 = nullptr;
                if ((e->unit->options->xcf & 8) && i->registers[1] >= 8) {
                    selected_9 = "\tcs\n\tcallq\t__x86_indirect_thunk_";
                } else {
                    selected_9 = "\tcallq\t__x86_indirect_thunk_";
                }
                common::vtext_string_append(b, selected_9);
                common::vtext_string_append(
                    b, x64_register_names_64[i->registers[1]]);
                break;
            }
            common::vtext_string_append(b, "\tcallq\t*");
            x64_register_name_append(b, i->registers[1], 8);
            break;
        case X64OpCallm:
            common::vtext_string_append(b, "\tcallq\t*");
            x64_memory_operand_append(e, b, i);
            break;
        case X64OpPush:
            common::vtext_string_append(b, "\tpushq\t");
            x64_register_name_append(b, i->registers[1], 8);
            break;
        case X64OpPop:
            common::vtext_string_append(b, "\tpopq\t");
            x64_register_name_append(b, i->registers[0], 8);
            break;
        case X64OpAdjsp:
            x64_stack_adjust_append(e, b, i, cfi);
            break;
        case X64OpCqo: {
            const char *selected_12 = nullptr;
            if (sz == 8) {
                selected_12 = "\tcqto";
            } else {
                selected_12 = "\tcltd";
            }
            common::vtext_string_append(b, selected_12);
        } break;
        case X64OpXchg:
        case X64OpXadd: {
            const char *selected_13 = nullptr;
            if (i->opcode == X64OpXchg) {
                selected_13 = "xchg";
            } else {
                selected_13 = "lock xadd";
            }
            x64_mnemonic_append(b, selected_13, sz);
        }
            x64_register_name_append(b, i->registers[0], sz);
            common::vtext_string_append(b, ", ");
            x64_memory_operand_append(e, b, i);
            break;
        case X64OpCmpxchg:
            x64_mnemonic_append(b, "lock cmpxchg", sz);
            x64_register_name_append(b, i->registers[2], sz);
            common::vtext_string_append(b, ", ");
            x64_memory_operand_append(e, b, i);
            break;
        case X64OpLeal:
            common::vtext_string_append(b, "\tleaq\t");
            x64_label_name_append(b, s, i->label);
            common::vtext_string_append(b, "(%rip), ");
            x64_register_name_append(b, i->registers[0], 8);
            break;
        case X64OpBlendvb:
            common::vtext_string_append(b, "\tpblendvb\t%xmm0, %xmm2, %xmm1");
            break;
        case X64OpPcmpstr: {
            const char *selected_14 = nullptr;
            if (i->condition & 2) {
                selected_14 = "\tpcmpi";
            } else {
                selected_14 = "\tpcmpe";
            }
            common::vtext_string_append(b, selected_14);
        }
            {
                const char *selected_15 = nullptr;
                if (i->condition & 1) {
                    selected_15 = "stri\t$";
                } else {
                    selected_15 = "strm\t$";
                }
                common::vtext_string_append(b, selected_15);
                common::vtext_unsigned_append(
                    b, static_cast<uint8_t>(i->immediate));
                common::vtext_string_append(b, ", %xmm1, %xmm0");
                break;
            }
        case X64OpRaw: {
            if (i->condition && e->walk_state->frame_alignment > 16)
                codegen_fatal_report(e, e->current_location,
                                     "inline asm r12 operand or clobber "
                                     "conflicts with aligned frame base");
            common::vtext_string_append(b, "#APP\n");
            /* a local's base register is the printer's (0: rbp, or r12 when realigned); on Windows
			   X_ASMFRAME and its displacement, placed below the save area */
            const char *p = e->raw.p + i->offset, *end = p + i->reference;
            bool realigned = e->walk_state->frame_alignment > 16;

            while (p < end) {
                const char *q = p;

                while (q < end && *q && *q != X_ASMFRAME)
                    q++;
                common::vtext_append(b, p, static_cast<size_t>(q - p));
                if (q == end)
                    break;
                if (*q == X_ASMFRAME) {
                    char *t = nullptr;
                    long long v = strtoll(q + 1, &t, 10);

                    int64_t selected_16 = 0;
                    if (context->winframe && !realigned) {
                        selected_16 = v - context->wsave;
                    } else if (context->stack_pointer_frame) {
                        /* (no frame pointer: from rsp, as a memory operand) */
                        selected_16 = v + context->frame_size - 8 -
                                      context->stack_pointer_delta;
                    } else {
                        selected_16 = v;
                    }
                    common::vtext_signed_append(b, selected_16);
                    p = t;
                } else {
                    int selected_17 = 0;
                    if (realigned) {
                        selected_17 = R12;
                    } else if (context->stack_pointer_frame) {
                        selected_17 = Rsp;
                    } else {
                        selected_17 = Rbp;
                    }
                    x64_register_name_append(b, selected_17, 8);
                    p = q + 1;
                }
            }
            common::vtext_string_append(b, "\n#NO_APP");
            break;
        }
        case X64OpJmpm:
            common::vtext_string_append(b, "\tjmpq\t*");
            x64_memory_operand_append(e, b, i);
            break;
        case X64OpJmpr:
            if (e->unit->options->xcf & 4) {
                const char *selected_18 = nullptr;
                if ((e->unit->options->xcf & 8) && i->registers[1] >= 8) {
                    selected_18 = "\tcs\n\tjmp\t__x86_indirect_thunk_";
                } else {
                    selected_18 = "\tjmp\t__x86_indirect_thunk_";
                }
                common::vtext_string_append(b, selected_18);
                common::vtext_string_append(
                    b, x64_register_names_64[i->registers[1]]);
                break;
            }
            common::vtext_string_append(b, "\tjmpq\t*");
            x64_register_name_append(b, i->registers[1], 8);
            break;
        case X64OpEhmark:
            common::buffer_format_append(
                b, ".Lvcceh%u_%u:", e->walk_state->function_symbol, i->label);
            if (e->walk_state->eh_seen && i->label <= e->walk_state->eh_marks)
                e->walk_state->eh_seen[i->label] = 1;
            break;
        case X64OpNamed:
            codegen_reference_name_append(c, b, i->reference);
            common::vtext_char_append(b, ':');
            if (e->unit->options->xcf & 1)
                common::vtext_string_append(
                    b,
                    "\n\tendbr64"); /* (&&label: an indirect jump's target) */
            break;
        case X64OpMfence:
            common::vtext_string_append(b, "\tmfence");
            break;
        case X64OpResumeFrame:
            /* Match the final prologue even if alignment was discovered after
			   setjmp (or inside an inline body). Bypass memory operand rewriting. */
            if (e->walk_state->frame_alignment > 16) {
                int64_t saved = 8; /* (r12 itself) */
                if (context->winframe)
                    saved = context->wsave;
                common::buffer_format_append(
                    b, "\tleaq\t-%lld(%%rbp), %%r12\n\tandq\t$",
                    static_cast<long long>(saved));
                common::vtext_signed_append(
                    b, -static_cast<int64_t>(e->walk_state->frame_alignment));
                common::vtext_string_append(b, ", %r12");
            }
            break;
        case X64OpBarrier:
            common::vtext_string_append(b, "\t# compiler barrier");
            break;
        case X64OpProbe:
            /* (a call in the middle of a function: MSVC's __chkstk clobbers r10 and r11, which hold values
               here; the run-time library's ___chkstk_ms keeps every register on both targets) */
            common::vtext_string_append(b, "\tcallq\t___chkstk_ms");
            break;
        case X64OpFrameaddr:
            common::buffer_format_append(
                b, "\tleaq\t%lld(%%rbp), ",
                -static_cast<long long>(context->wsave));
            x64_register_name_append(b, i->registers[0], 8);
            break;
        case X64OpGot:
            if (target_is_win64(c)) {
                common::vtext_string_append(b, "\tmovq\t");
                x64w_indirect(e, b, i->reference);
                common::vtext_string_append(b, "(%rip), ");
                x64_register_name_append(b, i->registers[0], 8);
                break;
            }
            common::vtext_string_append(b, "\tmovq\t");
            codegen_reference_offset_append(c, b, i->reference, 0);
            common::vtext_string_append(b, "@GOTPCREL(%rip), ");
            x64_register_name_append(b, i->registers[0], 8);
            break;
        case X64OpTls:
            if (i->condition == 3) { /* the offset alone */
                common::vtext_string_append(b, "\tmovq\t");
                codegen_reference_offset_append(c, b, i->reference, 0);
                common::vtext_string_append(b, "@GOTTPOFF(%rip), ");
                x64_register_name_append(b, i->registers[0], 8);
                break;
            }
            if (target_is_win64(c)) {
                /* the destination is r11, the register of _tls_index: the index scaled and added to
				   the block pointer in the destination alone */
                if (i->registers[0] == R11) {
                    common::vtext_string_append(
                        b, "\tmovl\t_tls_index(%rip), %r11d\n\tshlq\t$3, "
                           "%r11\n\taddq\t%gs:88, %r11\n\tmovq\t(%r11), "
                           "%r11\n\tleaq\t");
                    codegen_reference_offset_append(c, b, i->reference, 0);
                    common::vtext_string_append(b, "@SECREL32(%r11), %r11");
                    break;
                }
                /* the module's block from the TEB's ThreadLocalStoragePointer, then the
				   variable's offset in the .tls section (clang's sequence) */
                common::vtext_string_append(
                    b, "\tmovl\t_tls_index(%rip), %r11d\n\tmovq\t%gs:88, ");
                x64_register_name_append(b, i->registers[0], 8);
                common::vtext_string_append(b, "\n\tmovq\t(");
                x64_register_name_append(b, i->registers[0], 8);
                common::vtext_string_append(b, ",%r11,8), ");
                x64_register_name_append(b, i->registers[0], 8);
                common::vtext_string_append(b, "\n\tleaq\t");
                codegen_reference_offset_append(c, b, i->reference, 0);
                common::vtext_string_append(b, "@SECREL32(");
                x64_register_name_append(b, i->registers[0], 8);
                common::vtext_string_append(b, "), ");
                x64_register_name_append(b, i->registers[0], 8);
                break;
            }
            if (i->condition == 2) {
                common::vtext_string_append(b, "\tdata16\n\tleaq\t");
                codegen_reference_offset_append(c, b, i->reference, 0);
                common::vtext_string_append(
                    b, "@TLSGD(%rip), "
                       "%rdi\n\tdata16\n\tdata16\n\trex64\n\tca"
                       "llq\t__tls_get_addr@PLT");
                break;
            }
            common::vtext_string_append(b, "\tmovq\t%fs:0, ");
            x64_register_name_append(b, i->registers[0], 8);
            {
                const char *selected_19 = nullptr;
                if (i->condition) {
                    selected_19 = "\n\taddq\t";
                } else {
                    selected_19 = "\n\tleaq\t";
                }
                common::vtext_string_append(b, selected_19);
                codegen_reference_offset_append(c, b, i->reference, 0);
                const char *selected_20 = nullptr;
                if (i->condition) {
                    selected_20 = "@GOTTPOFF(%rip), ";
                } else {
                    selected_20 = "@TPOFF(";
                }
                common::vtext_string_append(b, selected_20);
                if (!i->condition) {
                    x64_register_name_append(b, i->registers[0], 8);
                    common::vtext_string_append(b, "), ");
                }
                x64_register_name_append(b, i->registers[0], 8);
                break;
            }
        case X64OpUd2:
            common::vtext_string_append(b, "\tud2");
            break;
        case X64OpAndn:
            x64_mnemonic_append(b, "andn", sz);
            x64_register_name_append(b, i->registers[2], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[1], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpBsf:
        case X64OpBsr:
        case X64OpTzcnt:
        case X64OpLzcnt:
        case X64OpBlsr:
        case X64OpBlsi:
        case X64OpBlsmsk:
        case X64OpPopcnt:
            x64_mnemonic_append(b, x64_bits_mnemonic(i->opcode), sz);
            x64_register_name_append(b, i->registers[1], sz);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpCrc32:
            x64_mnemonic_append(b, "crc32", sz);
            x64_register_name_append(b, i->registers[2], sz);
            common::vtext_string_append(b, ", ");
            {
                int selected_22 = 0;
                if (sz == 8) {
                    selected_22 = 8;
                } else {
                    selected_22 = 4;
                }
                x64_register_name_append(b, i->registers[0], selected_22);
                break;
            }
        case X64OpBswap:
            if (sz == 2) {
                common::vtext_string_append(b, "\trorw\t$8, ");
                x64_register_name_append(b, i->registers[0], 2);
                break;
            }
            x64_mnemonic_append(b, "bswap", sz);
            x64_register_name_append(b, i->registers[0], sz);
            break;
        case X64OpMulw:
        case X64OpSmulw: {
            const char *selected_23 = nullptr;
            if (i->opcode == X64OpSmulw) {
                selected_23 = "imul";
            } else {
                selected_23 = "mul";
            }
            x64_mnemonic_append(b, selected_23, sz);
        }
            x64_register_name_append(b, i->registers[1], sz);
            break;
        case X64OpIdiv:
        case X64OpDiv: {
            const char *selected_24 = nullptr;
            if (i->opcode == X64OpIdiv) {
                selected_24 = "idiv";
            } else {
                selected_24 = "div";
            }
            x64_mnemonic_append(b, selected_24, sz);
        }
            x64_register_name_append(b, i->registers[1], sz);
            break;
        case X64OpExt: {
            // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
            static constexpr auto sx =
                common::indexed_table<const char *, (4) + 1>(
                    {{1, "\tmovsbq\t"}, {2, "\tmovswq\t"}, {4, "\tmovslq\t"}});
            // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
            static constexpr auto zx =
                common::indexed_table<const char *, (4) + 1>(
                    {{1, "\tmovzbl\t"}, {2, "\tmovzwl\t"}, {4, "\tmovl\t"}});

            const char *selected_25 = nullptr;
            if (i->condition) {
                selected_25 = sx[sz];
            } else {
                selected_25 = zx[sz];
            }
            common::vtext_string_append(b, selected_25);
            if (i->shift) { /* bits 8-15: %ah, %ch, %dh or %bh */
                /* (only %ah, %ch, %dh and %bh exist) */
                VCHECK(i->registers[1] <= Rbx);
                common::vtext_char_append(b, '%');
                common::vtext_char_append(b, "acdb"[i->registers[1]]);
                common::vtext_char_append(b, 'h');
            } else {
                x64_register_name_append(b, i->registers[1], sz);
            }
            common::vtext_string_append(b, ", ");
            int selected_26 = 0;
            if (i->condition) {
                selected_26 = 8;
            } else {
                selected_26 = 4;
            }
            x64_register_name_append(b, i->registers[0], selected_26);
            break;
        }
        case X64OpFadd:
        case X64OpFsub:
        case X64OpFmul:
        case X64OpFdiv: {
            static const auto fo =
                std::to_array<const char *const>({"add", "sub", "mul", "div"});

            common::vtext_char_append(b, '\t');
            common::vtext_string_append(b, fo[i->opcode - X64OpFadd]);
            const char *selected_27 = nullptr;
            if (sz == 4) {
                selected_27 = "ss\t";
            } else {
                selected_27 = "sd\t";
            }
            common::vtext_string_append(b, selected_27);
            x64_register_name_append(b, i->registers[2], 8);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], 8);
            break;
        }
        case X64OpFld:
            if (sz == 4) {
                common::vtext_string_append(b, "\tmovss\t");
            } else {
                common::vtext_string_append(b, "\tmovsd\t");
            }
            x64_float_constant_append(e, b, i->label);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], 8);
            break;
        case X64OpFxor:
            common::vtext_string_append(b, "\txorps\t");
            x64_register_name_append(b, i->registers[2], 8);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], 8);
            break;
        case X64OpFequal:
            if (sz == 4)
                common::vtext_string_append(b, "\tcmpss\t");
            else
                common::vtext_string_append(b, "\tcmpsd\t");
            if (i->condition)
                common::vtext_string_append(b, "$4, ");
            else
                common::vtext_string_append(b, "$0, ");
            x64_register_name_append(b, i->registers[2], 8);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], 8);
            break;
        case X64OpFsqrt: {
            const char *selected_28 = nullptr;
            if (sz == 4) {
                selected_28 = "\tsqrtss\t";
            } else {
                selected_28 = "\tsqrtsd\t";
            }
            common::vtext_string_append(b, selected_28);
        }
            x64_register_name_append(b, i->registers[1], 8);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], 8);
            break;
        case X64OpFcmp: {
            const char *selected_29 = nullptr;
            if (sz == 4) {
                selected_29 = "\tucomiss\t";
            } else {
                selected_29 = "\tucomisd\t";
            }
            common::vtext_string_append(b, selected_29);
        }
            if (i->registers[2] == X64RegisterNone)
                x64_float_constant_append(e, b, i->label);
            else
                x64_register_name_append(b, i->registers[2], 8);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[1], 8);
            break;
        case X64OpFsetcc: {
            const char *selected_30 = nullptr;
            if (i->condition) {
                selected_30 = "\tsetne\t";
            } else {
                selected_30 = "\tsete\t";
            }
            common::vtext_string_append(b, selected_30);
        }
            x64_register_name_append(b, i->registers[0], 1);
            {
                const char *selected_31 = nullptr;
                if (i->condition) {
                    selected_31 = "\n\tsetp\t%r11b\n\torb\t%r11b, ";
                } else {
                    selected_31 = "\n\tsetnp\t%r11b\n\tandb\t%r11b, ";
                }
                common::vtext_string_append(b, selected_31);
                x64_register_name_append(b, i->registers[0], 1);
                common::vtext_string_append(b, "\n\tmovzbl\t");
                x64_register_name_append(b, i->registers[0], 1);
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[0], 4);
                break;
            }
        case X64OpCvti2f: {
            const char *selected_32 = nullptr;
            if (sz == 4) {
                selected_32 = "\tcvtsi2ss";
            } else {
                selected_32 = "\tcvtsi2sd";
            }
            common::vtext_string_append(b, selected_32);
        }
            {
                char selected_33 = 0;
                if (i->shift == 8) {
                    selected_33 = 'q';
                } else {
                    selected_33 = 'l';
                }
                common::vtext_char_append(b, selected_33);
                common::vtext_char_append(b, '\t');
                x64_register_name_append(b, i->registers[1], i->shift);
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[0], 8);
                break;
            }
        case X64OpCvtf2i: {
            const char *selected_34 = nullptr;
            if (i->shift == 4) {
                selected_34 = "\tcvttss2si";
            } else {
                selected_34 = "\tcvttsd2si";
            }
            common::vtext_string_append(b, selected_34);
        }
            {
                char selected_35 = 0;
                if (sz == 8) {
                    selected_35 = 'q';
                } else {
                    selected_35 = 'l';
                }
                common::vtext_char_append(b, selected_35);
                common::vtext_char_append(b, '\t');
                x64_register_name_append(b, i->registers[1], 8);
                common::vtext_string_append(b, ", ");
                x64_register_name_append(b, i->registers[0], sz);
                break;
            }
        case X64OpCvtf2f: {
            const char *selected_36 = nullptr;
            if (sz == 8) {
                selected_36 = "\tcvtss2sd\t";
            } else {
                selected_36 = "\tcvtsd2ss\t";
            }
            common::vtext_string_append(b, selected_36);
        }
            x64_register_name_append(b, i->registers[1], 8);
            common::vtext_string_append(b, ", ");
            x64_register_name_append(b, i->registers[0], 8);
            break;
        case X64OpX87: {
            // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
            static constexpr auto xn =
                common::indexed_table<const char *, (X64X87Sqrt) + 1>(
                    {{X64X87Ldt, "fldt"},
                     {X64X87Stpt, "fstpt"},
                     {X64X87Add, "faddp\t%st, %st(1)"},
                     {X64X87Sub, "fsubrp\t%st, %st(1)"},
                     {X64X87Mul, "fmulp\t%st, %st(1)"},
                     {X64X87Div, "fdivrp\t%st, %st(1)"},
                     {X64X87Chs, "fchs"},
                     {X64X87Ucomip, "fucomip\t%st(1), %st"},
                     {X64X87Pop, "fstp\t%st(0)"},
                     {X64X87Stcw, "fnstcw"},
                     {X64X87Ldcw, "fldcw"},
                     {X64X87Ldz, "fldz"},
                     {X64X87Sqrt, "fsqrt"}});

            common::vtext_char_append(b, '\t');
            if (i->condition == X64X87Ld || i->condition == X64X87Stp)
                common::vtext_string_append(
                    b, i->condition == X64X87Ld
                           ? (sz == 4 ? "flds" : "fldl")
                           : (sz == 4 ? "fstps" : "fstpl"));
            else if (i->condition == X64X87Ild || i->condition == X64X87Istp)
                common::vtext_string_append(b, i->condition == X64X87Ild
                                                   ? (sz == 2   ? "filds"
                                                      : sz == 4 ? "fildl"
                                                                : "fildll")
                                                   : (sz == 2   ? "fistps"
                                                      : sz == 4 ? "fistpl"
                                                                : "fistpll"));
            else
                common::vtext_string_append(b, xn[i->condition]);
            if (i->registers[1] != X64RegisterNone) {
                common::vtext_char_append(b, '\t');
                x64_memory_operand_append(e, b, i);
            }
            break;
        }
        case X64OpRep: {
            const char *selected_37 = nullptr;
            if (i->condition) {
                selected_37 = "\trep\tstosb";
            } else {
                selected_37 = "\trep\tmovsb";
            }
            common::vtext_string_append(b, selected_37);
        } break;
        default:
            codegen_fatal_report(e, e->current_location,
                                 "internal error: x86-64 record %d", i->opcode);
        }
        common::vtext_char_append(b, '\n');
    }
    if (vex && !user_text && printed != SIZE_MAX)
        x64_vex_rewrite(b, printed);
    if (objcode) {
        codegen_item_close(e, objitem);
        objitem = codegen_item_open(e, CodegenItemText);
    }
    if (context->stack_pointer_frame && context->stack_pointer_delta)
        codegen_fatal_report(
            e, e->current_location,
            "internal error: unbalanced VIR outgoing arguments");
    if (end_reached)
        x64_epilogue_restores_append(e, b, s, cfi);
    codegen::debug_rows_append(e, b, s, &dj, UINT32_MAX);
    if (!end_reached) {
        /* (the jump was the end) */
    } else if (context->interrupt) {
        if (!x64_target_has_no_simd(e))
            common::vtext_string_append(
                b, "\t.byte 0x49, 0x0f, 0xae, 0x0c, 0x24 # fxrstor64 (%r12)\n");
        if (cfi && !x64_target_has_no_simd(e))
            for (int k = 0; k < 16; k++)
                common::buffer_format_append(b, "\t.cfi_escape 0x08, %d\n",
                                             17 + k);
        common::vtext_string_append(b, "\tleaq\t-112(%rbp), %rsp\n");
        for (int k = 13; k >= 0; k--) {
            int r = x64_interrupt_saved_registers[static_cast<size_t>(k)];
            common::buffer_format_append(b, "\tpopq\t%%%s\n",
                                         x64_register_names_64[r]);
            if (cfi)
                common::buffer_format_append(b, "\t.cfi_same_value %%%s\n",
                                             x64_register_names_64[r]);
        }
        common::vtext_string_append(b, "\tpopq\t%rbp\n");
        if (cfi)
            common::buffer_format_append(
                b, "\t.cfi_def_cfa %%rsp, %d\n\t.cfi_same_value %%rbp\n",
                context->interrupt == 2 ? 16 : 8);
        if (context->interrupt == 2)
            common::vtext_string_append(b, "\taddq\t$8, %rsp\n");
        if (cfi)
            common::vtext_string_append(
                b, "\t.cfi_def_cfa %rsp, 8\n\t.cfi_same_value %rbp\n");
        /* Encodings accepted by the integrated assembler as well as GNU as. */
        const char *selected_38 = nullptr;
        if (uintr) {
            selected_38 = "\t.byte 0xf3, 0x0f, 0x01, 0xec # uiret\n";
        } else {
            selected_38 = "\t.byte 0x48, 0xcf # iretq\n";
        }
        common::vtext_string_append(b, selected_38);
    } else {
        if (context->winframe) {
            if (!context->frame_free)
                x64w_epilogue(e, b, wsaves, aftercall);
        } else {
            x64_epilogue_leave_append(e, b, frame, cfi, false);
        }
        if (tail) {
            common::vtext_string_append(b, "\tjmp\t");
            codegen_code_reference_append(c, b, tail);
            if (c->o->pic && codegen_symbol_needs_got(c, tail))
                common::vtext_string_append(b, "@PLT");
            common::vtext_char_append(b, '\n');
        } else {
            /* Sibling jumps are call edges; interrupts retain their saved-frame return. */
            x64_return_append(e, b);
            common::vtext_char_append(b, '\n');
        }
    }
    if (e->walk_state->stack_pointer_needed)
        common::buffer_format_append(
            b, ".Lspfail%u:\n\tcallq\t__stack_chk_fail%s\n", s,
            e->unit->options->pic ? "@PLT" : "");
    if (seh && c->o->ms_eh && x64_eh_wanted(e))
        common::buffer_format_append(
            b,
            "\t.pushsection\t.rdata,\"dr\"\n\t.seh_handlerdata\n\t.long\t."
            "Lvcclsda%u@IMGREL\n\t.popsection\n",
            e->walk_state->function_symbol);
    if (seh)
        common::vtext_string_append(b, "\t.seh_endproc\n");
    const char *selected_40 = nullptr;
    if (cfi) {
        selected_40 = "\t.cfi_endproc\n.Lfunc_end";
    } else {
        selected_40 = ".Lfunc_end";
    }
    common::vtext_string_append(b, selected_40);
    common::vtext_unsigned_append(b, s);
    codegen_debug_scopes_store(e, s);
    if (target_is_win64(c)) { /* (COFF: no .size) */
        common::vtext_string_append(b, ":\n");
        x64_jump_tables_append(e, b, s);
        if (seh && c->o->ms_eh && x64_eh_wanted(e)) {
            common::vtext_string_append(b, "\t.pushsection\t.rdata,\"dr\"\n");
            x64_lsda_append(e, b, s);
            common::vtext_string_append(b, "\t.popsection\n");
            free(e->walk_state->eh_seen);
            e->walk_state->eh_seen = nullptr;
        }
        codegen_item_close(e, objitem);
        return;
    }
    common::vtext_string_append(b, ":\n\t.size\t");
    codegen_symbol_name_append(c, b, s);
    common::vtext_string_append(b, ", .Lfunc_end");
    common::vtext_unsigned_append(b, s);
    common::vtext_char_append(b, '-');
    codegen_symbol_name_append(c, b, s);
    common::vtext_char_append(b, '\n');
    x64_jump_tables_append(e, b, s);
    /* the constants X64OpFld loads, as clang's .LCPI: merged across the program */
    if (context->float_pool_count) {
        common::vtext_string_append(
            b,
            "\t.pushsection\t.rodata.cst8,\"aM\",@progbits,8\n\t.p2align\t3\n");
        for (uint32_t k = 0; k < context->float_pool_count; k++)
            common::buffer_format_append(
                b, ".LCPI%u_%u:\n\t.quad\t0x%llx\n", s, k,
                static_cast<unsigned long long>(context->float_pool[k]));
        common::vtext_string_append(b, "\t.popsection\n");
    }
    /* the vector constants (VIR's vconst), merged by size as well */
    for (uint32_t k = 0; k < context->vector_pool_count; k++) {
        const X64LoweringContext::VectorConstant &constant =
            context->vector_pool[k];
        common::buffer_format_append(
            b,
            "\t.pushsection\t.rodata.cst%u,\"aM\",@progbits,%u\n"
            "\t.p2align\t%d\n.LCPV%u_%u:\n",
            constant.bytes, constant.bytes, std::countr_zero(constant.bytes), s,
            k);
        for (uint32_t w = 0; w < constant.bytes / 4; w++)
            common::buffer_format_append(b, "\t.long\t0x%x\n",
                                         constant.words[w]);
        common::vtext_string_append(b, "\t.popsection\n");
    }
    if (cfi && x64_eh_wanted(e)) {
        common::vtext_string_append(
            b, "\t.pushsection\t.gcc_except_table,\"a\",@progbits\n");
        x64_lsda_append(e, b, s);
        common::vtext_string_append(b, "\t.popsection\n");
        free(e->walk_state->eh_seen);
        e->walk_state->eh_seen = nullptr;
    }
    codegen_item_close(e, objitem);
}
} // namespace codegen

} // extern "C++"
