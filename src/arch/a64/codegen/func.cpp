/* vcc code generator: functions: prologue, epilogue, finishing */
module;

#include "frame-windows.h"
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/fail.h"
#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* ---------------- functions ---------------- */

/*
 * VIR's functions (e->vlow) get two more frame shapes: a function that calls nothing and
 * does not touch x29/x30 but has slots or callee-saved registers keeps no frame record
 * (as LLVM's leaf functions: sub sp, saves from sp, add sp); and with no slot below the
 * record, sp is x29 all along and the epilogue needs no mov sp, x29.
 */
static thread_local struct {
    bool
        is_stack_pointer_leaf; /* the first: sp-relative saves, frame_size bytes below the incoming sp */
    bool no_move; /* the second */
    int64_t frame_size;
    /* the bytes of the vector registers saved (preserve_all: q8-q31), from
       first_saved_vector on, below the x registers' saves */
    int vector_save_bytes;
    int first_saved_vector;
} a64_frame_shape;

/* where callee-saved register k of csave bytes is: base register and offset */
static inline int a64_frame_save_base()
{
    if (a64_frame_shape.is_stack_pointer_leaf) {
        return Sp;
    }
    return RFp;
}
static inline int64_t a64_frame_save_offset(int32_t csave, int k)
{
    return (a64_frame_shape.is_stack_pointer_leaf ? a64_frame_shape.frame_size
                                                  : 0) -
           csave + a64_frame_shape.vector_save_bytes + 8 * k;
}

/* a callee-saved register in the prologue's list: its number, d8-d15 from here on.  They are whole
   pairs at the front of the list, so that the one left over, if any, is an x register */
static constexpr int FloatSave = 64;

/* registers k and k + 1 of the list, stored or loaded as a pair */
static A64Record a64_frame_pair_record(bool load, const int *cs, int k,
                                       int32_t csave)
{
    const int64_t offset = a64_frame_save_offset(csave, k);
    const auto base = static_cast<uint32_t>(a64_frame_save_base());

    if (cs[k] >= FloatSave) { /* stp, ldp d, d, [base, #offset] */
        const uint32_t scaled = static_cast<uint32_t>(offset / 8) & 0x7f;
        uint32_t word = 0x6d000000u, number = base;
        if (base ==
            Sp) /* (which records number apart from the zero register) */
            number = 31;
        if (load)
            word = 0x6d400000u;
        return {.opcode = A64OpWord,
                .immediate = static_cast<int64_t>(
                    word | scaled << 15 |
                    static_cast<uint32_t>(cs[k + 1] - FloatSave) << 10 |
                    number << 5 | static_cast<uint32_t>(cs[k] - FloatSave))};
    }
    uint8_t opcode = A64OpStp;
    if (load)
        opcode = A64OpLdp;
    return {.opcode = opcode,
            .size = 1,
            .rd = static_cast<uint8_t>(cs[k]),
            .rn = static_cast<uint8_t>(base),
            .ra = static_cast<uint8_t>(cs[k + 1]),
            .immediate = offset};
}

/* ... as text */
static void a64_frame_pair_append(common::Buffer *b, bool load, const int *cs,
                                  int k, int32_t csave)
{
    char letter = 'x';
    int first = cs[k], second = cs[k + 1];
    const char *name = "stp", *base = "x29";

    if (first >= FloatSave) {
        letter = 'd';
        first -= FloatSave;
        second -= FloatSave;
    }
    if (load)
        name = "ldp";
    if (a64_frame_shape.is_stack_pointer_leaf)
        base = "sp";
    common::buffer_format_append(
        b, "\t%s\t%c%d, %c%d, [%s, #%d]\n", name, letter, first, letter, second,
        base, static_cast<int>(a64_frame_save_offset(csave, k)));
}

/* its name in a .cfi directive, as clang writes it */
static void a64_frame_register_append(common::Buffer *b, int saved)
{
    if (saved >= FloatSave)
        common::buffer_format_append(b, "b%d", saved - FloatSave);
    else
        common::buffer_format_append(b, "w%d", saved);
}

/* the first n records, in front of a prologue that is moved down, name none of d8-d15.  (A word that
   is no vector instruction may look as if it did: then the prologue stays where it is) */
static bool a64_records_keep_floats(const CodegenContext *e, uint32_t n)
{
    for (const auto &entry : common::vspan(e->records, n)) {
        if (entry.opcode != A64OpWord)
            continue;
        const auto word = static_cast<uint32_t>(entry.immediate);
        for (const int shift : {0, 5, 10, 16})
            if ((word >> shift & 0x18) == 8)
                return false;
    }
    return true;
}

/* [ext:gnu_attributes] preserve_all saves q8-q31 as twelve pairs, a
   thread_local variable's wrapper q0-q31 as sixteen: stp or ldp q(n+2p),
   q(n+1+2p), [x29, #-csave+32p] */
static constexpr int A64PreservedVectorPairs = 16;
static inline uint32_t a64_preserved_pair_word(bool load, int p, int32_t csave)
{
    uint32_t word = 0xad000000u;

    if (load)
        word = 0xad400000u;
    uint32_t scaled = static_cast<uint32_t>((32 * p - csave) / 16) & 0x7f;

    auto first =
        static_cast<uint32_t>(a64_frame_shape.first_saved_vector + 2 * p);
    return word | scaled << 15 | (first + 1) << 10 |
           static_cast<uint32_t>(RFp) << 5 | first;
}

