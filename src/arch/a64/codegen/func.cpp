/* vcc code generator: functions: prologue, epilogue, finishing */
#include <array>
#include "common/literal.h"
#include "../../../codegen/codegen-internal.h"
#include "common/span.h"
#include "common/fail.h"

/* ---------------- functions ---------------- */

/*
 * VIR's functions (e->vlow) get two more frame shapes: a function that calls nothing and
 * does not touch x29/x30 but has slots or callee-saved registers keeps no frame record
 * (as LLVM's leaf functions: sub sp, saves from sp, add sp); and with no slot below the
 * record, sp is x29 all along and the epilogue needs no mov sp, x29.
 */
static _Thread_local struct {
    bool
        is_stack_pointer_leaf; /* the first: sp-relative saves, frame_size bytes below the incoming sp */
    bool no_move; /* the second */
    int64_t frame_size;
    /* preserve_all: the bytes of q8-q31, below the x registers' saves */
    int vector_save_bytes;
} a64_frame_shape;

/* where callee-saved register k of csave bytes is: base register and offset */
static inline int a64_frame_save_base()
{
    if (a64_frame_shape.is_stack_pointer_leaf) {
        return SP;
    } else {
        return R_FP;
    }
}
static inline int64_t a64_frame_save_offset(int32_t csave, int k)
{
    return (a64_frame_shape.is_stack_pointer_leaf ? a64_frame_shape.frame_size
                                                  : 0) -
           csave + a64_frame_shape.vector_save_bytes + 8 * k;
}

/* [ext:gnu_attributes] preserve_all saves q8-q31 as twelve pairs: stp or
   ldp q(8+2p), q(9+2p), [x29, #-csave+32p] */
enum { A64_PRESERVED_VECTOR_PAIRS = 12 };
static inline uint32_t a64_preserved_pair_word(bool load, int p, int32_t csave)
{
    uint32_t word = 0xad000000u;

    if (load)
        word = 0xad400000u;
    uint32_t scaled = static_cast<uint32_t>((32 * p - csave) / 16) & 0x7f;

    return word | scaled << 15 | static_cast<uint32_t>(9 + 2 * p) << 10 |
           static_cast<uint32_t>(R_FP) << 5 | static_cast<uint32_t>(8 + 2 * p);
}

