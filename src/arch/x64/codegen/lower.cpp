/* vcc code generator, x86-64: the walker's operations as records (x64.cppm) */
module;

#include <bit>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <atomic>
#include <stdlib.h>
#include "common/literal.h"

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

static constexpr auto X64_RECORD_MAX = 1u << 22;
#define X64_RECORD_BUFFER                                                      \
    ((size_t)X64_RECORD_MAX *                                                  \
     3) /* twoaddr.c adds at most two records per record; the buffers swap */

/* temporaries in the order they are handed out: the argument registers last */
static std::array<const uint8_t, 8> x64_order = {R10, R9,  R8,  Rdi,
                                                 Rsi, Rdx, Rcx, Rax};

X64LoweringContext *x64_context_get(CodegenContext *e)
{
    X64LoweringContext *context = e->x64_context;

    if (!context) {
        context = static_cast<X64LoweringContext *>(calloc(1, sizeof *context));
        context->records = static_cast<Record *>(
            codegen_memory_reserve(X64_RECORD_BUFFER * sizeof(Record)));
        context->two_address_records = static_cast<Record *>(
            codegen_memory_reserve(X64_RECORD_BUFFER * sizeof(Record)));
        context->record_capacity = X64_RECORD_MAX;
        e->x64_context = context;
    }
    return context;
}

/* the worker's records are written once and never read again: their pages go back, the context is freed */
void x64_context_free(CodegenContext *e)
{
    X64LoweringContext *context = e->x64_context;

    if (!context)
        return;
    /* unmapped, not dropped: the pointers go with X, so a dropped range would be reserved for good */
    port::memory_unmap(context->records, X64_RECORD_BUFFER * sizeof(Record));
    port::memory_unmap(context->two_address_records,
                       X64_RECORD_BUFFER * sizeof(Record));
    free(context);
    e->x64_context = nullptr;
}

Record *x64_record_emit(CodegenContext *e, int op)
{
    X64LoweringContext *context = e->x64_context;
    Record *r = nullptr;

    if (!e->is_reachable && op != X64OpLabel) {
        /* unreachable code is not emitted (as arm64): it may name a string or a symbol
		   nobody claimed (note_ref skips them) */
        static thread_local Record sink;

        memset(&sink, 0, sizeof sink);
        sink.opcode = static_cast<uint8_t>(op);
        sink.registers[0] = sink.registers[1] = sink.registers[2] =
            sink.registers[3] = X64RegisterNone;
        return &sink;
    }
    if (context->record_count == context->record_capacity) [[unlikely]]
        codegen_fatal_report(e, e->current_location, "function too large");
    r = &context->records[context->record_count++];
    memset(r, 0, sizeof *r);
    r->opcode = static_cast<uint8_t>(op);
    r->registers[0] = r->registers[1] = r->registers[2] = r->registers[3] =
        X64RegisterNone;
    return r;
}

Record *x64_record_emit_three_registers(CodegenContext *e, int op, int sz,
                                        int r0, int r1, int r2)
{
    Record *i = x64_record_emit(e, op);

    i->size = static_cast<uint8_t>(sz),
    i->registers[0] = static_cast<uint8_t>(r0),
    i->registers[1] = static_cast<uint8_t>(r1),
    i->registers[2] = static_cast<uint8_t>(r2);
    return i;
}

void x64_mov(CodegenContext *e, int rd, int rs)
{
    if (rd != rs)
        x64_record_emit_three_registers(e, X64OpMov, 8, rd, rs,
                                        X64RegisterNone);
}

/* the base register of l's memory operand (ref: its symbol, RIP-relative); a
   symbol reached through the GOT (-fPIC/-fPIE, an undefined weak) is loaded into r11 */