/* a64_function_finish for the object backend: the same function as items */
/* ctor: 1 constructor, 2 destructor, 4 x28 is the frame base (mov x28, sp after the saves), 8 no frame (leaf) */
/* kpro: the record (A64_NOP_PROLOGUE) in whose place the prologue goes, UINT32_MAX: at the top */
static void a64_function_items_finish(CodegenContext *e, uint32_t s,
                                      uint32_t align, const int *cs, int ncs,
                                      int32_t csave, int64_t total, int ctor,
                                      uint32_t kpro)
{
    uint32_t pre = kpro != UINT32_MAX ? kpro : 0,
             rest = kpro != UINT32_MAX ? kpro + 1 : 0;
    cc::Unit *c = e->compile_context;
    common::Buffer *b = &e->out;
    size_t start = 0, h = 0;
    CodegenCodeHeader *ch = nullptr;
    A64Record *in = nullptr;
    uint32_t n = 0, sym_labels = 0;
    uint32_t tail = a64_tail_ref(e);

    b->n = (b->n + 7) & ~static_cast<size_t>(7);
    start = b->n;
    codegen_symbol_header_append(e, b, s, true, "\t.text\n", align);
    for (uint32_t k = 0; k < e->record_count && !sym_labels; k++)
        sym_labels = e->records[k].opcode == A64OpRaw;
    h = codegen_item_open(e, CodegenItemCode);
    ch =
        static_cast<CodegenCodeHeader *>(codegen_item_room_need(e, sizeof *ch));
    in = static_cast<A64Record *>(codegen_item_room_need(
        e, (static_cast<size_t>(e->record_count) +
            2 * static_cast<size_t>(ncs) + 8 + 2 * A64PreservedVectorPairs) *
               sizeof(A64Record)));
#define PUT(...) (in[n++] = VCC_LITERAL(A64Record, __VA_ARGS__))
    memcpy(in, e->records, static_cast<size_t>(pre) * sizeof(A64Record));
    n = pre;
    if (!(ctor & 8)) {
        if (a64_frame_shape.is_stack_pointer_leaf) {
            PUT(.opcode = A64OpSubi, .size = 1, .rd = Sp, .rn = Sp,
                .immediate = a64_frame_shape.frame_size);
        } else {
            PUT(.opcode = A64OpStp, .size = 1, .rd = RFp, .rn = Sp, .ra = RLr,
                .condition = 1, .immediate = -16);
            PUT(.opcode = A64OpMov, .size = 1, .rd = RFp, .rn = Sp);
            if (e->frame_alignment > 16) { /* sp = (sp - frame) & -falign */
                PUT(.opcode = A64OpSubi, .size = 1, .rd = RX16, .rn = Sp,
                    .immediate = total - 16);
                PUT(.opcode = A64OpAndi, .size = 1, .rd = Sp, .rn = RX16,
                    .immediate = -(int64_t)e->frame_alignment);
            } else if (total > 16) {
                PUT(.opcode = A64OpSubi, .size = 1, .rd = Sp, .rn = Sp,
                    .immediate = total - 16);
            }
        }
    }
    for (int k = 0; k + 1 < ncs; k += 2)
        in[n++] = a64_frame_pair_record(false, cs, k, csave);
    if (ncs & 1)
        PUT(.opcode = A64OpSt, .size = 3, .rd = (uint8_t)cs[ncs - 1],
            .rn = (uint8_t)a64_frame_save_base(),
            .immediate = a64_frame_save_offset(csave, ncs - 1));
    for (int p = 0; p < a64_frame_shape.vector_save_bytes / 32; p++)
        PUT(.opcode = A64OpWord,
            .immediate = a64_preserved_pair_word(false, p, csave));
    if (ctor & 4)
        PUT(.opcode = A64OpMov, .size = 1, .rd = A64_REGISTER_FRAME_BASE,
            .rn = Sp);
    memcpy(in + n, e->records + rest,
           static_cast<size_t>(e->record_count - rest) * sizeof(A64Record));
    n += e->record_count - rest;
    for (int p = 0; p < a64_frame_shape.vector_save_bytes / 32; p++)
        PUT(.opcode = A64OpWord,
            .immediate = a64_preserved_pair_word(true, p, csave));
    for (int k = 0; k + 1 < ncs; k += 2)
        in[n++] = a64_frame_pair_record(true, cs, k, csave);
    if (ncs & 1)
        PUT(.opcode = A64OpLd, .size = 3, .rd = (uint8_t)cs[ncs - 1],
            .rn = (uint8_t)a64_frame_save_base(),
            .immediate = a64_frame_save_offset(csave, ncs - 1));
    if (!(ctor & 8)) {
        if (a64_frame_shape.is_stack_pointer_leaf) {
            PUT(.opcode = A64OpAddi, .size = 1, .rd = Sp, .rn = Sp,
                .immediate = a64_frame_shape.frame_size);
        } else {
            if (!a64_frame_shape.no_move)
                PUT(.opcode = A64OpMov, .size = 1, .rd = Sp, .rn = RFp);
            PUT(.opcode = A64OpLdp, .size = 1, .rd = RFp, .rn = Sp, .ra = RLr,
                .condition = 2, .immediate = 16);
        }
    }
    if (tail)
        PUT(.opcode = A64OpTail, .condition = 1, .reference = tail);
    else
        PUT(.opcode = A64OpRet);
#undef PUT
    /* give back the unused room, then the inline asm text */
    b->n -=
        (static_cast<size_t>(e->record_count) + 2 * static_cast<size_t>(ncs) +
         8 + 2 * A64PreservedVectorPairs - n) *
        sizeof(A64Record);
    *ch =
        VCC_LITERAL(CodegenCodeHeader, .function_id = s, .record_count = n,
                    .raw_count = sym_labels ? (uint32_t)e->raw.n : 0,
                    .label_count = e->label_count, .symbol_labels = sym_labels);
    if (sym_labels)
        memcpy(codegen_item_room_need(e, e->raw.n), e->raw.p, e->raw.n);
    codegen_item_close(e, h);
    h = codegen_item_open(e, CodegenItemFunctionEnd);
    *static_cast<uint32_t *>(codegen_item_room_need(e, sizeof(uint32_t))) = s;
    codegen_item_close(e, h);
    if (ctor & 1) {
        h = codegen_item_open(e, CodegenItemText);
        codegen_constructor_entry_append(c, b, s, false);
        codegen_item_close(e, h);
    }
    if (ctor & 2) {
        h = codegen_item_open(e, CodegenItemText);
        codegen_constructor_entry_append(c, b, s, true);
        codegen_item_close(e, h);
    }
    function_data_emit(e);
    codegen_chunk_add(e, static_cast<uint64_t>(s) << 1, start);
}

struct A64FallthroughDebug {
    CodegenContext *context;
    uint32_t cursor;
};

static void a64_fallthrough_remap(void *ctx, uint32_t old, uint32_t next)
{
    auto *d = static_cast<A64FallthroughDebug *>(ctx);

    codegen_debug_rows_remap(d->context, &d->cursor, old, next);
}

static void a64_fallthrough_drop(CodegenContext *e)
{
    static const RecordLayout layout = {
        .stride = sizeof(A64Record),
        .op_offset = offsetof(A64Record, opcode),
        .label_offset = offsetof(A64Record, label),
        .jump_op = A64OpB,
        .label_op = A64OpLabel,
    };
    A64FallthroughDebug d = {.context = e, .cursor = 0};

    void (*remap)(void *, uint32_t, uint32_t) = nullptr;
    if (!e->debug_rows.empty()) {
        remap = a64_fallthrough_remap;
    } else {
        remap = nullptr;
    }
    e->record_count = record_fallthrough_drop(e->records, e->record_count,
                                              &layout, remap, &d);
}

static const struct CodegenJumpTable *
a64_jump_table_find(const CodegenContext *e, uint32_t tab)
{
    for (const auto &jump_table : e->jump_tables)
        if (jump_table.table_label == tab)
            return &jump_table;
    VBUG("jump table label not found");
}

/*
 * A64_OP_JT -> adr x16, table; add x17, x16, idx, lsl 2; ldrsw x17, [x17]; add x16, x16, x17;
 * br x16, then the table in place: its label and one word per entry, target - table in
 * bytes (no relocation, in .text as clang does on Darwin).  A function with inline asm
 * assembles the words as text (the labels are named .LBB symbols there).
 */