/* a64_function_finish for the object backend: the same function as items */
/* ctor: 1 constructor, 2 destructor, 4 x28 is the frame base (mov x28, sp after the saves), 8 no frame (leaf) */
/* kpro: the record (A64_NOP_PROLOGUE) in whose place the prologue goes, UINT32_MAX: at the top */
static void a64_function_items_finish(codegen_context *e, uint32_t s,
                                      uint32_t align, const int *cs, int ncs,
                                      int32_t csave, int64_t total, int ctor,
                                      uint32_t kpro)
{
    uint32_t pre = kpro != UINT32_MAX ? kpro : 0,
             rest = kpro != UINT32_MAX ? kpro + 1 : 0;
    cc::Context *c = e->compile_context;
    common::tbuf *b = &e->out;
    size_t start, h;
    codegen_code_header *ch;
    a64_record *in;
    uint32_t n = 0, sym_labels = 0;
    uint32_t tail = a64_tail_ref(e);

    b->n = (b->n + 7) & ~static_cast<size_t>(7);
    start = b->n;
    codegen_symbol_header_append(e, b, s, true, "\t.text\n", align);
    for (uint32_t k = 0; k < e->record_count && !sym_labels; k++)
        sym_labels = e->records[k].opcode == A64_OP_RAW;
    h = codegen_item_open(e, CODEGEN_ITEM_CODE);
    ch = static_cast<codegen_code_header *>(
        codegen_item_room_need(e, sizeof *ch));
    in = static_cast<a64_record *>(codegen_item_room_need(
        e, (static_cast<size_t>(e->record_count) +
            2 * static_cast<size_t>(ncs) + 8 + 2 * A64_PRESERVED_VECTOR_PAIRS) *
               sizeof(a64_record)));
#define PUT(...) (in[n++] = VCC_LITERAL(a64_record, __VA_ARGS__))
    memcpy(in, e->records, static_cast<size_t>(pre) * sizeof(a64_record));
    n = pre;
    if (ctor & 8)
        ;
    else if (a64_frame_shape.is_stack_pointer_leaf)
        PUT(.opcode = A64_OP_SUBI, .size = 1, .rd = SP, .rn = SP,
            .immediate = a64_frame_shape.frame_size);
    else if (PUT(.opcode = A64_OP_STP, .size = 1, .rd = R_FP, .rn = SP,
                 .ra = R_LR, .condition = 1, .immediate = -16),
             PUT(.opcode = A64_OP_MOV, .size = 1, .rd = R_FP, .rn = SP),
             e->frame_alignment > 16) { /* sp = (sp - frame) & -falign */
        PUT(.opcode = A64_OP_SUBI, .size = 1, .rd = R_X16, .rn = SP,
            .immediate = total - 16);
        PUT(.opcode = A64_OP_ANDI, .size = 1, .rd = SP, .rn = R_X16,
            .immediate = -(int64_t)e->frame_alignment);
    } else if (total > 16) {
        PUT(.opcode = A64_OP_SUBI, .size = 1, .rd = SP, .rn = SP,
            .immediate = total - 16);
    }
    for (int k = 0; k + 1 < ncs; k += 2)
        PUT(.opcode = A64_OP_STP, .size = 1, .rd = (uint8_t)cs[k],
            .rn = (uint8_t)a64_frame_save_base(), .ra = (uint8_t)cs[k + 1],
            .immediate = a64_frame_save_offset(csave, k));
    if (ncs & 1)
        PUT(.opcode = A64_OP_ST, .size = 3, .rd = (uint8_t)cs[ncs - 1],
            .rn = (uint8_t)a64_frame_save_base(),
            .immediate = a64_frame_save_offset(csave, ncs - 1));
    for (int p = 0; p < a64_frame_shape.vector_save_bytes / 32; p++)
        PUT(.opcode = A64_OP_WORD,
            .immediate = a64_preserved_pair_word(false, p, csave));
    if (ctor & 4)
        PUT(.opcode = A64_OP_MOV, .size = 1, .rd = A64_REGISTER_FRAME_BASE,
            .rn = SP);
    memcpy(in + n, e->records + rest,
           static_cast<size_t>(e->record_count - rest) * sizeof(a64_record));
    n += e->record_count - rest;
    for (int p = 0; p < a64_frame_shape.vector_save_bytes / 32; p++)
        PUT(.opcode = A64_OP_WORD,
            .immediate = a64_preserved_pair_word(true, p, csave));
    for (int k = 0; k + 1 < ncs; k += 2)
        PUT(.opcode = A64_OP_LDP, .size = 1, .rd = (uint8_t)cs[k],
            .rn = (uint8_t)a64_frame_save_base(), .ra = (uint8_t)cs[k + 1],
            .immediate = a64_frame_save_offset(csave, k));
    if (ncs & 1)
        PUT(.opcode = A64_OP_LD, .size = 3, .rd = (uint8_t)cs[ncs - 1],
            .rn = (uint8_t)a64_frame_save_base(),
            .immediate = a64_frame_save_offset(csave, ncs - 1));
    if (ctor & 8)
        ;
    else if (a64_frame_shape.is_stack_pointer_leaf) {
        PUT(.opcode = A64_OP_ADDI, .size = 1, .rd = SP, .rn = SP,
            .immediate = a64_frame_shape.frame_size);
    } else {
        if (!a64_frame_shape.no_move)
            PUT(.opcode = A64_OP_MOV, .size = 1, .rd = SP, .rn = R_FP);
        PUT(.opcode = A64_OP_LDP, .size = 1, .rd = R_FP, .rn = SP, .ra = R_LR,
            .condition = 2, .immediate = 16);
    }
    if (tail)
        PUT(.opcode = A64_OP_TAIL, .condition = 1, .reference = tail);
    else
        PUT(.opcode = A64_OP_RET);
#undef PUT
    /* give back the unused room, then the inline asm text */
    b->n -=
        (static_cast<size_t>(e->record_count) + 2 * static_cast<size_t>(ncs) +
         8 + 2 * A64_PRESERVED_VECTOR_PAIRS - n) *
        sizeof(a64_record);
    *ch =
        VCC_LITERAL(codegen_code_header, .function_id = s, .record_count = n,
                    .raw_count = sym_labels ? (uint32_t)e->raw.n : 0,
                    .label_count = e->label_count, .symbol_labels = sym_labels);
    if (sym_labels)
        memcpy(codegen_item_room_need(e, e->raw.n), e->raw.p, e->raw.n);
    codegen_item_close(e, h);
    h = codegen_item_open(e, CODEGEN_ITEM_FUNCTION_END);
    *static_cast<uint32_t *>(codegen_item_room_need(e, sizeof(uint32_t))) = s;
    codegen_item_close(e, h);
    if (ctor & 1) {
        h = codegen_item_open(e, CODEGEN_ITEM_TEXT);
        codegen_constructor_entry_append(c, b, s, false);
        codegen_item_close(e, h);
    }
    if (ctor & 2) {
        h = codegen_item_open(e, CODEGEN_ITEM_TEXT);
        codegen_constructor_entry_append(c, b, s, true);
        codegen_item_close(e, h);
    }
    e->unit->record_total += e->record_count;
    e->unit->function_total++;
    em_switch_values_emit(e);
    codegen_chunk_add(e, static_cast<uint64_t>(s) << 1, start);
}

struct a64_fallthrough_debug {
    codegen_context *context;
    uint32_t cursor;
};

static void a64_fallthrough_remap(void *ctx, uint32_t old, uint32_t next)
{
    auto *d = static_cast<a64_fallthrough_debug *>(ctx);

    codegen_debug_rows_remap(d->context, &d->cursor, old, next);
}

static void a64_fallthrough_drop(codegen_context *e)
{
    static const record_layout layout = {
        .stride = sizeof(a64_record),
        .op_offset = offsetof(a64_record, opcode),
        .label_offset = offsetof(a64_record, label),
        .jump_op = A64_OP_B,
        .label_op = A64_OP_LABEL,
    };
    a64_fallthrough_debug d = {.context = e, .cursor = 0};

    void (*remap)(void *, uint32_t, uint32_t);
    if (e->debug_row_count) {
        remap = a64_fallthrough_remap;
    } else {
        remap = nullptr;
    }
    e->record_count = record_fallthrough_drop(e->records, e->record_count,
                                              &layout, remap, &d);
}