int x64_memory_base_register(CodegenContext *e, const CodegenLvalue *l,
                             uint32_t *ref)
{
    *ref = 0;
    if (l->kind == CodegenLvalueFrame) {
        if (e->x64_context->stack_pointer_frame) {
            return X64RegisterFrame;
        }
        return Rbp;
    }
    if (l->kind != CodegenLvalueSymbol)
        return l->register_number;
    if (reference_kind(l->reference) == CodegenReferenceTlsIe) {
        Record *offset = x64_record_emit(e, X64OpTls);

        offset->condition = 3;
        offset->registers[0] = R11;
        offset->reference = reference_make(CodegenReferenceSymbol,
                                           reference_index(l->reference));
        *ref = reference_make(CodegenReferenceThread, 0);
        return R11;
    }
    if (codegen_symbol_needs_got(e->compile_context, l->reference)) {
        Record *g = x64_record_emit(e, X64OpGot);

        g->size = 8;
        g->registers[0] = R11;
        g->reference = l->reference;
        return R11;
    }
    *ref = l->reference;
    return Rip;
}

void x64_record_emit_memory(CodegenContext *e, int op, int sz, int r,
                            const CodegenLvalue *l, bool sgn)
{
    /* x86 memory displacements are signed 32-bit, but C address offsets are
	   pointer-width. Materialize a full address before the final memory op. */
    if (l->offset < INT32_MIN || l->offset > INT32_MAX) {
        if (op == X64OpSt && r == R11 && l->kind == CodegenLvalueSymbol &&
            codegen_symbol_needs_got(e->compile_context, l->reference))
            codegen_fatal_report(
                e, e->current_location,
                "internal error: a store through the GOT from r11");
        uint32_t live = e->x64_context->temporaries_in_use;
        if (r < 32)
            e->x64_context->temporaries_in_use |= 1u << r;
        if (l->kind == CodegenLvalueRegister && l->register_number < 32)
            e->x64_context->temporaries_in_use |= 1u << l->register_number;
        int address = x64_treg(e), offset = x64_treg(e);
        CodegenLvalue origin = *l;
        /* A negative frame displacement marks a local for the printer's final
		   R12 realignment rewrite. Keep that marker in the address anchor. */
        if (l->kind == CodegenLvalueFrame && l->offset < 0) {
            origin.offset = -1;
        } else {
            origin.offset = 0;
        }
        x64_record_emit_memory(e, X64OpLea, 8, address, &origin, false);
        x64_record_emit_move_immediate(e, offset, l->offset - origin.offset);
        x64_record_emit_three_registers(e, X64OpAdd, 8, address, address,
                                        offset);
        CodegenLvalue at = {.kind = CodegenLvalueRegister,
                            .register_number = static_cast<uint8_t>(address)};
        x64_record_emit_memory(e, op, sz, r, &at, sgn);
        e->x64_context->temporaries_in_use = live;
        return;
    }
    uint32_t ref = 0;
    int base = x64_memory_base_register(e, l, &ref);
    Record *i = nullptr;

    if (base == R11 && l->kind == CodegenLvalueSymbol && op == X64OpSt &&
        r == R11)
        codegen_fatal_report(
            e, e->current_location,
            "internal error: a store through the GOT from r11");
    i = x64_record_emit(e, op);

    i->size = static_cast<uint8_t>(sz);
    i->condition = sgn;
    i->offset = static_cast<int32_t>(l->offset);
    i->registers[1] = static_cast<uint8_t>(base);
    i->reference = ref;
    if (op == X64OpSt)
        i->registers[2] = static_cast<uint8_t>(r);
    else
        i->registers[0] = static_cast<uint8_t>(r);
}

/* ---------------- registers ---------------- */