static void a64_jump_tables_expand(CodegenContext *e, uint32_t fid)
{
    uint64_t total = e->record_count;
    bool raw = false;

    if (e->jump_tables.empty())
        return;
    for (uint32_t k = 0; k < e->record_count; k++) {
        raw |= e->records[k].opcode == A64OpRaw;
        if (e->records[k].opcode == A64OpJt)
            total +=
                5 + a64_jump_table_find(e, e->records[k].label)->entry_count;
    }
    raw &= codegen_context_is_direct(e);
    if (total > e->record_capacity)
        codegen_fatal_report(e, 0, "function too large");
    for (uint32_t r = 0, j = 0, extra = 0; r < e->debug_rows.size(); r++) {
        for (; j < e->debug_rows[r].record_index && j < e->record_count; j++)
            if (e->records[j].opcode == A64OpJt)
                extra +=
                    5 +
                    a64_jump_table_find(e, e->records[j].label)->entry_count;
        e->debug_rows[r].record_index += extra;
    }
    auto d = static_cast<uint32_t>(total);
    for (uint32_t k = e->record_count; k-- > 0;) {
        A64Record x = e->records[k];

        if (x.opcode != A64OpJt) {
            e->records[--d] = x;
            continue;
        }
        const struct CodegenJumpTable *j = a64_jump_table_find(e, x.label);

        d -= 6 + j->entry_count;
        A64Record *o = &e->records[d];
        o[0] = VCC_LITERAL(A64Record, .opcode = A64OpAdr, .rd = RX16,
                           .label = x.label);
        o[1] = VCC_LITERAL(A64Record, .opcode = A64OpAdd, .size = 1, .rd = RX17,
                           .rn = RX16, .rm = x.rd,
                           .condition = (uint8_t)(x.condition ? 8 + 2 : 0),
                           .shift = 2);
        o[2] = VCC_LITERAL(A64Record, .opcode = A64OpLd, .size = 2, .rd = RX17,
                           .rn = RX17, .condition = 1);
        o[3] = VCC_LITERAL(A64Record, .opcode = A64OpAdd, .size = 1, .rd = RX16,
                           .rn = RX16, .rm = RX17);
        o[4] = VCC_LITERAL(A64Record, .opcode = A64OpBr, .rn = RX16);
        o[5] = VCC_LITERAL(A64Record, .opcode = A64OpLabel,
                           .label = j->table_label);
        for (uint32_t n = 0; n < j->entry_count; n++) {
            uint32_t target = e->jump_table_labels[j->first_entry + n];

            if (raw) {
                std::array<char, 64> b;
                int len =
                    snprintf(b.data(), sizeof b, "\t.word\t.LBB%x_%x-.LBB%x_%x",
                             fid, target, fid, j->table_label);

                o[6 + n] = VCC_LITERAL(A64Record, .opcode = A64OpRaw,
                                       .offset = (int32_t)e->raw.n,
                                       .reference = (uint32_t)len);
                common::vtext_append(&e->raw, b.data(),
                                     static_cast<size_t>(len));
            } else {
                o[6 + n] = VCC_LITERAL(A64Record, .opcode = A64OpJte,
                                       .offset = (int32_t)target,
                                       .reference = j->table_label);
            }
        }
    }
    e->record_count = static_cast<uint32_t>(total);
}

/*
 * tbz/tbnz reach +-32 KB: one whose label may be farther becomes the inverted test over a b, as LLVM's
 * BranchRelaxation does.  Offsets are in words from a64_record_word_count, with a word more for each branch
 * that may grow: these, and in a function of 512 KB or more those that the printer and the object writer relax
 * (b.cond, cbz; 1 MB).  An asm statement, whose size is not known, counts as 4 MB: only what goes across it is far.
 */
static void a64_test_branch_relax(CodegenContext *e)
{
    constexpr int Near = 6000; /* words, of the 8191 tbz reaches */
    constexpr uint64_t Large = 1u << 17;
    const uint32_t n = e->record_count;
    uint32_t m = 0;
    uint64_t total = 0;

    for (const auto &entry : common::vspan(e->records, n)) {
        m += entry.opcode == A64OpTbz || entry.opcode == A64OpTbnz;
        total += a64_record_word_count(&entry);
    }
    if (!m)
        return;
    auto *at = static_cast<uint64_t *>(
        malloc((static_cast<size_t>(n) + e->label_count) * sizeof(uint64_t)));
    if (!at)
        common::out_of_memory();
    uint64_t *lat = at + n;
    const bool is_large = total >= Large;

    total = 0;
    for (uint32_t k = 0; k < n; k++) {
        const A64Record &in = e->records[k];
        at[k] = total;
        if (in.opcode == A64OpLabel)
            lat[in.label] = total;
        total += a64_record_word_count(&in);
        if (in.opcode == A64OpTbz || in.opcode == A64OpTbnz ||
            (is_large && (in.opcode == A64OpBc || in.opcode == A64OpCbz ||
                          in.opcode == A64OpCbnz)))
            total++;
    }
    if (static_cast<uint64_t>(n) + 2ull * m > e->record_capacity) {
        common::job_fail("function too large");
    }
    uint32_t w = n + 2 * m;

    for (uint32_t k = n; k-- > 0;) {
        A64Record t = e->records[k];
        int64_t d = 0;

        if (t.opcode != A64OpTbz && t.opcode != A64OpTbnz) {
            e->records[--w] = t;
            continue;
        }
        d = static_cast<int64_t>(lat[t.label] - at[k]);
        if (d > -Near && d < Near) {
            e->records[--w] = t;
            continue;
        }
        uint32_t l = a64_label_new(e);

        for (auto &debug_row :
             e->debug_rows) /* (-g rows after it move by the two records) */
            if (debug_row.record_index > k)
                debug_row.record_index += 2;
        e->records[--w] =
            VCC_LITERAL(A64Record, .opcode = A64OpLabel, .label = l);
        e->records[--w] =
            VCC_LITERAL(A64Record, .opcode = A64OpB, .label = t.label);
        if (t.opcode == A64OpTbz) {
            t.opcode = A64OpTbnz;
        } else {
            t.opcode = A64OpTbz;
        }
        t.label = l;
        e->label_reference_counts[l] = 1;
        e->records[--w] = t;
    }
    free(at);
    memmove(e->records, e->records + w,
            static_cast<size_t>(n + 2 * m - w) * sizeof(A64Record));
    e->record_count = n + 2 * m - w;
}

/* A64_OP_NOP.cond in a sibling call's epilogue with unwind tables: the printer's .cfi rows */
static constexpr int A64NopCfiRemember = 0xc1, A64NopCfiEpilogue = 194,
                     A64NopCfiRestore = 195;