static const struct codegen_jump_table *
a64_jump_table_find(const codegen_context *e, uint32_t tab)
{
    for (const auto &jump_table :
         common::vspan(e->jump_tables, e->jump_table_count))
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
static void a64_jump_tables_expand(codegen_context *e, uint32_t fid)
{
    uint64_t total = e->record_count;
    bool raw = false;

    if (!e->jump_table_count)
        return;
    for (uint32_t k = 0; k < e->record_count; k++) {
        raw |= e->records[k].opcode == A64_OP_RAW;
        if (e->records[k].opcode == A64_OP_JT)
            total +=
                5 + a64_jump_table_find(e, e->records[k].label)->entry_count;
    }
    raw &= codegen_context_is_direct(e);
    if (total > e->record_capacity)
        codegen_fatal_report(e, 0, "function too large");
    for (uint32_t r = 0, j = 0, extra = 0; r < e->debug_row_count; r++) {
        for (; j < e->debug_rows[r].record_index && j < e->record_count; j++)
            if (e->records[j].opcode == A64_OP_JT)
                extra +=
                    5 +
                    a64_jump_table_find(e, e->records[j].label)->entry_count;
        e->debug_rows[r].record_index += extra;
    }
    auto d = static_cast<uint32_t>(total);
    for (uint32_t k = e->record_count; k-- > 0;) {
        a64_record x = e->records[k];

        if (x.opcode != A64_OP_JT) {
            e->records[--d] = x;
            continue;
        }
        const struct codegen_jump_table *j = a64_jump_table_find(e, x.label);

        d -= 6 + j->entry_count;
        a64_record *o = &e->records[d];
        o[0] = VCC_LITERAL(a64_record, .opcode = A64_OP_ADR, .rd = R_X16,
                           .label = x.label);
        o[1] = VCC_LITERAL(a64_record, .opcode = A64_OP_ADD, .size = 1,
                           .rd = R_X17, .rn = R_X16, .rm = x.rd,
                           .condition = (uint8_t)(x.condition ? 8 + 2 : 0),
                           .shift = 2);
        o[2] = VCC_LITERAL(a64_record, .opcode = A64_OP_LD, .size = 2,
                           .rd = R_X17, .rn = R_X17, .condition = 1);
        o[3] = VCC_LITERAL(a64_record, .opcode = A64_OP_ADD, .size = 1,
                           .rd = R_X16, .rn = R_X16, .rm = R_X17);
        o[4] = VCC_LITERAL(a64_record, .opcode = A64_OP_BR, .rn = R_X16);
        o[5] = VCC_LITERAL(a64_record, .opcode = A64_OP_LABEL,
                           .label = j->table_label);
        for (uint32_t n = 0; n < j->entry_count; n++) {
            uint32_t target = e->jump_table_labels[j->first_entry + n];

            if (raw) {
                std::array<char, 64> b;
                int len =
                    snprintf(b.data(), sizeof b, "\t.word\t.LBB%x_%x-.LBB%x_%x",
                             fid, target, fid, j->table_label);

                o[6 + n] = VCC_LITERAL(a64_record, .opcode = A64_OP_RAW,
                                       .offset = (int32_t)e->raw.n,
                                       .reference = (uint32_t)len);
                common::vtext_append(&e->raw, b.data(),
                                     static_cast<size_t>(len));
            } else {
                o[6 + n] = VCC_LITERAL(a64_record, .opcode = A64_OP_JTE,
                                       .offset = (int32_t)target,
                                       .reference = j->table_label);
            }
        }
    }
    e->record_count = static_cast<uint32_t>(total);
}

/*
 * tbz/tbnz reach +-32 KB: one whose label may be farther (word offsets from a64_record_word_count, with
 * room for the printer's and the object writer's own relaxation of b.cond) becomes the
 * inverted test over a b, as LLVM's BranchRelaxation does.
 */
static void a64_test_branch_relax(codegen_context *e)
{
    enum { NEAR = 6000 }; /* words, of the 8191 tbz reaches */
    uint32_t m = 0, n = e->record_count, *at, total = 0;

    for (const auto &entry : common::vspan(e->records, n))
        m += entry.opcode == A64_OP_TBZ || entry.opcode == A64_OP_TBNZ;
    if (!m)
        return;
    at = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(n) + 1 + e->label_count) * sizeof *at));
    if (!at)
        common::out_of_memory();
    uint32_t *lat = at + n + 1;

    for (uint32_t k = 0; k < n; k++) {
        at[k] = total;
        if (e->records[k].opcode == A64_OP_LABEL)
            lat[e->records[k].label] = total;
        total += a64_record_word_count(&e->records[k]);
        if (total > (1u << 30))
            total = 1u << 30;
    }
    at[n] = total;
    if (static_cast<uint64_t>(n) + 2ull * m > e->record_capacity) {
        common::job_fail("function too large");
    }
    uint32_t w = n + 2 * m;

    for (uint32_t k = n; k-- > 0;) {
        a64_record t = e->records[k];
        int64_t d;

        if (t.opcode != A64_OP_TBZ && t.opcode != A64_OP_TBNZ) {
            e->records[--w] = t;
            continue;
        }
        d = static_cast<int64_t>(lat[t.label]) - at[k];
        if (total < (1u << 17) && d > -NEAR && d < NEAR) {
            e->records[--w] = t;
            continue;
        }
        uint32_t l = a64_label_new(e);

        for (
            auto &debug_row : common::vspan(
                e->debug_rows,
                e->debug_row_count)) /* (-g rows after it move by the two records) */
            if (debug_row.record_index > k)
                debug_row.record_index += 2;
        e->records[--w] =
            VCC_LITERAL(a64_record, .opcode = A64_OP_LABEL, .label = l);
        e->records[--w] =
            VCC_LITERAL(a64_record, .opcode = A64_OP_B, .label = t.label);
        if (t.opcode == A64_OP_TBZ) {
            t.opcode = A64_OP_TBNZ;
        } else {
            t.opcode = A64_OP_TBZ;
        }
        t.label = l;
        e->label_reference_counts[l] = 1;
        e->records[--w] = t;
    }
    free(at);
    memmove(e->records, e->records + w,
            static_cast<size_t>(n + 2 * m - w) * sizeof(a64_record));
    e->record_count = n + 2 * m - w;
}