int x64_treg(CodegenContext *e)
{
    X64LoweringContext *context = e->x64_context;

    for (auto entry : x64_order)
        if (!(context->temporaries_in_use & (1u << entry))) {
            context->temporaries_in_use |= 1u << entry;
            return entry;
        }
    if (context->asm_callee_saved) {
        /* an asm that clobbers every temporary (call_on_stack): its operands in callee-saved
		   registers, as clang (the prologue saves them) */
        static const auto cs =
            std::to_array<const int>({Rbx, R12, R13, R14, R15});

        for (int c : cs)
            if (!(context->temporaries_in_use & (1u << c))) {
                context->temporaries_in_use |= 1u << c;
                x64_callee_save_use(e, c);
                return c;
            }
    }
    codegen_fatal_report(e, e->current_location,
                         "x86-64: expression too complex (out of registers)");
}

bool x64_target_has_feature(CodegenContext *e, unsigned feature)
{
    uint32_t fn = 0;
    if (e->walk_state->inline_call) {
        fn = e->walk_state->inline_call->function;
    } else {
        fn = e->walk_state->function_symbol;
    }
    return x86_feature_has(cc::x86_features_get(e->compile_context, fn),
                           feature);
}

bool x64_target_has_no_simd(CodegenContext *e)
{
    return !x64_target_has_feature(e, X86_FEATURE_SSE2);
}

bool x64_target_has_no_x87(CodegenContext *e)
{
    return !x64_target_has_feature(e, X86_FEATURE_X87);
}

void x64_nofp(CodegenContext *e)
{
    if (x64_target_has_no_simd(e))
        codegen_fatal_report(e, e->current_location,
                             "x86-64: floating point with -mgeneral-regs-only "
                             "or -mno-sse is not supported");
}

/* ---------------- memory ---------------- */

void x64_record_emit_move_immediate(CodegenContext *e, int r, int64_t v)
{
    x64_record_emit_three_registers(e, X64OpMovi, 8, r, X64RegisterNone,
                                    X64RegisterNone)
        ->immediate = v;
}

/* ---------------- integer operations ---------------- */

/* ---------------- comparisons ---------------- */

/* ---------------- control ---------------- */

/* -g: a line-table row at the next record (arm64's codegen_debug_row_add, on x86's records) */
void x64_dbgrow(CodegenContext *e, uint32_t loc)
{
    uint32_t file = 0, line = 0, col = 0, nin = e->x64_context->record_count;
    uint32_t inline_call = codegen::debug_location_decode(e, &loc);

    if (!codegen_debug_location_get(e, loc, &file, &line, &col))
        return;
    if (!e->debug_rows.empty() &&
        !e->debug_rows[e->debug_rows.size() - 1].mark &&
        e->debug_rows[e->debug_rows.size() - 1].record_index >= nin)
        e->debug_rows.pop_back(); /* nothing emitted for the previous one */
    e->debug_rows.push_back(VCC_LITERAL(struct CodegenDebugRow, nin, file, line,
                                        col, inline_call, 0));
}

void x64_label(CodegenContext *e, uint32_t l)
{
    e->is_reachable = true;
    x64_record_emit(e, X64OpLabel)->label = l;
    walk_array_elements_clear(e, UINT32_MAX);
    /* (other edges come in: element values unknown) */ /* (the walker skips label-free statements after a jump) */
}
void x64_jump(CodegenContext *e, uint32_t l)
{
    x64_record_emit(e, X64OpJmp)->label = l;
}
void x64_named(CodegenContext *e, uint32_t ref)
{
    x64_record_emit(e, X64OpNamed)->reference = ref;
}

/* ---------------- the function ---------------- */

void x64_begin(CodegenContext *e, uint32_t s)
{
    X64LoweringContext *context = x64_context_get(e);

    context->record_count = 0;
    context->msfn =
        cc::func_abi(e->compile_context, e->compile_context->syms[s].ty) ==
        cc::FunctionAbi::Ms;
    /* (a naked function's assembly makes its frame, if it has one) */
    context->winframe =
        (target_is_win64(e->compile_context) || context->msfn) &&
        !codegen_function_is_naked(e->compile_context, s);
    context->csmask = 0;
    context->allocated_callee_saved = 0;
    context->wsave = 0;
    context->stack_pointer_frame = false;
    context->frame_size = context->stack_pointer_delta = 0;
    context->float_pool_count = 0;
    context->vector_pool_count = 0;
    context->temporaries_in_use = 0;
    context->outstanding_pushes = 0;
    e->discarded_scalar = false;
    memset(context->callee_save_slots, 0, sizeof context->callee_save_slots);
    memset(context->vector_save_slots, 0, sizeof context->vector_save_slots);
    context->vector_save_bytes = 0;
    context->pushed_registers = context->push_room = 0;
    e->debug_rows.clear();
    e->raw.n = 0;
    e->asm_statement_count = 0;
}