/* VIR's sibling calls in the body (A64_OP_TAIL cond 2, 3): the epilogue, then the branch; with
 * unwind tables between .cfi_remember_state and .cfi_restore_state (as clang) */
static void a64_tail_expand(CodegenContext *e, const int *cs, int ncs,
                            int32_t csave, bool leaf, bool cfi, bool windows)
{
    const int vector_pairs = a64_frame_shape.vector_save_bytes / 32;
    uint32_t m = 0,
             add = static_cast<uint32_t>((ncs + 1) / 2 + vector_pairs) + 7;
    /* a return (cond 4) gets its own epilogue up to this many instructions, ret included */
    bool dup =
        (ncs + 1) / 2 + vector_pairs +
            (leaf ? 0
             : a64_frame_shape.is_stack_pointer_leaf || a64_frame_shape.no_move
                 ? 1
                 : 2) +
            1 <=
        6;

    for (const auto &entry : e->records_range())
        m += entry.opcode == A64OpTail && entry.condition >= 2;
    if (!m)
        return;
    cfi &= !leaf; /* (no frame: the CFA stays sp) */
    if (static_cast<uint64_t>(e->record_count) +
            static_cast<uint64_t>(m) * add >
        e->record_capacity) {
        common::job_fail("function too large");
    }
    uint32_t n = e->record_count + m * add, w = n;

    for (uint32_t k = e->record_count; k-- > 0;) {
        A64Record t = e->records[k];
        /* (ten x registers and at most thirteen kept, d8-d15, the vector pairs, the seven others) */
        std::array<A64Record, 12 + 4 + A64PreservedVectorPairs + 7> seq;
        uint32_t q = 0;

        if (t.opcode != A64OpTail || t.condition < 2) {
            e->records[--w] = t;
            continue;
        }
        if (t.shift) { /* in front of the prologue (shrink-wrapping): nothing to restore */
            e->records[--w] =
                t.condition == 2
                    ? VCC_LITERAL(A64Record, .opcode = A64OpTail,
                                  .condition = 1, .reference = t.reference)
                : t.condition == 4
                    ? VCC_LITERAL(A64Record, .opcode = A64OpRet)
                    : VCC_LITERAL(A64Record, .opcode = A64OpBr, .rn = RX16);
            if (t.condition == 3 && t.rn != RX16)
                e->records[--w] =
                    VCC_LITERAL(A64Record, .opcode = A64OpMov, .size = 1,
                                .rd = RX16, .rn = t.rn);
            continue;
        }
        if (t.condition == 4) {
            /* (what follows it is read where it now is: its old place may be written over) */
            uint32_t j = w;

            while (j < n && e->records[j].opcode == A64OpLabel)
                j++;
            if (j == n) /* the last record: falls into the shared epilogue */
                continue;
            if (!dup) {
                e->records[--w] =
                    VCC_LITERAL(A64Record, .opcode = A64OpB, .label = t.label);
                continue;
            }
        }
        if (t.condition == 3 && t.rn != RX16)
            seq[q++] = VCC_LITERAL(A64Record, .opcode = A64OpMov, .size = 1,
                                   .rd = RX16, .rn = t.rn);
        if (cfi)
            seq[q++] = VCC_LITERAL(A64Record, .opcode = A64OpNop,
                                   .condition = A64NopCfiRemember);
        /* (Windows: the epilogue is one text, frame-windows.cpp) */
        if (windows && !leaf) {
            seq[q++] = VCC_LITERAL(A64Record, .opcode = A64OpNop,
                                   .condition = A64NopWindowsEpilogue);
        } else {
            for (int p = 0; p < vector_pairs; p++)
                seq[q++] = VCC_LITERAL(
                    A64Record, .opcode = A64OpWord,
                    .immediate = a64_preserved_pair_word(true, p, csave));
            for (int j = 0; j + 1 < ncs; j += 2)
                seq[q++] = a64_frame_pair_record(true, cs, j, csave);
            if (ncs & 1)
                seq[q++] = VCC_LITERAL(
                    A64Record, .opcode = A64OpLd, .size = 3,
                    .rd = (uint8_t)cs[ncs - 1],
                    .rn = (uint8_t)a64_frame_save_base(),
                    .immediate = a64_frame_save_offset(csave, ncs - 1));
            if (leaf)
                ;
            else if (a64_frame_shape.is_stack_pointer_leaf) {
                seq[q++] = VCC_LITERAL(A64Record, .opcode = A64OpAddi,
                                       .size = 1, .rd = Sp, .rn = Sp,
                                       .immediate = a64_frame_shape.frame_size);
            } else {
                if (!a64_frame_shape.no_move)
                    seq[q++] = VCC_LITERAL(A64Record, .opcode = A64OpMov,
                                           .size = 1, .rd = Sp, .rn = RFp);
                seq[q++] = VCC_LITERAL(A64Record, .opcode = A64OpLdp, .size = 1,
                                       .rd = RFp, .rn = Sp, .ra = RLr,
                                       .condition = 2, .immediate = 16);
            }
        }
        if (cfi)
            seq[q++] = VCC_LITERAL(A64Record, .opcode = A64OpNop,
                                   .condition = A64NopCfiEpilogue);
        seq[q++] = t.condition == 2
                       ? VCC_LITERAL(A64Record, .opcode = A64OpTail,
                                     .condition = 1, .reference = t.reference)
                   : t.condition == 4
                       ? VCC_LITERAL(A64Record, .opcode = A64OpRet)
                       : VCC_LITERAL(A64Record, .opcode = A64OpBr, .rn = RX16);
        if (cfi)
            seq[q++] = VCC_LITERAL(A64Record, .opcode = A64OpNop,
                                   .condition = A64NopCfiRestore);
        w -= q;
        memcpy(&e->records[w], seq.data(), q * sizeof(A64Record));
    }
    /* (w > 0: the room not used, at the front) */
    memmove(e->records, e->records + w,
            static_cast<size_t>(n - w) * sizeof(A64Record));
    e->record_count = n - w;
}