/* A64_OP_NOP.cond in a sibling call's epilogue with unwind tables: the printer's .cfi rows */
enum { A64_NOP_CFI_REMEMBER = 0xc1, A64_NOP_CFI_EPILOGUE, A64_NOP_CFI_RESTORE };

/* VIR's sibling calls in the body (A64_OP_TAIL cond 2, 3): the epilogue, then the branch; with
 * unwind tables between .cfi_remember_state and .cfi_restore_state (as clang) */
static void a64_tail_expand(codegen_context *e, const int *cs, int ncs,
                            int32_t csave, bool leaf, bool cfi)
{
    uint32_t m = 0, add = static_cast<uint32_t>(ncs + 1) / 2 + 7;
    /* a return (cond 4) gets its own epilogue up to this many instructions, ret included */
    bool dup =
        (ncs + 1) / 2 +
            (leaf ? 0
             : a64_frame_shape.is_stack_pointer_leaf || a64_frame_shape.no_move
                 ? 1
                 : 2) +
            1 <=
        6;

    for (const auto &entry : e->records_range())
        m += entry.opcode == A64_OP_TAIL && entry.condition >= 2;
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
        a64_record t = e->records[k];
        std::array<a64_record, 20> seq;
        uint32_t q = 0;

        if (t.opcode != A64_OP_TAIL || t.condition < 2) {
            e->records[--w] = t;
            continue;
        }
        if (t.shift) { /* in front of the prologue (shrink-wrapping): nothing to restore */
            e->records[--w] =
                t.condition == 2
                    ? VCC_LITERAL(a64_record, .opcode = A64_OP_TAIL,
                                  .condition = 1, .reference = t.reference)
                : t.condition == 4
                    ? VCC_LITERAL(a64_record, .opcode = A64_OP_RET)
                    : VCC_LITERAL(a64_record, .opcode = A64_OP_BR, .rn = R_X16);
            if (t.condition == 3 && t.rn != R_X16)
                e->records[--w] =
                    VCC_LITERAL(a64_record, .opcode = A64_OP_MOV, .size = 1,
                                .rd = R_X16, .rn = t.rn);
            continue;
        }
        if (t.condition == 4) {
            uint32_t j = k + 1;

            while (j < e->record_count && e->records[j].opcode == A64_OP_LABEL)
                j++;
            if (j ==
                e->record_count) /* the last record: falls into the shared epilogue */
                continue;
            if (!dup) {
                e->records[--w] = VCC_LITERAL(a64_record, .opcode = A64_OP_B,
                                              .label = t.label);
                continue;
            }
        }
        if (t.condition == 3 && t.rn != R_X16)
            seq[q++] = VCC_LITERAL(a64_record, .opcode = A64_OP_MOV, .size = 1,
                                   .rd = R_X16, .rn = t.rn);
        if (cfi)
            seq[q++] = VCC_LITERAL(a64_record, .opcode = A64_OP_NOP,
                                   .condition = A64_NOP_CFI_REMEMBER);
        for (int j = 0; j + 1 < ncs; j += 2)
            seq[q++] = VCC_LITERAL(
                a64_record, .opcode = A64_OP_LDP, .size = 1,
                .rd = (uint8_t)cs[j], .rn = (uint8_t)a64_frame_save_base(),
                .ra = (uint8_t)cs[j + 1],
                .immediate = a64_frame_save_offset(csave, j));
        if (ncs & 1)
            seq[q++] =
                VCC_LITERAL(a64_record, .opcode = A64_OP_LD, .size = 3,
                            .rd = (uint8_t)cs[ncs - 1],
                            .rn = (uint8_t)a64_frame_save_base(),
                            .immediate = a64_frame_save_offset(csave, ncs - 1));
        if (leaf)
            ;
        else if (a64_frame_shape.is_stack_pointer_leaf) {
            seq[q++] = VCC_LITERAL(a64_record, .opcode = A64_OP_ADDI, .size = 1,
                                   .rd = SP, .rn = SP,
                                   .immediate = a64_frame_shape.frame_size);
        } else {
            if (!a64_frame_shape.no_move)
                seq[q++] = VCC_LITERAL(a64_record, .opcode = A64_OP_MOV,
                                       .size = 1, .rd = SP, .rn = R_FP);
            seq[q++] = VCC_LITERAL(a64_record, .opcode = A64_OP_LDP, .size = 1,
                                   .rd = R_FP, .rn = SP, .ra = R_LR,
                                   .condition = 2, .immediate = 16);
        }
        if (cfi)
            seq[q++] = VCC_LITERAL(a64_record, .opcode = A64_OP_NOP,
                                   .condition = A64_NOP_CFI_EPILOGUE);
        seq[q++] =
            t.condition == 2
                ? VCC_LITERAL(a64_record, .opcode = A64_OP_TAIL, .condition = 1,
                              .reference = t.reference)
            : t.condition == 4
                ? VCC_LITERAL(a64_record, .opcode = A64_OP_RET)
                : VCC_LITERAL(a64_record, .opcode = A64_OP_BR, .rn = R_X16);
        if (cfi)
            seq[q++] = VCC_LITERAL(a64_record, .opcode = A64_OP_NOP,
                                   .condition = A64_NOP_CFI_RESTORE);
        w -= q;
        memcpy(&e->records[w], seq.data(), q * sizeof(a64_record));
    }
    /* (w > 0: the room not used, at the front) */
    memmove(e->records, e->records + w,
            static_cast<size_t>(n - w) * sizeof(a64_record));
    e->record_count = n - w;
}