/* the first bytes of a frame from rsp are for `saved`, the allocator's callee-saved registers: a push
   is a byte or two where a store is five.  In front of any other slot; one of them is in the
   eight bytes that align the frame. */
void x64_pushes_reserve(CodegenContext *e, uint64_t saved)
{
    X64LoweringContext *context = e->x64_context;
    constexpr uint64_t general = 0xffff;

    context->push_room = static_cast<uint32_t>(std::popcount(saved & general));
    if (context->push_room > 1)
        walk_slot_permanent(e, uint64_t{8} * (context->push_room - 1), 8);
}

struct X64CompactDebug {
    CodegenContext *context;
    uint32_t cursor;
};

static void x64_compact_remap(void *ctx, uint32_t old, uint32_t next)
{
    auto *d = static_cast<X64CompactDebug *>(ctx);

    codegen_debug_rows_remap(d->context, &d->cursor, old, next);
}

/*
 * [ext:gnu_attributes] preserve_most and preserve_all (ast_preserve): the
 * registers beyond System V's callee-saved ones that the function gives back as
 * it found them, saved whatever the body writes (a callee of the C convention
 * writes them all).  Those the result is in stay the result's; a result in
 * memory leaves rax as the caller had it (clang).
 */
static void x64_preserved_registers_save(CodegenContext *e, uint32_t s,
                                         uint32_t result)
{
    cc::Unit *c = e->compile_context;
    X64LoweringContext *context = e->x64_context;
    AstPreserve preserve = codegen_symbol_attributes(c, s)->preserve;

    if (preserve == AstPreserve::Nothing)
        return;
    if (context->interrupt)
        codegen_fatal_report(e, c->syms[s].loc,
                             "x86-64: preserve_most and preserve_all are not "
                             "supported with this calling convention");
    static const auto general =
        std::to_array<const uint8_t>({Rax, Rcx, Rdx, Rsi, Rdi, R8, R9, R10});

    for (uint8_t r : general)
        if (!(result >> r & 1))
            context->callee_save_slots[r] = walk_slot_permanent(e, 8, 8);
    if (preserve != AstPreserve::All || x64_target_has_no_simd(e))
        return;
    context->vector_save_bytes = 16;
    if (x86_feature_has(cc::x86_features_get(c, s), X86_FEATURE_AVX))
        context->vector_save_bytes = 32;
    for (int r = 0; r < 16; r++)
        if (!(result >> (Xmm0 + r) & 1))
            context->vector_save_slots[r] =
                walk_slot_permanent(e, context->vector_save_bytes, 16);
}

/* the save slots of the allocator's callee-saved registers, once the records are final */
static void x64_allocated_registers_save(CodegenContext *e)
{
    const uint64_t saved = e->x64_context->allocated_callee_saved;

    if (!saved)
        return;
    const uint64_t written = x64_registers_written(e);
    for (int r = 0; r < 32; r++)
        if (saved & written & UINT64_C(1) << r) {
            x64_callee_save_use(e, r);
            /* (x64_two_address_convert judged the body before there was a slot) */
            e->x64_context->frame_free = false;
        }
}