void a64_function_finish(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    common::Buffer *b = &e->out;
    size_t start = b->n;
    std::array<int, 40> cs;
    int ncs = 0;
    int32_t csave = 0;
    int64_t locals = 0, outs = 0, total = 0;
    const Attrs *a = codegen_symbol_attributes(c, s);
    /* (a short loop's speed depends on where its first instructions are in a line) */
    uint32_t align = 16;
    if (!e->unit->options->opt || e->unit->options->for_size)
        align = 4;

    bool bp = e->frame_alignment > 16 && e->dynamic_frame, leaf = false;
    const bool windows = target_is_winarm64(c);

    a64_frame_shape.is_stack_pointer_leaf = a64_frame_shape.no_move = false;

    /* -O0: a jump to the next block goes too, as clang's -O0 instruction selection emits none
       (the -O1 clean-ups below do the same) */
    if (e->unit->options->opt == 0) {
        a64_fallthrough_drop(e);
    }
    if (e->unit->options->opt >= 1) { /* -O1 and up */
        unsigned fl = 0;
        uint64_t u = 0;
        const uint32_t csm = (1u << 29) - (1u << 19); /* x19-x28 */

        a64_unreachable_remove(e);
        a64_fallthrough_drop(e);
        opt_function(e);
        /*
		 * What the records still need: callee-saved registers the clean-ups
		 * left unused (register variables, saved temporaries) are not saved,
		 * a frame no slot is referenced in has no locals, and a function
		 * that needs nothing of a frame has none (as clang: leaf frame
		 * pointers omitted).
		 */
        u = a64_registers_used(e, &fl);
        if (!(fl & OpfAll)) {
            e->callee_saved_used &= (static_cast<uint32_t>(u) & csm) | ~csm;
            if (!(fl & OpfFrame) && !e->dynamic_frame &&
                e->frame_alignment <= 16)
                e->frame_maximum = 0;
            leaf = !(fl & (OpfCall | OpfFrame)) && !e->dynamic_frame && !bp &&
                   e->frame_alignment <= 16 &&
                   !e->outgoing_argument_bytes_max &&
                   !(e->callee_saved_used & csm) && !e->callee_saved_floats &&
                   !(u & ((1ull << 29) | (1ull << 30)));
            a64_frame_shape.is_stack_pointer_leaf =
                !leaf && !(fl & OpfCall) && !e->dynamic_frame && !bp &&
                e->frame_alignment <= 16 && !e->outgoing_argument_bytes_max &&
                !(u & (1ull << 29 | 1ull << 30));
        }
    }

    /* (its assembly makes its own frame) */
    if (codegen_function_is_naked(c, s)) {
        leaf = true;
        a64_frame_shape.is_stack_pointer_leaf = false;
        e->callee_saved_used = e->callee_saved_floats = 0;
        e->saves_d8_d15 = false;
    }

    a64_jump_tables_expand(e, s);
    /*
	 * Frame below x29: callee saves, locals, outgoing arguments.  Slots are
	 * addressed from sp, so with locals over-aligned (falign > 16) the
	 * prologue rounds sp down to falign and locals/outs are multiples of
	 * it: the top of the locals is then falign-aligned too.  A frame
	 * addressed from x29 (VLA, alloca: sp moves) uses x28 instead, set to
	 * the realigned sp in the prologue; x28 has been kept out of the
	 * temporaries since the first over-aligned slot (value.c slot()).
	 */
    if (bp) {
        if (e->callee_saved_used & (1u << A64_REGISTER_FRAME_BASE))
            codegen_fatal_report(
                e, SymbolInfo::of(c, s, false).location,
                "over-aligned local in a function with a VLA or alloca that "
                "needs every temporary register");
        e->callee_saved_used |= 1u << A64_REGISTER_FRAME_BASE;
    }
    AstPreserve preserve = codegen_symbol_attributes(c, s)->preserve;
    /* d8-d15 in whole pairs, d8 and d9 next to the x registers (their place in compact unwind
       information), where nothing else saves them */
    const bool saves_vectors = e->saves_d8_d15 ||
                               preserve == AstPreserve::All ||
                               preserve == AstPreserve::Thread;
    for (int r = 14; !saves_vectors && r >= 8; r -= 2)
        if (e->callee_saved_floats & (3u << r)) {
            cs[static_cast<size_t>(ncs++)] = FloatSave + r + 1;
            cs[static_cast<size_t>(ncs++)] = FloatSave + r;
        }
    /* Darwin: whole pairs, x19 and x20 at the top, the one order that compact
       unwind information describes */
    for (int r = 27; target_is_darwin(c) && r >= 19; r -= 2)
        if (e->callee_saved_used & (3u << r)) {
            cs[static_cast<size_t>(ncs++)] = r + 1;
            cs[static_cast<size_t>(ncs++)] = r;
        }
    for (int r = 19; !target_is_darwin(c) && r <= 28; r++)
        if (e->callee_saved_used & (1u << r))
            cs[static_cast<size_t>(ncs++)] = r;
    /* [ext:gnu_attributes] x9-x15, and for preserve_all q8-q31, saved
       whatever the body writes: a callee of the C convention writes them */
    a64_frame_shape.vector_save_bytes = 0;
    a64_frame_shape.first_saved_vector = 8;
    if (preserve != AstPreserve::Nothing) {
        int first = 9;
        int last = 15;
        if (preserve == AstPreserve::Thread) {
            first = 1;
            last = 14;
        }
        for (int r = first; r <= last; r++)
            if (preserve != AstPreserve::Thread || r != 9)
                cs[static_cast<size_t>(ncs++)] = r;
        leaf = false;
        a64_frame_shape.is_stack_pointer_leaf = false;
    }
    if (preserve == AstPreserve::All) {
        a64_frame_shape.vector_save_bytes = 32 * 12;
    } else if (preserve == AstPreserve::Thread) {
        a64_frame_shape.vector_save_bytes = 32 * A64PreservedVectorPairs;
        a64_frame_shape.first_saved_vector = 0;
    } else if (e->saves_d8_d15) { /* an asm clobbers d8-d15: q8-q15 saved */
        a64_frame_shape.vector_save_bytes = 32 * 4;
        if (windows) /* (d8-d15 alone, which an unwind code describes) */
            a64_frame_shape.vector_save_bytes = 16 * 4;
        leaf = false;
        a64_frame_shape.is_stack_pointer_leaf = false;
    }
    csave = ((ncs * 8 + 15) & ~15) + a64_frame_shape.vector_save_bytes;
    if (static_cast<uint64_t>(e->frame_maximum) >
            static_cast<uint64_t>(INT64_MAX) - e->frame_alignment ||
        static_cast<uint64_t>(e->outgoing_argument_bytes_max) >
            static_cast<uint64_t>(INT64_MAX) - e->frame_alignment)
        codegen_fatal_report(e, 0, "stack frame too large");
    locals = static_cast<int64_t>(common::align_up_power(
        static_cast<uint64_t>(e->frame_maximum), e->frame_alignment));
    outs = static_cast<int64_t>(
        (static_cast<uint64_t>(e->outgoing_argument_bytes_max) +
         e->frame_alignment - 1) &
        ~static_cast<uint64_t>(e->frame_alignment - 1));
    if (locals > INT64_MAX - outs - csave - 16)
        codegen_fatal_report(e, 0, "stack frame too large");
    total = 16 + csave + locals + outs;
    /* (a leaf has no frame, or none of the frame record's 16 bytes) */
    if (!leaf)
        codegen_frame_size_note(
            e, s,
            static_cast<uint64_t>(
                a64_frame_shape.is_stack_pointer_leaf ? total - 16 : total));
    a64_frame_shape.frame_size = total - 16;
    if (a64_frame_shape.is_stack_pointer_leaf &&
        a64_frame_shape.frame_size > 496) /* (ldp/stp from sp reach 504) */
        a64_frame_shape.is_stack_pointer_leaf = false;
    a64_frame_shape.no_move = !leaf && !a64_frame_shape.is_stack_pointer_leaf &&
                              total == 16 && !e->dynamic_frame && !bp &&
                              e->frame_alignment <= 16;
    /* shrink-wrapping: VIR's lowering marked where the prologue may go (A64_NOP_PROLOGUE); it goes
	 * there when there is a plain frame to set up and the records in front need none of it */
    uint32_t kpro = UINT32_MAX;

    for (uint32_t k = 0; k < e->record_count; k++)
        if (e->records[k].opcode == A64OpNop &&
            e->records[k].condition == A64NopPrologue) {
            if (!leaf && !bp && !e->dynamic_frame && e->frame_alignment <= 16 &&
                preserve == AstPreserve::Nothing &&
                !(e->unit->options->cfi && !target_is_darwin(c)) && !windows &&
                a64_function_is_frameless(e, k) &&
                (!e->callee_saved_floats || a64_records_keep_floats(e, k)))
                kpro = k;
            else
                e->records[k].condition = 0;
            break;
        }
    if (kpro == UINT32_MAX)
        for (auto &entry : e->records_range())
            if (entry.opcode == A64OpTail)
                entry.shift = 0;
    a64_tail_expand(e, cs.data(), ncs, csave, leaf,
                    e->unit->options->cfi && !target_is_darwin(c), windows);
    /* -g: the locals' offsets as the rewrite below makes them (DWARF registers 28, x29, sp) */
    e->debug_record_is_empty = [](const CodegenContext *x, uint32_t k) {
        return x->records[k].opcode == A64OpLabel;
    };
    if (bp)
        codegen_debug_frame_store(e, s, A64_REGISTER_FRAME_BASE,
                                  total - 16 - csave, 0);
    else if (e->dynamic_frame)
        codegen_debug_frame_store(e, s, 29, -csave, 0);
    else
        codegen_debug_frame_store(e, s, 31, total - 16 - csave, 0);
    /* rewrite frame-slot references */
    for (auto &entry : e->records_range()) {
        A64Record *i = &entry;

        if ((i->opcode == A64OpAddi || i->opcode == A64OpSubi) && i->rn == Sp &&
            i->condition == 0xee) {
            i->immediate += outs;
            i->condition = 0;
            if (i->rd == Sp && !i->immediate)
                *i = VCC_LITERAL(A64Record, .opcode = A64OpNop);
            continue;
        }
        if (i->rn != A64RegisterFrame)
            continue;
        i->rm = i->ra = 0; /* slot tags */
        if (i->opcode != A64OpLd && i->opcode != A64OpSt &&
            i->opcode != A64OpLdf && i->opcode != A64OpStf)
            i->condition = i->shift = 0;
        if (bp) {
            i->rn = A64_REGISTER_FRAME_BASE;
            i->immediate = i->immediate - csave + (total - 16);
        } else if (e->dynamic_frame) {
            i->rn = RFp;
            i->immediate = i->immediate - csave;
        } else {
            i->rn = Sp;
            i->immediate = i->immediate - csave + (total - 16);
        }
    }
    if (e->unit->options->opt)
        a64_accesses_join(e);
    common::keep_max(align, a->aligned);
    common::keep_max(align, SymbolInfo::of(c, s, false).align);
    a64_test_branch_relax(e);
    /* (found behind the last pass that adds a record) */
    if (kpro != UINT32_MAX)
        for (kpro = 0; e->records[kpro].opcode != A64OpNop ||
                       e->records[kpro].condition != A64NopPrologue;
             kpro++)
            ;
    if (codegen_context_is_direct(e)) {
        a64_function_items_finish(e, s, align, cs.data(), ncs, csave, total,
                                  (a->constructor != 0) |
                                      (a->destructor != 0) << 1 | bp << 2 |
                                      leaf << 3,
                                  kpro);
        return;
    }
    codegen_symbol_header_append(e, b, s, true, "\t.text\n", align);
    uint32_t dj = 0; /* -g: the next row */

    if (e->unit->options->debug && !(leaf && !ncs && !bp)) [[unlikely]] {
        /* (none without prologue instructions, as clang) the function's own line, then its first statement's with prologue_end (as clang) */
        uint32_t f = 0, l = 0, cl = 0;

        /* clang: the line of the body's '{', column 0 */
        uint32_t selected = 0;
        selected = SymbolInfo::of(c, s, false).body_location(c);
        if (codegen_debug_location_get(e, selected, &f, &l, &cl))
            common::buffer_format_append(b, "\t.loc\t%u %u 0\n", f, l);
    }
    /* prologue; with unwind tables the CFA is x29 + 16 once the frame is set up (as clang) */
    bool cfi = e->unit->options->cfi && !windows;
    A64WindowsFrame windows_frame = {
        .saved = cs.data(),
        .saved_count = ncs,
        .vector_pairs = a64_frame_shape.vector_save_bytes / 32,
        .vector_bytes = 16,
        .first_vector = a64_frame_shape.first_saved_vector,
        .save_bytes = csave,
        .variadic_bytes = e->incoming_arguments_offset - 16,
        .local_bytes = locals + outs,
        .alignment = e->frame_alignment,
        .is_stack_pointer_leaf = a64_frame_shape.is_stack_pointer_leaf,
        .frame_size = a64_frame_shape.frame_size,
        .moves_stack_pointer = !a64_frame_shape.no_move,
    };
    if (preserve == AstPreserve::Nothing && e->saves_d8_d15) {
        windows_frame.vector_pairs = 4;
        windows_frame.vector_bytes = 8;
    }
    if (windows && !leaf) {
        common::vtext_string_append(b, "\t.seh_proc\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_char_append(b, '\n');
    }
    /* Darwin: compact unwind information describes the body alone, as clang */
    bool darwin = target_is_darwin(c);
    bool epilogue_cfi = cfi && !darwin;

    bool eh = (cfi || (windows && c->o->ms_eh)) && a64_eh_wanted(e);

    if (cfi)
        common::vtext_string_append(b, "\t.cfi_startproc\n");
    if (eh && windows)
        common::vtext_string_append(
            b, "\t.seh_handler\t__vccxx_handler, @unwind, @except\n");
    else if (eh && darwin)
        common::buffer_format_append(b,
                                     "\t.cfi_personality 155, _%s\n"
                                     "\t.cfi_lsda 16, .Lvcclsda%u\n",
                                     c->eh_personality, s);
    else if (eh) /* (its exception table, the personality routine's) */
        common::buffer_format_append(
            b,
            "\t.cfi_personality 155, .Lvcc_personality\n"
            "\t.cfi_lsda 27, .Lvcclsda%u\n",
            s);
    /* text has no relaxation (the object writer's a64_commit_relax): in a function that
	 * may pass b.cond/cbz's +-1 MB, every one is the inverted branch over a b */
    bool needs_far_branches = e->record_count > (1u << 17);

    for (uint32_t k = 0; k <= e->record_count; k++) {
        uint32_t selected_2 = 0;
        if (kpro != UINT32_MAX) {
            selected_2 = kpro;
        } else {
            selected_2 = 0;
        }
        if (k ==
            selected_2) { /* the prologue: in front of the body, or at the save point */
            if (windows && !leaf)
                a64_windows_prologue_append(b, windows_frame);
            else if (leaf)
                ;
            else if (a64_frame_shape.is_stack_pointer_leaf) {
                A64Record i = {.opcode = A64OpSubi,
                               .size = 1,
                               .rd = Sp,
                               .rn = Sp,
                               .immediate = a64_frame_shape.frame_size};

                a64_record_print(c, b, &i, s, e->raw.p);
                if (cfi)
                    common::buffer_format_append(
                        b, "\t.cfi_def_cfa_offset %d\n",
                        static_cast<int>(a64_frame_shape.frame_size));
            } else if (
                common::vtext_string_append(
                    b,
                    cfi ? "\tstp\tx29, x30, [sp, #-16]!\n\t.cfi_def_cfa_offset "
                          "16\n\tmov\tx29, sp\n"
                          "\t.cfi_def_cfa w29, 16\n\t.cfi_offset w30, "
                          "-8\n\t.cfi_offset w29, -16\n"
                        : "\tstp\tx29, x30, [sp, #-16]!\n\tmov\tx29, sp\n"),
                e->frame_alignment > 16) {
                A64Record i = {.opcode = A64OpSubi,
                               .size = 1,
                               .rd = RX16,
                               .rn = Sp,
                               .immediate = total - 16};
                A64Record a2 = {.opcode = A64OpAndi,
                                .size = 1,
                                .rd = Sp,
                                .rn = RX16,
                                .immediate =
                                    -static_cast<int64_t>(e->frame_alignment)};

                a64_record_print(c, b, &i, s, e->raw.p);
                a64_record_print(c, b, &a2, s, e->raw.p);
            } else if (total > 16) {
                A64Record i = {.opcode = A64OpSubi,
                               .size = 1,
                               .rd = Sp,
                               .rn = Sp,
                               .immediate = total - 16};

                a64_record_print(c, b, &i, s, e->raw.p);
            }
            for (int j = 0; !windows && j + 1 < ncs; j += 2)
                a64_frame_pair_append(b, false, cs.data(), j, csave);
            if (!windows && (ncs & 1))
                common::buffer_format_append(
                    b, "\tstr\tx%d, [%s, #%d]\n",
                    cs[static_cast<size_t>(ncs - 1)],
                    a64_frame_shape.is_stack_pointer_leaf ? "sp" : "x29",
                    static_cast<int>(a64_frame_save_offset(csave, ncs - 1)));
            for (int p = 0;
                 !windows && p < a64_frame_shape.vector_save_bytes / 32; p++) {
                common::buffer_format_append(
                    b, "\tstp\tq%d, q%d, [x29, #%d]\n",
                    a64_frame_shape.first_saved_vector + 2 * p,
                    a64_frame_shape.first_saved_vector + 1 + 2 * p,
                    32 * p - static_cast<int>(csave));
                if (cfi)
                    common::buffer_format_append(
                        b, "\t.cfi_offset q%d, %d\n\t.cfi_offset q%d, %d\n",
                        a64_frame_shape.first_saved_vector + 2 * p,
                        32 * p - static_cast<int>(csave) - 16,
                        a64_frame_shape.first_saved_vector + 1 + 2 * p,
                        32 * p - static_cast<int>(csave));
            }
            if (cfi)
                for (int n = 0; n < ncs; n++) {
                    int j = n;
                    if (darwin) /* (x19 first) */
                        j = ncs - 1 - n;
                    common::vtext_string_append(b, "\t.cfi_offset ");
                    a64_frame_register_append(b, cs[static_cast<size_t>(j)]);
                    common::buffer_format_append(
                        b, ", %d\n",
                        -csave + a64_frame_shape.vector_save_bytes + 8 * j -
                            (a64_frame_shape.is_stack_pointer_leaf ? 0 : 16));
                }
            if (bp)
                common::vtext_string_append(b, "\tmov\tx28, sp\n");
        }
        if (k == e->record_count)
            break;
        const A64Record *i = &e->records[k];

        /* (at the save point's marker too: after the prologue) */
        codegen::debug_rows_append(e, b, s, &dj, k);
        if (k == kpro)
            continue; /* (the marker) */
        if (needs_far_branches &&
            ((i->opcode == A64OpBc && i->condition < 14) ||
             i->opcode == A64OpCbz || i->opcode == A64OpCbnz)) {
            A64Record n = *i;

            if (n.opcode == A64OpBc)
                n.condition ^= 1;
            else {
                if (n.opcode == A64OpCbz) {
                    n.opcode = A64OpCbnz;
                } else {
                    n.opcode = A64OpCbz;
                }
            }
            n.label = 0;
            a64_record_print(c, b, &n, s, e->raw.p);
            {
                /* the printed label is the last token on the line: point it at 1f */
                size_t l = b->n - 1;

                while (l && b->p[l - 1] != '\t' && b->p[l - 1] != ' ')
                    l--;
                b->n = l;
                common::vtext_string_append(b, "1f\n\tb\t");
                a64_print_label(b, s, i->label);
                common::vtext_string_append(b, "\n1:\n");
            }
            continue;
        }
        if (i->opcode == A64OpNop && i->condition == A64NopWindowsEpilogue) {
            a64_windows_epilogue_append(b, windows_frame);
            continue;
        }
        if (i->opcode == A64OpNop && epilogue_cfi &&
            i->condition >= A64NopCfiRemember) {
            if (i->condition == A64NopCfiRemember) {
                common::vtext_string_append(b, "\t.cfi_remember_state\n");
            } else if (i->condition == A64NopCfiRestore) {
                common::vtext_string_append(b, "\t.cfi_restore_state\n");
            } else {
                for (auto entry : common::vspan(cs.data(), ncs)) {
                    common::vtext_string_append(b, "\t.cfi_restore ");
                    a64_frame_register_append(b, entry);
                    common::vtext_char_append(b, '\n');
                }
                if (!leaf && !a64_frame_shape.is_stack_pointer_leaf)
                    common::vtext_string_append(
                        b, "\t.cfi_restore w29\n\t.cfi_restore w30\n");
                common::vtext_string_append(b, "\t.cfi_def_cfa wsp, 0\n");
            }
            continue;
        }
        a64_record_print(c, b, i, s, e->raw.p);
    }
    codegen::debug_rows_append(e, b, s, &dj, UINT32_MAX);
    /* epilogue */
    if (windows && !leaf)
        a64_windows_epilogue_append(b, windows_frame);
    for (int p = 0; !windows && p < a64_frame_shape.vector_save_bytes / 32; p++)
        common::buffer_format_append(b, "\tldp\tq%d, q%d, [x29, #%d]\n",
                                     a64_frame_shape.first_saved_vector + 2 * p,
                                     a64_frame_shape.first_saved_vector + 1 +
                                         2 * p,
                                     32 * p - static_cast<int>(csave));
    for (int k = 0; !windows && k + 1 < ncs; k += 2)
        a64_frame_pair_append(b, true, cs.data(), k, csave);
    if (!windows && (ncs & 1))
        common::buffer_format_append(
            b, "\tldr\tx%d, [%s, #%d]\n", cs[static_cast<size_t>(ncs - 1)],
            a64_frame_shape.is_stack_pointer_leaf ? "sp" : "x29",
            static_cast<int>(a64_frame_save_offset(csave, ncs - 1)));
    uint32_t tail = a64_tail_ref(e);

    if (leaf || windows)
        ;
    else if (a64_frame_shape.is_stack_pointer_leaf) {
        A64Record i = {.opcode = A64OpAddi,
                       .size = 1,
                       .rd = Sp,
                       .rn = Sp,
                       .immediate = a64_frame_shape.frame_size};

        a64_record_print(c, b, &i, s, e->raw.p);
    } else
        common::vtext_string_append(
            b, a64_frame_shape.no_move
                   ? "\tldp\tx29, x30, [sp], #16\n"
                   : "\tmov\tsp, x29\n\tldp\tx29, x30, [sp], #16\n");
    if (tail) {
        if (epilogue_cfi) {
            for (auto entry : common::vspan(cs.data(), ncs))
                common::buffer_format_append(b, "\t.cfi_restore w%d\n", entry);
            if (!leaf && !a64_frame_shape.is_stack_pointer_leaf)
                common::vtext_string_append(
                    b, "\t.cfi_restore w29\n\t.cfi_restore w30\n");
            common::vtext_string_append(b, "\t.cfi_def_cfa wsp, 0\n");
        }
        A64Record i = {.opcode = A64OpTail, .condition = 1, .reference = tail};

        a64_record_print(c, b, &i, s, e->raw.p);
    } else {
        common::vtext_string_append(b, "\tret\n");
    }
    if (cfi)
        common::vtext_string_append(b, "\t.cfi_endproc\n");
    if (eh && windows)
        common::buffer_format_append(
            b,
            "\t.pushsection\t.rdata,\"dr\"\n\t.seh_handlerdata\n\t.long\t."
            "Lvcclsda%u@IMGREL\n\t.popsection\n",
            s);
    if (windows && !leaf)
        common::vtext_string_append(b, "\t.seh_endproc\n");
    codegen_debug_scopes_store(e, s);
    common::vtext_string_append(b, ".Lfe");
    common::vtext_unsigned_append(b, s);
    common::vtext_string_append(b, ":\n");
    if (!windows) { /* (COFF has none) */
        common::vtext_string_append(b, "\t.size\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(b, ", .Lfe");
        common::vtext_unsigned_append(b, s);
        common::vtext_char_append(b, '-');
        codegen_symbol_name_append(c, b, s);
        common::vtext_char_append(b, '\n');
    }
    if (eh)
        a64_lsda_append(e, b, s);
    if (a->constructor) {
        codegen_constructor_entry_append(c, b, s, false);
    }
    if (a->destructor) {
        codegen_constructor_entry_append(c, b, s, true);
    }
    function_data_emit(e);
    codegen_chunk_add(e, static_cast<uint64_t>(s) << 1, start);
}

/* an access of the canary's slot, untagged: opt.cpp's slot cells neither forward nor drop it */
static void a64_canary_slot_access(CodegenContext *e, int op, int r)
{
    A64Record *i = a64_record_emit(e, op);

    i->size = 3, i->rd = static_cast<uint8_t>(r);
    i->rn = A64RegisterFrame;
    i->immediate = e->canary_slot;
}

/* -fstack-protector*: the guard into x16 as clang reads it: __stack_chk_guard through the GOT
   (Darwin's ___stack_chk_guard), or the kernel's word at sp_off from a system register */
static void a64_canary_guard_load(CodegenContext *e)
{
    const cc::Options *o = e->unit->options;

    if (o->sp_sysreg) { /* (mrs of a named register: as text, no branch in it) */
        common::Buffer *rb = &e->raw;
        size_t st = rb->n;
        const char *reg = "sp_el0";

        if (o->sp_reg)
            reg = o->sp_reg;
        common::buffer_format_append(rb, "\tmrs\tx16, %s\n", reg);
        if (o->sp_off >= 0 && o->sp_off < 32768 && !(o->sp_off & 7))
            common::buffer_format_append(rb, "\tldr\tx16, [x16, #%d]",
                                         o->sp_off);
        else
            common::buffer_format_append(rb, "\tldur\tx16, [x16, #%d]",
                                         o->sp_off);
        A64Record *i = a64_record_emit(e, A64OpRaw);
        i->offset = static_cast<int32_t>(st);
        i->reference = static_cast<uint32_t>(rb->n - st);
        return;
    }
    uint32_t ref = fixed_reference(CodegenLibraryStackChkGuard);

    codegen_reference_note(e, ref);
    a64_record_emit_symbol(e, A64OpLdgot, 1, 0, RX16, 0, ref, 0);
    A64Record *l = a64_record_emit(e, A64OpLd);
    l->size = 3, l->rd = RX16, l->rn = RX16;
}

/* the guard into the canary's slot (e->canary_slot) */
void a64_canary_store_emit(CodegenContext *e)
{
    a64_canary_guard_load(e);
    a64_canary_slot_access(e, A64OpSt, RX16);
}

/* before a return or a sibling call: the slot against the guard (x16, x17), __stack_chk_fail
   on a difference */
void a64_canary_check_emit(CodegenContext *e)
{
    uint32_t ok = a64_label_new(e);

    a64_canary_slot_access(e, A64OpLd, RX17);
    a64_canary_guard_load(e);
    a64_record_emit_three_registers(e, A64OpSubs, 1, Zr, RX16, RX17);
    a64_branch_condition_emit(e, A64ConditionEq, ok);
    uint32_t fail = fixed_reference(CodegenLibraryStackChkFail);
    codegen_reference_note(e, fail);
    a64_record_emit(e, A64OpBl)->reference = fail;
    a64_label_define_forced(e, ok);
}
} // namespace codegen

} // extern "C++"