VPRIV void a64_function_finish(codegen_context *e, uint32_t s)
{
    cc::Context *c = e->compile_context;
    common::tbuf *b = &e->out;
    size_t start = b->n;
    std::array<int, 24> cs;
    int ncs = 0;
    int32_t csave;
    int64_t locals, outs, total;
    const attrs *a = codegen_symbol_attributes(c, s);
    uint32_t align = 4;

    bool bp = e->frame_alignment > 16 && e->dynamic_frame, leaf = false;

    a64_frame_shape.is_stack_pointer_leaf = a64_frame_shape.no_move = false;

    if (e->unit->options->opt >= 1) { /* -O1 and up */
        unsigned fl;
        uint64_t u;
        const uint32_t csm = (1u << 29) - (1u << 19); /* x19-x28 */

        if (e->unit->record_statistics) [[unlikely]]
            rp_count(e, A64_RECORD_PASS_FUNCTION);
        if (!e->unit->cleanups_disabled) {
            A64_RECORD_PASS_BEGIN(e);
            a64_unreachable_remove(e);
            A64_RECORD_PASS_END(e, A64_RECORD_PASS_UNREACHABLE);
        }
        A64_RECORD_PASS_BEGIN(e);
        a64_fallthrough_drop(e);
        A64_RECORD_PASS_END(e, A64_RECORD_PASS_FALLTHROUGH);
        if (!e->unit->cleanups_disabled)
            opt_function(e);
        /*
		 * What the records still need: callee-saved registers the clean-ups
		 * left unused (register variables, saved temporaries) are not saved,
		 * a frame no slot is referenced in has no locals, and a function
		 * that needs nothing of a frame has none (as clang: leaf frame
		 * pointers omitted).
		 */
        A64_RECORD_PASS_BEGIN(e);
        u = a64_registers_used(e, &fl);
        A64_RECORD_PASS_END(e, A64_RECORD_PASS_REGISTERS_USED);
        if (!(fl & OPF_ALL)) {
            e->callee_saved_used &= (static_cast<uint32_t>(u) & csm) | ~csm;
            if (!(fl & OPF_FRAME) && !e->dynamic_frame &&
                e->frame_alignment <= 16)
                e->frame_maximum = 0;
            leaf = !(fl & (OPF_CALL | OPF_FRAME)) && !e->dynamic_frame && !bp &&
                   e->frame_alignment <= 16 &&
                   !e->outgoing_argument_bytes_max &&
                   !(e->callee_saved_used & csm) &&
                   !(u & ((1ull << 29) | (1ull << 30)));
            a64_frame_shape.is_stack_pointer_leaf =
                !leaf && !(fl & OPF_CALL) && !e->dynamic_frame && !bp &&
                e->frame_alignment <= 16 && !e->outgoing_argument_bytes_max &&
                !(u & (1ull << 30)) && (!(u & (1ull << 29)) || e->saves_x29);
        }
    }

    /* (-O0: an asm's fp clobber still needs the frame addressed from sp;
       a64_vir_function_lower checked that nothing else needs x29) */
    if (e->saves_x29 && e->unit->options->opt < 1)
        a64_frame_shape.is_stack_pointer_leaf = true;
    A64_RECORD_PASS_BEGIN(e);
    a64_jump_tables_expand(e, s);
    A64_RECORD_PASS_END(e, A64_RECORD_PASS_JUMP_TABLES_EXPAND);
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
                e, c->syms[s].loc,
                "over-aligned local in a function with a VLA or alloca that "
                "needs every temporary register");
        e->callee_saved_used |= 1u << A64_REGISTER_FRAME_BASE;
    }
    for (int r = 19; r <= 28; r++)
        if (e->callee_saved_used & (1u << r))
            cs[static_cast<size_t>(ncs++)] = r;
    if (e->saves_x29) { /* an asm clobbers fp: saved as x19-x28 are */
        if (!a64_frame_shape.is_stack_pointer_leaf)
            codegen_fatal_report(e, c->syms[s].loc,
                                 "internal: an asm clobbers fp in a function "
                                 "with a frame record");
        cs[static_cast<size_t>(ncs++)] = 29;
    }
    /* [ext:gnu_attributes] x9-x15, and for preserve_all q8-q31, saved
       whatever the body writes: a callee of the C convention writes them */
    ast_preserve preserve = codegen_symbol_attributes(c, s)->preserve;

    a64_frame_shape.vector_save_bytes = 0;
    if (preserve != AST_PRESERVE_NOTHING) {
        for (int r = 9; r <= 15; r++)
            cs[static_cast<size_t>(ncs++)] = r;
        leaf = false;
        a64_frame_shape.is_stack_pointer_leaf = false;
    }
    if (preserve == AST_PRESERVE_ALL)
        a64_frame_shape.vector_save_bytes = 32 * A64_PRESERVED_VECTOR_PAIRS;
    else if (e->saves_d8_d15) { /* an asm clobbers d8-d15: q8-q15 saved */
        a64_frame_shape.vector_save_bytes = 32 * 4;
        leaf = false;
        a64_frame_shape.is_stack_pointer_leaf = false;
    }
    csave = ((ncs * 8 + 15) & ~15) + a64_frame_shape.vector_save_bytes;
    if (static_cast<uint64_t>(e->frame_maximum) >
            static_cast<uint64_t>(INT64_MAX) - e->frame_alignment ||
        static_cast<uint64_t>(e->outgoing_argument_bytes_max) >
            static_cast<uint64_t>(INT64_MAX) - e->frame_alignment)
        codegen_fatal_report(e, 0, "stack frame too large");
    locals = static_cast<int64_t>(
        (static_cast<uint64_t>(e->frame_maximum) + e->frame_alignment - 1) &
        ~static_cast<uint64_t>(e->frame_alignment - 1));
    outs = static_cast<int64_t>(
        (static_cast<uint64_t>(e->outgoing_argument_bytes_max) +
         e->frame_alignment - 1) &
        ~static_cast<uint64_t>(e->frame_alignment - 1));
    if (locals > INT64_MAX - outs - csave - 16)
        codegen_fatal_report(e, 0, "stack frame too large");
    total = 16 + csave + locals + outs;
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

    A64_RECORD_PASS_BEGIN(e);
    for (uint32_t k = 0; k < e->record_count; k++)
        if (e->records[k].opcode == A64_OP_NOP &&
            e->records[k].condition == A64_NOP_PROLOGUE) {
            if (!leaf && !bp && !e->dynamic_frame && e->frame_alignment <= 16 &&
                preserve == AST_PRESERVE_NOTHING &&
                !(e->unit->options->cfi && !CODEGEN_IS_DARWIN(c)) &&
                a64_function_is_frameless(e, k))
                kpro = k;
            else
                e->records[k].condition = 0;
            break;
        }
    A64_RECORD_PASS_END(e, A64_RECORD_PASS_FRAMELESS);
    A64_RECORD_PASS_BEGIN(e);
    if (kpro == UINT32_MAX)
        for (auto &entry : e->records_range())
            if (entry.opcode == A64_OP_TAIL)
                entry.shift = 0;
    a64_tail_expand(e, cs.data(), ncs, csave, leaf,
                    e->unit->options->cfi && !CODEGEN_IS_DARWIN(c));
    A64_RECORD_PASS_END(e, A64_RECORD_PASS_TAIL_EXPAND);
    if (kpro != UINT32_MAX)
        for (kpro = 0; e->records[kpro].opcode != A64_OP_NOP ||
                       e->records[kpro].condition != A64_NOP_PROLOGUE;
             kpro++)
            ;
    /* -g: the locals' offsets as the rewrite below makes them (DWARF registers 28, x29, sp) */
    if (bp)
        codegen_debug_frame_store(e, s, A64_REGISTER_FRAME_BASE,
                                  total - 16 - csave, 0);
    else if (e->dynamic_frame)
        codegen_debug_frame_store(e, s, 29, -csave, 0);
    else
        codegen_debug_frame_store(e, s, 31, total - 16 - csave, 0);
    /* rewrite frame-slot references */
    A64_RECORD_PASS_BEGIN(e);
    for (auto &entry : e->records_range()) {
        a64_record *i = &entry;

        if (i->opcode == A64_OP_ADDI && i->rn == SP && i->condition == 0xee) {
            i->immediate += outs;
            i->condition = 0;
            continue;
        }
        if (i->rn != A64_REGISTER_FRAME)
            continue;
        i->rm = i->ra = 0; /* slot tags */
        if (i->opcode != A64_OP_LD && i->opcode != A64_OP_ST)
            i->condition = i->shift = 0;
        if (bp) {
            i->rn = A64_REGISTER_FRAME_BASE;
            i->immediate = i->immediate - csave + (total - 16);
        } else if (e->dynamic_frame) {
            i->rn = R_FP;
            i->immediate = i->immediate - csave;
        } else {
            i->rn = SP;
            i->immediate = i->immediate - csave + (total - 16);
        }
    }
    A64_RECORD_PASS_END(e, A64_RECORD_PASS_FRAME_REWRITE);
    if (a->aligned > align)
        align = a->aligned;
    if (c->syms[s].align > align)
        align = c->syms[s].align;
    A64_RECORD_PASS_BEGIN(e);
    a64_test_branch_relax(e);
    A64_RECORD_PASS_END(e, A64_RECORD_PASS_TEST_BRANCH_RELAX);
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
        uint32_t f, l, cl;

        /* clang: the line of the body's '{', column 0 */
        uint32_t selected;
        if (c->syms[s].body) {
            selected = N(c->syms[s].body)->loc;
        } else {
            selected = c->syms[s].loc;
        }
        if (codegen_debug_location_get(e, selected, &f, &l, &cl))
            common::vtext_format_append(b, "\t.loc\t%u %u 0\n", f, l);
    }
    /* prologue; with unwind tables the CFA is x29 + 16 once the frame is set up (as clang) */
    bool cfi = e->unit->options->cfi && !CODEGEN_IS_DARWIN(c);

    bool eh = cfi && a64_eh_wanted(e);

    if (cfi)
        common::vtext_string_append(b, "\t.cfi_startproc\n");
    if (eh) /* (its exception table, the personality routine's) */
        common::vtext_format_append(
            b,
            "\t.cfi_personality 155, .Lvcc_personality\n"
            "\t.cfi_lsda 27, .Lvcclsda%u\n",
            s);
    /* text has no relaxation (the object writer's a64_commit_relax): in a function that
	 * may pass b.cond/cbz's +-1 MB, every one is the inverted branch over a b */
    bool far = e->record_count > (1u << 17);

    for (uint32_t k = 0; k <= e->record_count; k++) {
        uint32_t selected_2;
        if (kpro != UINT32_MAX) {
            selected_2 = kpro;
        } else {
            selected_2 = 0;
        }
        if (k ==
            selected_2) { /* the prologue: in front of the body, or at the save point */
            if (leaf)
                ;
            else if (a64_frame_shape.is_stack_pointer_leaf) {
                a64_record i = {.opcode = A64_OP_SUBI,
                                .size = 1,
                                .rd = SP,
                                .rn = SP,
                                .immediate = a64_frame_shape.frame_size};

                a64_record_print(c, b, &i, s, e->raw.p);
                if (cfi)
                    common::vtext_format_append(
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
                a64_record i = {.opcode = A64_OP_SUBI,
                                .size = 1,
                                .rd = R_X16,
                                .rn = SP,
                                .immediate = total - 16};
                a64_record a2 = {.opcode = A64_OP_ANDI,
                                 .size = 1,
                                 .rd = SP,
                                 .rn = R_X16,
                                 .immediate =
                                     -static_cast<int64_t>(e->frame_alignment)};

                a64_record_print(c, b, &i, s, e->raw.p);
                a64_record_print(c, b, &a2, s, e->raw.p);
            } else if (total > 16) {
                a64_record i = {.opcode = A64_OP_SUBI,
                                .size = 1,
                                .rd = SP,
                                .rn = SP,
                                .immediate = total - 16};

                a64_record_print(c, b, &i, s, e->raw.p);
            }
            for (int j = 0; j + 1 < ncs; j += 2)
                common::vtext_format_append(
                    b, "\tstp\tx%d, x%d, [%s, #%d]\n",
                    cs[static_cast<size_t>(j)], cs[static_cast<size_t>(j + 1)],
                    a64_frame_shape.is_stack_pointer_leaf ? "sp" : "x29",
                    static_cast<int>(a64_frame_save_offset(csave, j)));
            if (ncs & 1)
                common::vtext_format_append(
                    b, "\tstr\tx%d, [%s, #%d]\n",
                    cs[static_cast<size_t>(ncs - 1)],
                    a64_frame_shape.is_stack_pointer_leaf ? "sp" : "x29",
                    static_cast<int>(a64_frame_save_offset(csave, ncs - 1)));
            for (int p = 0; p < a64_frame_shape.vector_save_bytes / 32; p++) {
                common::vtext_format_append(b, "\tstp\tq%d, q%d, [x29, #%d]\n",
                                            8 + 2 * p, 9 + 2 * p,
                                            32 * p - static_cast<int>(csave));
                if (cfi)
                    common::vtext_format_append(
                        b, "\t.cfi_offset q%d, %d\n\t.cfi_offset q%d, %d\n",
                        8 + 2 * p, 32 * p - static_cast<int>(csave) - 16,
                        9 + 2 * p, 32 * p - static_cast<int>(csave));
            }
            if (cfi)
                for (int j = 0; j < ncs; j++)
                    common::vtext_format_append(
                        b, "\t.cfi_offset w%d, %d\n",
                        cs[static_cast<size_t>(j)],
                        -csave + a64_frame_shape.vector_save_bytes + 8 * j -
                            (a64_frame_shape.is_stack_pointer_leaf ? 0 : 16));
            if (bp)
                common::vtext_string_append(b, "\tmov\tx28, sp\n");
        }
        if (k == e->record_count)
            break;
        const a64_record *i = &e->records[k];

        for (; dj < e->debug_row_count && e->debug_rows[dj].record_index == k;
             dj++) /* (at the save point's marker too: after the prologue) */
            if (dj + 1 == e->debug_row_count ||
                e->debug_rows[dj + 1].record_index !=
                    k) /* the last of several at one place */
                codegen_debug_row_append(e, b, s, dj);
        if (k == kpro)
            continue; /* (the marker) */
        if (far && ((i->opcode == A64_OP_BC && i->condition < 14) ||
                    i->opcode == A64_OP_CBZ || i->opcode == A64_OP_CBNZ)) {
            a64_record n = *i;

            if (n.opcode == A64_OP_BC)
                n.condition ^= 1;
            else {
                if (n.opcode == A64_OP_CBZ) {
                    n.opcode = A64_OP_CBNZ;
                } else {
                    n.opcode = A64_OP_CBZ;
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
        if (i->opcode == A64_OP_NOP && cfi &&
            i->condition >= A64_NOP_CFI_REMEMBER) {
            if (i->condition == A64_NOP_CFI_REMEMBER) {
                common::vtext_string_append(b, "\t.cfi_remember_state\n");
            } else if (i->condition == A64_NOP_CFI_RESTORE) {
                common::vtext_string_append(b, "\t.cfi_restore_state\n");
            } else {
                for (auto entry : common::vspan(cs.data(), ncs))
                    common::vtext_format_append(b, "\t.cfi_restore w%d\n",
                                                entry);
                if (!leaf && !a64_frame_shape.is_stack_pointer_leaf)
                    common::vtext_string_append(
                        b, "\t.cfi_restore w29\n\t.cfi_restore w30\n");
                common::vtext_string_append(b, "\t.cfi_def_cfa wsp, 0\n");
            }
            continue;
        }
        a64_record_print(c, b, i, s, e->raw.p);
    }
    for (; dj < e->debug_row_count; dj++)
        if (dj + 1 == e->debug_row_count)
            codegen_debug_row_append(e, b, s, dj);
    /* epilogue */
    for (int p = 0; p < a64_frame_shape.vector_save_bytes / 32; p++)
        common::vtext_format_append(b, "\tldp\tq%d, q%d, [x29, #%d]\n",
                                    8 + 2 * p, 9 + 2 * p,
                                    32 * p - static_cast<int>(csave));
    for (int k = 0; k + 1 < ncs; k += 2)
        common::vtext_format_append(
            b, "\tldp\tx%d, x%d, [%s, #%d]\n", cs[static_cast<size_t>(k)],
            cs[static_cast<size_t>(k + 1)],
            a64_frame_shape.is_stack_pointer_leaf ? "sp" : "x29",
            static_cast<int>(a64_frame_save_offset(csave, k)));
    if (ncs & 1)
        common::vtext_format_append(
            b, "\tldr\tx%d, [%s, #%d]\n", cs[static_cast<size_t>(ncs - 1)],
            a64_frame_shape.is_stack_pointer_leaf ? "sp" : "x29",
            static_cast<int>(a64_frame_save_offset(csave, ncs - 1)));
    uint32_t tail = a64_tail_ref(e);

    if (leaf)
        ;
    else if (a64_frame_shape.is_stack_pointer_leaf) {
        a64_record i = {.opcode = A64_OP_ADDI,
                        .size = 1,
                        .rd = SP,
                        .rn = SP,
                        .immediate = a64_frame_shape.frame_size};

        a64_record_print(c, b, &i, s, e->raw.p);
    } else
        common::vtext_string_append(
            b, a64_frame_shape.no_move
                   ? "\tldp\tx29, x30, [sp], #16\n"
                   : "\tmov\tsp, x29\n\tldp\tx29, x30, [sp], #16\n");
    if (tail) {
        if (cfi) {
            for (auto entry : common::vspan(cs.data(), ncs))
                common::vtext_format_append(b, "\t.cfi_restore w%d\n", entry);
            if (!leaf && !a64_frame_shape.is_stack_pointer_leaf)
                common::vtext_string_append(
                    b, "\t.cfi_restore w29\n\t.cfi_restore w30\n");
            common::vtext_string_append(b, "\t.cfi_def_cfa wsp, 0\n");
        }
        a64_record i = {
            .opcode = A64_OP_TAIL, .condition = 1, .reference = tail};

        a64_record_print(c, b, &i, s, e->raw.p);
    } else {
        common::vtext_string_append(b, "\tret\n");
    }
    if (cfi)
        common::vtext_string_append(b, "\t.cfi_endproc\n");
    codegen_debug_scopes_store(e, s);
    common::vtext_string_append(b, ".Lfe");
    common::vtext_unsigned_append(b, s);
    common::vtext_string_append(b, ":\n\t.size\t");
    codegen_symbol_name_append(c, b, s);
    common::vtext_string_append(b, ", .Lfe");
    common::vtext_unsigned_append(b, s);
    common::vtext_char_append(b, '-');
    codegen_symbol_name_append(c, b, s);
    common::vtext_char_append(b, '\n');
    if (eh)
        a64_eh_table(e, b, s);
    if (a->constructor) {
        codegen_constructor_entry_append(c, b, s, false);
    }
    if (a->destructor) {
        codegen_constructor_entry_append(c, b, s, true);
    }
    e->unit->record_total += e->record_count;
    e->unit->function_total++;
    em_switch_values_emit(e);
    codegen_chunk_add(e, static_cast<uint64_t>(s) << 1, start);
}

namespace codegen
{
/* an access of the canary's slot, untagged: opt.cpp's slot cells neither forward nor drop it */
static void a64_canary_slot_access(codegen_context *e, int op, int r)
{
    a64_record *i = a64_record_emit(e, op);

    i->size = 3, i->rd = static_cast<uint8_t>(r);
    i->rn = A64_REGISTER_FRAME;
    i->immediate = e->canary_slot;
}

/* -fstack-protector*: the guard into x16 as clang reads it: __stack_chk_guard through the GOT
   (Darwin's ___stack_chk_guard), or the kernel's word at sp_off from a system register */
static void a64_canary_guard_load(codegen_context *e)
{
    const cc::Options *o = e->unit->options;

    if (o->sp_sysreg) { /* (mrs of a named register: as text, no branch in it) */
        common::tbuf *rb = &e->raw;
        size_t st = rb->n;
        const char *reg = "sp_el0";

        if (o->sp_reg)
            reg = o->sp_reg;
        common::vtext_format_append(rb, "\tmrs\tx16, %s\n", reg);
        if (o->sp_off >= 0 && o->sp_off < 32768 && !(o->sp_off & 7))
            common::vtext_format_append(rb, "\tldr\tx16, [x16, #%d]",
                                        o->sp_off);
        else
            common::vtext_format_append(rb, "\tldur\tx16, [x16, #%d]",
                                        o->sp_off);
        a64_record *i = a64_record_emit(e, A64_OP_RAW);
        i->offset = static_cast<int32_t>(st);
        i->reference = static_cast<uint32_t>(rb->n - st);
        return;
    }
    uint32_t ref = CODEGEN_FIXED_REFERENCE(CODEGEN_LIBRARY_STACK_CHK_GUARD);

    codegen_reference_note(e, ref);
    a64_record_emit_symbol(e, A64_OP_LDGOT, 1, 0, R_X16, 0, ref, 0);
    a64_record *l = a64_record_emit(e, A64_OP_LD);
    l->size = 3, l->rd = R_X16, l->rn = R_X16;
}

/* the guard into the canary's slot (e->canary_slot) */
VPRIV void a64_canary_store_emit(codegen_context *e)
{
    a64_canary_guard_load(e);
    a64_canary_slot_access(e, A64_OP_ST, R_X16);
}

/* before a return or a sibling call: the slot against the guard (x16, x17), __stack_chk_fail
   on a difference */
VPRIV void a64_canary_check_emit(codegen_context *e)
{
    uint32_t ok = a64_label_new(e);

    a64_canary_slot_access(e, A64_OP_LD, R_X17);
    a64_canary_guard_load(e);
    a64_record_emit_three_registers(e, A64_OP_SUBS, 1, ZR, R_X16, R_X17);
    a64_branch_condition_emit(e, A64_CONDITION_EQ, ok);
    uint32_t fail = CODEGEN_FIXED_REFERENCE(CODEGEN_LIBRARY_STACK_CHK_FAIL);
    codegen_reference_note(e, fail);
    a64_record_emit(e, A64_OP_BL)->reference = fail;
    a64_label_define_forced(e, ok);
}

} // namespace codegen