void x64_finish(CodegenContext *e, uint32_t s, uint32_t result)
{
    static const RecordLayout layout = {
        .stride = sizeof(Record),
        .op_offset = offsetof(Record, opcode),
        .label_offset = offsetof(Record, label),
        .jump_op = X64OpJmp,
        .label_op = X64OpLabel,
    };
    common::Buffer *b = &e->out;
    size_t start = 0;
    X64CompactDebug d = {.context = e, .cursor = 0};

    if (e->x64_context->temporaries_in_use)
        codegen_fatal_report(
            e, e->current_location,
            "internal error: x86-64 temporaries left live (%#x)",
            e->x64_context->temporaries_in_use);
    if (e->unit->options->opt >= 1 && !e->unit->cleanups_disabled)
        e->x64_context->record_count = record_unreachable_remove(
            e->x64_context->records, e->x64_context->record_count,
            sizeof(Record), offsetof(Record, opcode), x64_flow_table(),
            X64OpCount, !e->debug_rows.empty() ? x64_compact_remap : nullptr,
            &d);
    d.cursor = 0;
    e->x64_context->result_registers = result;
    x64_preserved_registers_save(e, s, result);
    /* (every level: clang's -O0 instruction selection emits no jump to the next block either) */
    e->x64_context->record_count = record_fallthrough_drop(
        e->x64_context->records, e->x64_context->record_count, &layout,
        !e->debug_rows.empty() ? x64_compact_remap : nullptr, &d);
    if (e->unit->options->opt >= 1 && !e->unit->cleanups_disabled)
        x64_dead(e);
    x64_two_address_convert(e);
    if (e->unit->options->opt >= 1 && !e->unit->cleanups_disabled)
        x64_zero_idioms(e);
    if (e->unit->options->opt >= 1)
        x64_loops_align(e);
    x64_allocated_registers_save(e);
    b->n = (b->n + 7) & ~static_cast<size_t>(7);
    start = b->n;
    codegen_symbol_header_append(e, b, s, true, "\t.text\n", 16);
    x64_function_print(e, b, s);
    size_t text = codegen_item_open(e, CodegenItemText);
    if (e->unit->options->pfe_n && !target_is_win64(e->compile_context)) {
        /* the patchable entry's address (the M nops before it, else the entry itself) */
        common::vtext_string_append(
            b,
            "\t.pushsection\t__patchable_function_entries,\"awo\",@progbits,");
        codegen_symbol_name_append(e->compile_context, b, s);
        common::vtext_string_append(b, "\n\t.p2align\t3\n\t.quad\t");
        if (e->unit->options->pfe_m) {
            common::vtext_string_append(b, ".Lpfe");
            common::vtext_unsigned_append(b, s);
        } else {
            codegen_symbol_name_append(e->compile_context, b, s);
        }
        common::vtext_string_append(b, "\n\t.popsection\n");
    }
    {
        const Attrs *a = codegen_symbol_attributes(e->compile_context, s);

        if (a->constructor)
            codegen_constructor_entry_append(e->compile_context, b, s, false);
        if (a->destructor)
            codegen_constructor_entry_append(e->compile_context, b, s, true);
    }
    codegen_item_close(e, text);
    e->unit->function_total++;
    function_data_emit(e);
    codegen_chunk_add(e, static_cast<uint64_t>(s) << 1, start);
}

/* HACK: a function's items after its header, kept for another that is the same but for its symbols.
   `piece`s of text: as they are, symbol k's name, or the function's number */
