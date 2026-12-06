/* vcc code generator, x86-64: the walker's operations as records (x64-internal.h) */
#include <array>
#include "common/literal.h"
#include "x64-internal.h"
#include "common/span.h"

constexpr auto X64_RECORD_MAX = 1u << 22;
#define X64_RECORD_BUFFER                                                      \
    ((size_t)X64_RECORD_MAX *                                                  \
     3) /* twoaddr.c adds at most two records per record; the buffers swap */

/* temporaries in the order they are handed out: the argument registers last */
static std::array<const uint8_t, 8> x64_order = {R10, R9,  R8,  RDI,
                                                 RSI, RDX, RCX, RAX};

VPRIV x64_lowering_context *x64_context_get(codegen_context *e)
{
    x64_lowering_context *X = e->x64_context;

    if (!X) {
        X = static_cast<x64_lowering_context *>(calloc(1, sizeof *X));
        X->records = static_cast<record *>(
            codegen_memory_reserve(X64_RECORD_BUFFER * sizeof(record)));
        X->two_address_records = static_cast<record *>(
            codegen_memory_reserve(X64_RECORD_BUFFER * sizeof(record)));
        X->record_capacity = X64_RECORD_MAX;
        e->x64_context = X;
    }
    return X;
}

VPRIV record *x64_record_emit(codegen_context *e, int op)
{
    x64_lowering_context *X = e->x64_context;
    record *r;

    if (!e->is_reachable && op != X64_OP_LABEL) {
        /* unreachable code is not emitted (as arm64): it may name a string or a symbol
		   nobody claimed (note_ref skips them) */
        static _Thread_local record sink;

        memset(&sink, 0, sizeof sink);
        sink.opcode = static_cast<uint8_t>(op);
        sink.registers[0] = sink.registers[1] = sink.registers[2] =
            sink.registers[3] = X64_REGISTER_NONE;
        return &sink;
    }
    if (X->record_count == X->record_capacity) [[unlikely]]
        codegen_fatal_report(e, e->current_location, "function too large");
    r = &X->records[X->record_count++];
    memset(r, 0, sizeof *r);
    r->opcode = static_cast<uint8_t>(op);
    r->registers[0] = r->registers[1] = r->registers[2] = r->registers[3] =
        X64_REGISTER_NONE;
    return r;
}

VPRIV record *x64_record_emit_three_registers(codegen_context *e, int op,
                                              int sz, int r0, int r1, int r2)
{
    record *i = x64_record_emit(e, op);

    i->size = static_cast<uint8_t>(sz),
    i->registers[0] = static_cast<uint8_t>(r0),
    i->registers[1] = static_cast<uint8_t>(r1),
    i->registers[2] = static_cast<uint8_t>(r2);
    return i;
}

VPRIV void x64_mov(codegen_context *e, int rd, int rs)
{
    if (rd != rs)
        x64_record_emit_three_registers(e, X64_OP_MOV, 8, rd, rs,
                                        X64_REGISTER_NONE);
}

/* the base register of l's memory operand (ref: its symbol, RIP-relative); a
   symbol reached through the GOT (-fPIC/-fPIE, an undefined weak) is loaded into r11 */
VPRIV int x64_memory_base_register(codegen_context *e, const codegen_lvalue *l,
                                   uint32_t *ref)
{
    *ref = 0;
    if (l->kind == CODEGEN_LVALUE_FRAME) {
        if (e->x64_context->stack_pointer_frame) {
            return X64_REGISTER_FRAME;
        } else {
            return RBP;
        }
    }
    if (l->kind != CODEGEN_LVALUE_SYMBOL)
        return l->register_number;
    if (codegen_symbol_needs_got(e->compile_context, l->reference)) {
        record *g = x64_record_emit(e, X64_OP_GOT);

        g->size = 8;
        g->registers[0] = R11;
        g->reference = l->reference;
        return R11;
    }
    *ref = l->reference;
    return RIP;
}