struct HackPiece { uint32_t kind, at, n; }; /* 0: bytes [at, at + n); 1: name `at`; 2: the number; 3: an item of kind `at`; 4: its end; 5: records [at, n) */
struct HackPatch { uint32_t record, name; };
struct HackChunk {
    common::vector<char> bytes;
    common::vector<HackPiece> pieces;
    common::vector<HackPatch> patches;
    HackShapeState state;
};
const HackShapeState *hack_chunk_state(const HackChunk *chunk) { return &chunk->state; }
void hack_shape_item_append(CodegenContext *e, uint32_t s, const HackShapeState *state)
{
    const size_t item = codegen_item_open(e, CodegenItemHackShape);
    auto *h = static_cast<HackShapeItem *>(codegen_item_room_need(e, sizeof(HackShapeItem)));
    *h = {.state = state, .count = e->hack_name_count, .own = s};
    memcpy(codegen_item_room_need(e, e->hack_name_count * 4), e->hack_names, e->hack_name_count * 4);
    codegen_item_close(e, item);
}
static std::atomic<uint32_t> hack_refused[8];
#ifdef HACK_TIMED
static struct HackRefusals { ~HackRefusals() { for (int i = 0; i < 8; i++) fprintf(stderr, "PHASE replay-refused-%d 0 %u\n", i, hack_refused[i].load()); } } hack_refusals;
#endif
static uint32_t hack_name_find(const CodegenContext *e, uint32_t reference)
{
    for (uint32_t k = 0; k < e->hack_name_count; k++)
        if (e->hack_names[k] == reference) return k;
    return UINT32_MAX;
}
static bool hack_word(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '$'; }

static bool hack_text_split(CodegenContext *e, uint32_t s, const char *q, size_t n, HackChunk *made, common::Buffer *names, const uint32_t *ends)
{
    const auto literal = [&](size_t from, size_t to) {
        if (to == from) return;
        made->pieces.push_back({0, static_cast<uint32_t>(made->bytes.size()), static_cast<uint32_t>(to - from)});
        for (size_t i = from; i < to; i++) made->bytes.push_back(q[i]);
    };
    size_t kept = 0;
    bool first = true; /* (the line's directive or mnemonic, or a label) */
    for (size_t i = 0; i < n;) {
        const char c = q[i];
        if (c == '\n') { first = true; i++; continue; }
        if (c == '#') { while (i < n && q[i] != '\n') i++; continue; }
        const bool quoted = c == '"'; /* (a name with a $, quotes and all) */
        if (!quoted && !hack_word(c)) { i++; continue; }
        size_t j = i + quoted;
        while (j < n && (quoted ? q[j] != '"' : hack_word(q[j]))) j++;
        j += quoted;
        if (j > n) return hack_refused[0]++, false;
        const bool label = first && i > 0 ? q[i - 1] == '\n' : first;
        const bool own = q[i] == '.' && q[i + 1] == 'L';
        const bool plain = (first && !label) || (i && (q[i - 1] == '%' || q[i - 1] == '@')) || (c >= '0' && c <= '9') || (c == '$' && !own);
        first = false;
        if (own) {
            size_t d = i + 2;
            while (d < j && !(q[d] >= '0' && q[d] <= '9')) d++;
            size_t z = d; uint64_t v = 0;
            while (z < j && q[z] >= '0' && q[z] <= '9') v = v * 10 + static_cast<uint64_t>(q[z++] - '0');
            if (d == z || v != s) return hack_refused[1]++, false;
            literal(kept, d); made->pieces.push_back({2, 0, 0}); kept = z;
        } else if (!plain) {
            uint32_t k = 0;
            for (; k < e->hack_name_count; k++) {
                const uint32_t from = k ? ends[k - 1] : 0;
                if (ends[k] - from == j - i && !memcmp(names->p + from, q + i, j - i)) break;
            }
            if (k == e->hack_name_count) return hack_refused[2]++, false;
            literal(kept, i); made->pieces.push_back({1, k, 0}); kept = j;
        }
        i = j;
    }
    literal(kept, n);
    return true;
}

const HackChunk *x64_hack_chunk_save(CodegenContext *e, uint32_t s, size_t start)
{
    common::Buffer names = {.p = nullptr};
    std::array<uint32_t, 256> ends;
    for (uint32_t k = 0; k < e->hack_name_count; k++) {
        codegen_symbol_name_append(e->compile_context, &names, e->hack_names[k]);
        ends[k] = static_cast<uint32_t>(names.n);
    }
    auto *made = static_cast<HackChunk *>(calloc(1, sizeof(HackChunk))); /* (all zero is empty) */
    bool ok = true, body = false;
    for (size_t at = start; ok && at < e->out.n;) {
        const auto *it = reinterpret_cast<const CodegenItem *>(e->out.p + at);
        const char *q = reinterpret_cast<const char *>(it + 1);
        at += sizeof *it + ((it->length + 7) & ~7u);
        if (!body) { body = it->kind == CodegenItemSymbolHeader; continue; }
        made->pieces.push_back({3, it->kind, 0});
        if (it->kind == CodegenItemText)
            ok = hack_text_split(e, s, q, it->length, made, &names, ends.data());
        else if (it->kind == CodegenItemX64) {
            const auto *r = reinterpret_cast<const Record *>(q + 8);
            const uint32_t count = static_cast<uint32_t>((it->length - 8) / sizeof *r), first = made->patches.size();
            made->pieces.push_back({0, static_cast<uint32_t>(made->bytes.size()), it->length});
            for (uint32_t i = 0; i < it->length; i++) made->bytes.push_back(q[i]);
            for (uint32_t i = 0; i < count && ok; i++) {
                if (r[i].opcode != X64OpCall && !(r[i].registers[1] == Rip && reference_kind(r[i].reference) == CodegenReferenceSymbol)) continue;
                if (reference_kind(r[i].reference) != CodegenReferenceSymbol) continue;
                const uint32_t k = hack_name_find(e, r[i].reference);
                if (k != UINT32_MAX) made->patches.push_back({i, k});
            }
            made->pieces.push_back({5, first, static_cast<uint32_t>(made->patches.size())});
        } else
            ok = (hack_refused[3]++, false);
        made->pieces.push_back({4, 0, 0});
    }
    free(names.p);
    if (ok && body) return made;
    made->bytes.release(); made->pieces.release(); made->patches.release(); free(made);
    return nullptr;
}

void x64_hack_chunk_replay(CodegenContext *e, uint32_t s, const HackChunk *was)
{
    common::Buffer *b = &e->out;
    b->n = (b->n + 7) & ~static_cast<size_t>(7);
    const size_t start = b->n;
    codegen_symbol_header_append(e, b, s, true, "\t.text\n", 16);
    hack_shape_item_append(e, s, &was->state);
    size_t item = 0;
    for (const HackPiece &p : was->pieces) {
        switch (p.kind) {
        case 0: memcpy(codegen_item_room_need(e, p.n), &was->bytes[p.at], p.n); break;
        case 1: codegen_symbol_name_append(e->compile_context, b, e->hack_names[p.at]); break;
        case 2: common::vtext_unsigned_append(b, s); break;
        case 3: item = codegen_item_open(e, p.at); break;
        case 4: codegen_item_close(e, item); break;
        default: {
            char *q = b->p + item + sizeof(CodegenItem);
            *reinterpret_cast<uint32_t *>(q) = s;
            auto *r = reinterpret_cast<Record *>(q + 8);
            for (uint32_t i = p.at; i < p.n; i++) r[was->patches[i].record].reference = e->hack_names[was->patches[i].name];
        }
        }
    }
    e->unit->function_total++;
    codegen_chunk_add(e, static_cast<uint64_t>(s) << 1, start);
}

/* ---------------- builtins ---------------- */

/* ---------------- atomics (sequentially consistent: x86 orders the rest) ---------------- */

void x64_debugtrap(CodegenContext *e, uint32_t immediate)
{
    static constexpr char text[] = "\tint3\n";
    Record *r = x64_record_emit(e, X64OpRaw);

    (void)immediate;
    r->offset = static_cast<int32_t>(e->raw.n);
    r->reference = static_cast<uint32_t>(sizeof text - 1);
    common::vtext_string_append(&e->raw, text);
}
} // namespace codegen

} // extern "C++"