VPRIV void x64_record_emit_memory(codegen_context *e, int op, int sz, int r,
                                  const codegen_lvalue *l, bool sgn)
{
    /* x86 memory displacements are signed 32-bit, but C address offsets are
	   pointer-width. Materialize a full address before the final memory op. */
    if (l->offset < INT32_MIN || l->offset > INT32_MAX) {
        if (op == X64_OP_ST && r == R11 && l->kind == CODEGEN_LVALUE_SYMBOL &&
            codegen_symbol_needs_got(e->compile_context, l->reference))
            codegen_fatal_report(
                e, e->current_location,
                "internal error: a store through the GOT from r11");
        uint32_t live = e->x64_context->temporaries_in_use;
        if (r < 32)
            e->x64_context->temporaries_in_use |= 1u << r;
        if (l->kind == CODEGEN_LVALUE_REGISTER && l->register_number < 32)
            e->x64_context->temporaries_in_use |= 1u << l->register_number;
        int address = x64_treg(e), offset = x64_treg(e);
        codegen_lvalue origin = *l;
        /* A negative frame displacement marks a local for the printer's final
		   R12 realignment rewrite. Keep that marker in the address anchor. */
        if (l->kind == CODEGEN_LVALUE_FRAME && l->offset < 0) {
            origin.offset = -1;
        } else {
            origin.offset = 0;
        }
        x64_record_emit_memory(e, X64_OP_LEA, 8, address, &origin, false);
        x64_record_emit_move_immediate(e, offset, l->offset - origin.offset);
        x64_record_emit_three_registers(e, X64_OP_ADD, 8, address, address,
                                        offset);
        codegen_lvalue at = {.kind = CODEGEN_LVALUE_REGISTER,
                             .register_number = static_cast<uint8_t>(address)};
        x64_record_emit_memory(e, op, sz, r, &at, sgn);
        e->x64_context->temporaries_in_use = live;
        return;
    }
    uint32_t ref;
    int base = x64_memory_base_register(e, l, &ref);
    record *i;

    if (base == R11 && l->kind == CODEGEN_LVALUE_SYMBOL && op == X64_OP_ST &&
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
    if (op == X64_OP_ST)
        i->registers[2] = static_cast<uint8_t>(r);
    else
        i->registers[0] = static_cast<uint8_t>(r);
}

/* ---------------- registers ---------------- */

VPRIV int x64_treg(codegen_context *e)
{
    x64_lowering_context *X = e->x64_context;

    for (auto entry : x64_order)
        if (!(X->temporaries_in_use & (1u << entry))) {
            X->temporaries_in_use |= 1u << entry;
            return entry;
        }
    if (X->asm_callee_saved) {
        /* an asm that clobbers every temporary (call_on_stack): its operands in callee-saved
		   registers, as clang (the prologue saves them) */
        static const auto cs =
            std::to_array<const int>({RBX, R12, R13, R14, R15});

        for (int c : cs)
            if (!(X->temporaries_in_use & (1u << c))) {
                X->temporaries_in_use |= 1u << c;
                x64_callee_save_use(e, c);
                return c;
            }
    }
    codegen_fatal_report(e, e->current_location,
                         "x86-64: expression too complex (out of registers)");
}

VPRIV bool x64_target_has_no_simd(codegen_context *e)
{
    uint32_t fn;
    if (e->walk_state->inline_call) {
        fn = e->walk_state->inline_call->function;
    } else {
        fn = e->walk_state->function_symbol;
    }
    return !x86_feature_has(cc::x86_features_get(e->compile_context, fn),
                            X86_FEATURE_SSE2);
}

VPRIV void x64_nofp(codegen_context *e)
{
    if (x64_target_has_no_simd(e))
        codegen_fatal_report(e, e->current_location,
                             "x86-64: floating point with -mgeneral-regs-only "
                             "or -mno-sse is not supported (PLAN-x86.md X3)");
}

/* ---------------- memory ---------------- */

VPRIV void x64_record_emit_move_immediate(codegen_context *e, int r, int64_t v)
{
    x64_record_emit_three_registers(e, X64_OP_MOVI, 8, r, X64_REGISTER_NONE,
                                    X64_REGISTER_NONE)
        ->immediate = v;
}

/* ---------------- integer operations ---------------- */

/* ---------------- comparisons ---------------- */

/* ---------------- control ---------------- */

/* -g: a line-table row at the next record (arm64's codegen_debug_row_add, on x86's records) */
VPRIV void x64_dbgrow(codegen_context *e, uint32_t loc)
{
    uint32_t file, line, col, nin = e->x64_context->record_count;

    if (!codegen_debug_location_get(e, loc, &file, &line, &col))
        return;
    if (e->debug_row_count &&
        e->debug_rows[e->debug_row_count - 1].record_index >= nin)
        e->debug_row_count--; /* nothing emitted for the previous one */
    if (e->debug_row_count == e->debug_row_capacity) {
        if (e->debug_row_capacity) {
            e->debug_row_capacity = 2 * e->debug_row_capacity;
        } else {
            e->debug_row_capacity = 256;
        }
        e->debug_rows = static_cast<codegen_debug_row *>(realloc(
            e->debug_rows, e->debug_row_capacity * sizeof *e->debug_rows));
    }
    e->debug_rows[e->debug_row_count++] =
        VCC_LITERAL(struct codegen_debug_row, nin, file, line, col);
}

VPRIV void x64_label(codegen_context *e, uint32_t l)
{
    e->is_reachable = true;
    x64_record_emit(e, X64_OP_LABEL)->label = l;
    walk_array_elements_clear(e, UINT32_MAX);
    /* (other edges come in: element values unknown) */ /* (the walker skips label-free statements after a jump) */
}
VPRIV void x64_jump(codegen_context *e, uint32_t l)
{
    x64_record_emit(e, X64_OP_JMP)->label = l;
}
VPRIV void x64_named(codegen_context *e, uint32_t ref)
{
    x64_record_emit(e, X64_OP_NAMED)->reference = ref;
}

/* ---------------- the function ---------------- */

VPRIV void x64_begin(codegen_context *e, uint32_t s)
{
    x64_lowering_context *X = x64_context_get(e);

    X->record_count = 0;
    X->msfn = cc::func_abi(e->compile_context,
                           e->compile_context->syms[s].ty) == cc::CC_FNABI_MS;
    X->winframe = CODEGEN_IS_WIN64(e->compile_context) || X->msfn;
    X->csmask = 0;
    X->wsave = 0;
    X->stack_pointer_frame = false;
    X->frame_size = X->stack_pointer_delta = 0;
    X->temporaries_in_use = 0;
    X->outstanding_pushes = 0;
    e->discarded_scalar = false;
    memset(X->callee_save_slots, 0, sizeof X->callee_save_slots);
    memset(X->vector_save_slots, 0, sizeof X->vector_save_slots);
    X->vector_save_bytes = 0;
    e->debug_row_count = 0;
    e->raw.n = 0;
    e->asm_statement_count = 0;
}

struct x64_compact_debug {
    codegen_context *context;
    uint32_t cursor;
};

static void x64_compact_remap(void *ctx, uint32_t old, uint32_t next)
{
    auto *d = static_cast<x64_compact_debug *>(ctx);

    codegen_debug_rows_remap(d->context, &d->cursor, old, next);
}

/*
 * [ext:gnu_attributes] preserve_most and preserve_all (ast_preserve): the
 * registers beyond System V's callee-saved ones that the function gives back as
 * it found them, saved whatever the body writes (a callee of the C convention
 * writes them all).  Those the result is in stay the result's; a result in
 * memory leaves rax as the caller had it (clang).
 */
static void x64_preserved_registers_save(codegen_context *e, uint32_t s)
{
    cc::Context *c = e->compile_context;
    x64_lowering_context *X = e->x64_context;
    ast_preserve preserve = codegen_symbol_attributes(c, s)->preserve;

    if (preserve == AST_PRESERVE_NOTHING)
        return;
    if (X->winframe || X->interrupt)
        codegen_fatal_report(e, c->syms[s].loc,
                             "x86-64: preserve_most and preserve_all are not "
                             "supported with this calling convention");
    uint32_t result = x64_abi_result_registers(e, T(c, c->syms[s].ty)->base);
    static const auto general =
        std::to_array<const uint8_t>({RAX, RCX, RDX, RSI, RDI, R8, R9, R10});

    for (uint8_t r : general)
        if (!(result >> r & 1))
            X->callee_save_slots[r] = walk_slot_permanent(e, 8, 8);
    if (preserve != AST_PRESERVE_ALL || x64_target_has_no_simd(e))
        return;
    X->vector_save_bytes = 16;
    if (x86_feature_has(cc::x86_features_get(c, s), X86_FEATURE_AVX))
        X->vector_save_bytes = 32;
    for (int r = 0; r < 16; r++)
        if (!(result >> (XMM0 + r) & 1))
            X->vector_save_slots[r] =
                walk_slot_permanent(e, X->vector_save_bytes, 16);
}

VPRIV void x64_finish(codegen_context *e, uint32_t s)
{
    static const record_layout layout = {
        .stride = sizeof(record),
        .op_offset = offsetof(record, opcode),
        .label_offset = offsetof(record, label),
        .jump_op = X64_OP_JMP,
        .label_op = X64_OP_LABEL,
    };
    common::tbuf *b = &e->out;
    size_t start;
    x64_compact_debug d = {.context = e, .cursor = 0};

    if (e->x64_context->temporaries_in_use)
        codegen_fatal_report(
            e, e->current_location,
            "internal error: x86-64 temporaries left live (%#x)",
            e->x64_context->temporaries_in_use);
    if (e->unit->options->opt >= 1 && !e->unit->cleanups_disabled)
        e->x64_context->record_count = record_unreachable_remove(
            e->x64_context->records, e->x64_context->record_count,
            sizeof(record), offsetof(record, opcode), x64_flow_table(),
            X64_OP_COUNT, e->debug_row_count ? x64_compact_remap : nullptr, &d);
    d.cursor = 0;
    x64_preserved_registers_save(e, s);
    if (e->unit->options->opt >= 1)
        e->x64_context->record_count = record_fallthrough_drop(
            e->x64_context->records, e->x64_context->record_count, &layout,
            e->debug_row_count ? x64_compact_remap : nullptr, &d);
    if (e->unit->options->opt >= 1 && !e->unit->cleanups_disabled)
        x64_dead(e);
    x64_two_address_convert(e);
    if (e->unit->options->opt >= 1 && !e->unit->cleanups_disabled)
        x64_zero_idioms(e);
    b->n = (b->n + 7) & ~static_cast<size_t>(7);
    start = b->n;
    codegen_symbol_header_append(e, b, s, true, "\t.text\n", 16);
    x64_function_print(e, b, s);
    size_t text = codegen_item_open(e, CODEGEN_ITEM_TEXT);
    if (e->unit->options->pfe_n && !CODEGEN_IS_WIN64(e->compile_context)) {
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
        const attrs *a = codegen_symbol_attributes(e->compile_context, s);

        if (a->constructor)
            codegen_constructor_entry_append(e->compile_context, b, s, false);
        if (a->destructor)
            codegen_constructor_entry_append(e->compile_context, b, s, true);
    }
    codegen_item_close(e, text);
    e->unit->function_total++;
    em_switch_values_emit(e);
    codegen_chunk_add(e, static_cast<uint64_t>(s) << 1, start);
}

/* ---------------- builtins ---------------- */

/* ---------------- atomics (sequentially consistent: x86 orders the rest) ---------------- */

namespace codegen
{
VPRIV void x64_debugtrap(codegen_context *e, uint32_t immediate)
{
    static const char text[] = "\tint3\n";
    record *r = x64_record_emit(e, X64_OP_RAW);

    (void)immediate;
    r->offset = static_cast<int32_t>(e->raw.n);
    r->reference = static_cast<uint32_t>(sizeof text - 1);
    common::vtext_string_append(&e->raw, text);
}
} // namespace codegen
