/*
 * WebAssembly lowering: a function.  VIR, canonical, to the assembler's text
 * (LLVM's syntax, arch/wasm/as): the symbol's header, .functype, the locals
 * and the body.
 *
 * The frame.  When the function has slots, outgoing arguments in memory or
 * calls alloca, it takes its frame below __stack_pointer at entry and puts
 * the pointer back at each return.
 */
module;

#include "port/jump.h"
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/attributes.h"

module codegen;

import :internal;
import :wasm_lowering;
import :walk;

extern "C++" {

namespace codegen
{
namespace wasm
{

VNORETURN VCOLD void fail(Lowering *lowering, const char *what)
{
    CodegenContext *e = lowering->context;

    if (what)
        snprintf(e->vir_builder->failure_detail,
                 sizeof e->vir_builder->failure_detail, "%s", what);
    e->vir_failure_reason = virbuild_failure(VirbuildFailureWasmLowering);
    VLONGJMP(e->bail_jump, 3);
}

/* a br's arguments to the target's parameters, all read before any is
   written (one may be another's source) */
static void block_arguments_move(Lowering *lowering, const vir::Insn *in)
{
    const vir::Function *f = lowering->function;
    const vir::Block *target = &f->blocks[in->a];

    if (!target->parameter_count)
        return;
    for (uint32_t k = 0; k < target->parameter_count; k++) {
        uint32_t argument = f->extra[in->c + k];

        if (lowering->is_32 &&
            f->insns[target->first + k].type == vir::Type::Ptr) {
            low_push(lowering, argument);
            continue;
        }
        if (!vector_is_wide(lowering, f->insns[argument].type)) {
            value_push(lowering, argument);
            continue;
        }
        for (uint32_t word = 0;
             word < type_wide_bytes(f->insns[argument].type) / 8; word++)
            wide_word_push(lowering, argument, word);
    }
    for (uint32_t k = target->parameter_count; k-- > 0;) {
        uint32_t parameter = target->first + k;

        if (lowering->is_32 && f->insns[parameter].type == vir::Type::Ptr) {
            local_set(lowering, parameter);
            continue;
        }
        if (!vector_is_wide(lowering, f->insns[parameter].type)) {
            value_pop(lowering, parameter);
            continue;
        }
        for (uint32_t word = type_wide_bytes(f->insns[parameter].type) / 8;
             word-- > 0;)
            wide_word_pop(lowering, parameter, word);
    }
}

void stack_pointer_reset(Lowering *lowering)
{
    uint32_t from = lowering->frame_local;

    if (lowering->dynamic_stack_local != UINT32_MAX)
        from = lowering->dynamic_stack_local;
    line_unsigned(lowering, "local.get", from);
    line(lowering, "global.set\t__stack_pointer");
}

/* -fstack-protector*: the guard, a variable of the C library's */
static void canary_guard_push(Lowering *lowering)
{
    const char *type = address_type(lowering);

    library_data_push(lowering, "__stack_chk_guard");
    common::buffer_format_append(lowering->out, "\t%s.load\t0\n", type);
}

void epilogue(Lowering *lowering)
{
    if (!lowering->has_frame)
        return;
    if (lowering->canary_offset != UINT64_MAX) {
        const char *type = address_type(lowering);

        canary_guard_push(lowering);
        line_unsigned(lowering, "local.get", lowering->frame_local);
        common::buffer_format_append(
            lowering->out, "\t%s.load\t%llu\n\t%s.ne\n\tif\n", type,
            static_cast<unsigned long long>(lowering->canary_offset), type);
        library_call(lowering, "__stack_chk_fail", "", 0);
        line(lowering, "unreachable\n\tend_if");
    }
    line_unsigned(lowering, "local.get", lowering->entry_stack_local);
    line(lowering, "global.set\t__stack_pointer");
}

/* a result, as the signature has it */
static void return_value_push(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    char have = type_letter(lowering, f->insns[value].type);

    const bool narrows = have == 'l' && lowering->signature.result == 'i';
    if (narrows)
        low_push(lowering, value);
    else
        value_push(lowering, value);
    if (have == 'i' && lowering->signature.result == 'l')
        line(lowering, "i64.extend_i32_u");
    else if (!narrows && have != lowering->signature.result)
        fail(lowering, "a return of another type than the result's");
}

static void return_lower(Lowering *lowering, const vir::Insn *in)
{
    const vir::Function *f = lowering->function;
    uint32_t count = 0;
    if (in->c)
        count = f->extra[in->c];

    if (lowering->result_by_address) {
        /* each value at its place in the caller's memory */
        uint64_t at = 0;

        for (uint32_t k = 0; k < count; k++) {
            uint32_t value = f->extra[in->c + 1 + k];

            if (vir::type_is_vector(f->insns[value].type)) {
                wide_store_to(lowering, value, 0, at);
                at += type_wide_bytes(f->insns[value].type);
                continue;
            }
            if (type_letter(lowering, f->insns[value].type) != 'l')
                fail(lowering, "a word of a result that is no i64");
            line_unsigned(lowering, "local.get", 0);
            value_push(lowering, value);
            common::buffer_format_append(lowering->out,
                                         "\ti64.store\t%llu:p2align=0\n",
                                         static_cast<unsigned long long>(at));
            at += 8;
        }
    } else if (lowering->signature.result) {
        if (count != 1)
            fail(lowering, "a return of several values");
        return_value_push(lowering, f->extra[in->c + 1]);
    }
    epilogue(lowering);
    line(lowering, "return");
}

/* ---- exceptions ----
 *
 * As clang with -fwasm-exceptions, over libc++abi and libunwind: a C++
 * exception is WebAssembly's tag __cpp_exception with the address of its
 * _Unwind_Exception.  An invoke is its call in a try; the catch has the
 * exception, puts the stack pointer back, and for a landing pad with
 * handlers asks the personality routine which one: it is told the pad's
 * number and the function's table through __wasm_lpad_context
 * {lpad_index, lsda, selector} and answers there (_Unwind_CallPersonality,
 * libunwind's Unwind-wasm.c).  The table is GCC's (codegen/eh-table.cpp)
 * with a call-site record per pad, as for setjmp/longjmp exceptions:
 * the pad's number and its action.  The landing pad's two values are two
 * locals.  resume throws the exception again.  Only __cpp_exception is
 * caught: another tag's exception (a longjmp) runs no cleanup, as on the
 * other targets.
 */
static constexpr const char *cpp_tag = "__cpp_exception";

static bool pad_has_handlers(const vir::Function *f, uint32_t block)
{
    const vir::Block *pad = &f->blocks[block];

    for (uint32_t v = pad->first; v < pad->first + pad->insn_count; v++)
        if (f->insns[v].op == vir::Op::Landingpad)
            return f->extra[f->insns[v].a + 1] != 0;
    return false;
}

static uint32_t pad_number(Lowering *lowering, uint32_t block)
{
    for (uint32_t k = 0; k < lowering->pad_blocks.size(); k++)
        if (lowering->pad_blocks[k] == block)
            return k;
    lowering->pad_blocks.push_back(block);
    lowering->pad_actions.push_back(codegen_eh_vir_action_record(
        lowering->context, &lowering->tables, lowering->function, block));
    return lowering->pad_blocks.size() - 1;
}

static void context_address_push(Lowering *lowering)
{
    library_thread_local_push(lowering, "__wasm_lpad_context");
}

static void invoke_lower(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];
    const uint32_t count = f->extra[in->c];
    const uint32_t normal = f->extra[in->c + 1 + count],
                   unwind = f->extra[in->c + 2 + count];
    const char *type = address_type(lowering);
    const uint32_t word = address_bytes(lowering);
    const std::array<char, 2> personality = {address_letter(lowering), 0};
    common::Buffer *out = lowering->out;

    /* (setjmp and longjmp throw nothing, and have their own lowering) */
    if (int kind = call_jump_kind(lowering, in)) {
        call_lower(lowering, value);
        if (kind == 1)
            jump(lowering, normal);
        return;
    }
    if (!(lowering->features & ::wasm::FeatureExceptionHandling))
        fail(lowering, "exceptions without -fwasm-exceptions");
    tag_declare(lowering, cpp_tag);
    line(lowering, "try");
    lowering->nesting++;
    call_lower(lowering, value);
    common::buffer_format_append(out, "\tcatch\t%s\n", cpp_tag);
    line_unsigned(lowering, "local.set", lowering->exception_local);
    stack_pointer_reset(lowering);
    if (pad_has_handlers(f, unwind)) {
        const uint32_t number = pad_number(lowering, unwind);

        context_address_push(lowering);
        line_unsigned(lowering, "i32.const", number);
        line(lowering, "i32.store\t0");
        context_address_push(lowering);
        label_push(lowering, ".Lvcclsda", lowering->context->top_symbol);
        common::buffer_format_append(out, "\t%s.store\t%u\n", type, word);
        line_unsigned(lowering, "local.get", lowering->exception_local);
        library_call(lowering, "_Unwind_CallPersonality", personality.data(),
                     'i');
        line(lowering, "drop");
        context_address_push(lowering);
        common::buffer_format_append(out, "\ti32.load\t%u\n", 2 * word);
    } else {
        line(lowering, "i32.const\t0");
    }
    line_unsigned(lowering, "local.set", lowering->selector_local);
    jump(lowering, unwind);
    lowering->nesting--;
    line(lowering, "end_try");
    jump(lowering, normal);
}

/* the function's table: .Lvcclsda<symbol> */
static void exception_table_append(Lowering *lowering, common::Buffer *b)
{
    cc::Unit *c = lowering->unit;
    const CodegenEhLsda *l = &lowering->tables;
    const uint32_t id = lowering->context->top_symbol;
    const char *word = ".quad";
    if (lowering->is_32)
        word = ".long";

    if (lowering->pad_blocks.empty())
        return;
    common::vtext_string_append(
        b, "\t.section\t.rodata.gcc_except_table,\"\",@\n\t.p2align\t2\n");
    /* LPStart: none; the types: absolute addresses; the call sites: uleb128 */
    common::buffer_format_append(
        b,
        ".Lvcclsda%u:\n\t.int8\t255\n\t.int8\t0\n"
        "\t.uleb128 .Lvccttb%u-.Lvccttr%u\n.Lvccttr%u:\n\t.int8\t1\n"
        "\t.uleb128 .Lvcccse%u-.Lvcccsb%u\n.Lvcccsb%u:\n",
        id, id, id, id, id, id, id);
    for (uint32_t k = 0; k < lowering->pad_blocks.size(); k++)
        common::buffer_format_append(b, "\t.uleb128 %u\n\t.uleb128 %u\n", k,
                                     lowering->pad_actions[k]);
    common::buffer_format_append(b, ".Lvcccse%u:\n", id);
    for (auto action : common::vspan(l->action_table, l->action_table_size))
        common::buffer_format_append(b, "\t.int8\t%u\n", action);
    common::vtext_string_append(b, "\t.p2align\t2\n");
    /* entry i (1-based) is i words in front of the base: the last first */
    for (uint32_t i = l->ttype_count; i > 0; i--) {
        common::buffer_format_append(b, "\t%s\t", word);
        if (l->ttype_entries[i - 1])
            codegen_symbol_name_append(c, b, l->ttype_entries[i - 1]);
        else
            common::vtext_char_append(b, '0');
        common::vtext_char_append(b, '\n');
    }
    common::buffer_format_append(b, ".Lvccttb%u:\n", id);
    for (auto spec : common::vspan(l->exception_specs, l->exception_specs_size))
        common::buffer_format_append(b, "\t.int8\t%u\n", spec);
    common::buffer_format_append(
        b,
        "\t.p2align\t2\n.Lvcclsde%u:\n"
        "\t.size\t.Lvcclsda%u, .Lvcclsde%u-.Lvcclsda%u\n",
        id, id, id, id);
}

void terminator_lower(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];

    switch (in->op) {
    case vir::Op::Br:
        block_arguments_move(lowering, in);
        jump(lowering, in->a);
        return;
    case vir::Op::Brif:
        branch_lower(lowering, in);
        return;
    case vir::Op::Switch:
        switch_lower(lowering, in);
        return;
    case vir::Op::Ibr:
        /* a label's address is its block's number from 1 (it is no null
           pointer), here and in the data that names it (.Ltmp.lbl.N) */
        lowering->has_indirect_branch = true;
        for (uint32_t k = 0; k < f->extra[in->c]; k++) {
            common::vtext_string_append(lowering->out, "\t.set\t");
            codegen_reference_name_append(
                lowering->unit, lowering->out,
                lowering->context->vir_builder->indirect_targets[k].reference);
            common::buffer_format_append(lowering->out, ", %u\n",
                                         f->extra[in->c + 1 + k] + 1);
        }
        value_push(lowering, in->a);
        line(lowering, "i32.wrap_i64\n\ti32.const\t1\n\ti32.sub");
        line_unsigned(lowering, "local.set", lowering->block_local);
        dispatch_jump(lowering);
        return;
    case vir::Op::Asmgoto:
        /* (a jump to a label has no way to be written: %l is refused) */
        assembly_lower(lowering, value);
        jump(lowering, f->extra[in->c + 1]);
        return;
    case vir::Op::Ret:
        return_lower(lowering, in);
        return;
    case vir::Op::Trap:
        line(lowering, "unreachable");
        return;
    case vir::Op::Invoke:
        invoke_lower(lowering, value);
        return;
    case vir::Op::Resume:
        tag_declare(lowering, cpp_tag);
        address_push(lowering, in->a);
        common::buffer_format_append(lowering->out, "\tthrow\t%s\n", cpp_tag);
        return;
    default:
        snprintf(lowering->context->vir_builder->failure_detail,
                 sizeof lowering->context->vir_builder->failure_detail,
                 "terminator %u", static_cast<unsigned>(in->op));
        fail(lowering, nullptr);
    }
}

static bool is_terminator(vir::Op op)
{
    switch (op) {
    case vir::Op::Br:
    case vir::Op::Brif:
    case vir::Op::Switch:
    case vir::Op::Ibr:
    case vir::Op::Asmgoto:
    case vir::Op::Ret:
    case vir::Op::Trap:
    case vir::Op::Invoke:
    case vir::Op::Resume:
    case vir::Op::Longjmp:
    case vir::Op::Suspend:
        return true;
    default:
        return false;
    }
}

/* ---- the frame ---- */

/* virbuild_slots_place's allocator: down from the frame's top */
static int64_t frame_slot_allocate(CodegenContext *e, uint64_t size,
                                   uint32_t align)
{
    align = std::max<uint32_t>(align, 1);
    e->frame_alignment = std::max(align, e->frame_alignment);
    e->frame_offset = static_cast<int64_t>(common::align_up_power(
        static_cast<uint64_t>(e->frame_offset) + size, uint64_t{align}));
    common::keep_max(e->frame_maximum, e->frame_offset);
    return -e->frame_offset;
}

static void frame_lay_out(Lowering *lowering)
{
    CodegenContext *e = lowering->context;
    vir::Function *f = lowering->function;
    bool dynamic = false;

    e->frame_offset = 0;
    e->frame_maximum = 0;
    e->frame_alignment = 16;
    /* -fstack-protector*: whether the builder's walk asked for a canary; its
       slot first, above every local */
    int64_t canary = 0;
    lowering->canary_offset = UINT64_MAX;
    if (e->unit->options->sprot && e->walk_state->canary &&
        (e->unit->options->sprot == 3 || e->walk_state->stack_pointer_needed))
        canary = frame_slot_allocate(e, 16, 16);
    lowering->slot_offsets.resize(f->slot_count);
    lowering->slot_references.clear();
    lowering->slot_references.resize(f->slot_count, UINT32_MAX);
    for (uint32_t k = 0; k < f->slot_count; k++)
        if (f->slot[k].flags & vir::VirSlotFlagParam)
            fail(lowering, "an incoming memory argument's slot");
    codegen::virbuild_slots_place(e, f, lowering->slot_offsets.data(),
                                  frame_slot_allocate);
    lowering->outgoing_bytes = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        const vir::Insn *in = &f->insns[v];

        if (in->op == vir::Op::Call || in->op == vir::Op::Invoke)
            common::keep_max(lowering->outgoing_bytes,
                             call_outgoing_bytes(lowering, in));
        if (in->op == vir::Op::Alloca || in->op == vir::Op::Stackrestore ||
            in->op == vir::Op::Frameaddr)
            dynamic = true;
    }
    /* the wide values, above the outgoing area */
    uint64_t wide = common::align_up_power(lowering->outgoing_bytes, 16);
    lowering->wide_offsets.resize(f->insn_count);
    for (uint32_t v = 0; v < f->insn_count; v++) {
        const vir::Insn *in = &f->insns[v];

        lowering->wide_offsets[v] = UINT64_MAX;
        /* (a v128 a call returns in memory comes from there) */
        const bool returned =
            (in->op == vir::Op::Call || in->op == vir::Op::Invoke) &&
            vir::type_is_vector(in->type) &&
            result_is_by_address(&f->extra[in->b]);
        if (!type_is_wide(lowering, in->type) && !returned)
            continue;
        if (in->type == vir::Type::Multi && in->op != vir::Op::Call &&
            in->op != vir::Op::Invoke && in->op != vir::Op::Asm)
            continue;
        lowering->wide_offsets[v] = wide;
        if (in->op == vir::Op::Asm)
            wide += common::align_up_power(
                uint64_t{wide_piece_offset(lowering, in,
                                           std::max(f->extra[in->b], 2u))},
                16);
        else if (in->type == vir::Type::Multi)
            wide += 32;
        else
            wide += type_wide_bytes(in->type);
    }
    if (lowering->setjmp_count) { /* (the activation's identity: a word) */
        lowering->setjmp_identity = wide;
        wide += 8;
    }
    lowering->outgoing_bytes = wide;
    lowering->frame_alignment = e->frame_alignment;
    /* the slots at the top, aligned as the most aligned of them */
    uint64_t slots =
        common::align_up_power(static_cast<uint64_t>(e->frame_maximum),
                               uint64_t{lowering->frame_alignment});
    lowering->frame_bytes =
        common::align_up_power(lowering->outgoing_bytes,
                               uint64_t{lowering->frame_alignment}) +
        slots;
    if (canary)
        lowering->canary_offset =
            lowering->frame_bytes - static_cast<uint64_t>(-canary);
    lowering->has_frame =
        lowering->frame_bytes != 0 || dynamic || lowering->has_invoke;
}

static void prologue(Lowering *lowering)
{
    const char *type = address_type(lowering);
    common::Buffer *out = lowering->out;

    if (!lowering->has_frame)
        return;
    line(lowering, "global.get\t__stack_pointer");
    line_unsigned(lowering, "local.tee", lowering->entry_stack_local);
    if (lowering->frame_bytes) {
        address_constant(lowering, static_cast<int64_t>(lowering->frame_bytes));
        common::buffer_format_append(out, "\t%s.sub\n", type);
    }
    if (lowering->frame_alignment > 16) {
        address_constant(lowering,
                         -static_cast<int64_t>(lowering->frame_alignment));
        common::buffer_format_append(out, "\t%s.and\n", type);
    }
    line_unsigned(lowering, "local.tee", lowering->frame_local);
    if (lowering->dynamic_stack_local != UINT32_MAX)
        line_unsigned(lowering, "local.tee", lowering->dynamic_stack_local);
    line(lowering, "global.set\t__stack_pointer");
    if (lowering->canary_offset != UINT64_MAX) {
        line_unsigned(lowering, "local.get", lowering->frame_local);
        canary_guard_push(lowering);
        common::buffer_format_append(
            out, "\t%s.store\t%llu\n", type,
            static_cast<unsigned long long>(lowering->canary_offset));
    }
}

/* ---- the function ---- */

/* the free locals' list of a value's letter */
static uint32_t letter_index(char letter)
{
    switch (letter) {
    case 'i':
        return 0;
    case 'l':
        return 1;
    case 'f':
        return 2;
    case 'v':
        return 4;
    default:
        return 3;
    }
}

/* the letter of a value's local: an address is one of the machine's */
static char local_letter(const Lowering *lowering, const vir::Insn *in)
{
    if (lowering->short_fit[in - lowering->function->insns])
        return 'i';
    if (in->type == vir::Type::Ptr)
        return address_letter(lowering);
    return type_letter(lowering, in->type);
}

/* What is known of the values while they get their locals. */
struct LocalAssignment {
    Lowering *lowering = nullptr;
    /* per value: the instruction whose code reads it last in its block
       (itself when nothing reads it) */
    common::vector<uint32_t> last;
    std::array<common::vector<uint32_t>, 5> unused{};
    static constexpr uint32_t escapes = UINT32_MAX, released = UINT32_MAX - 1;

    void release(uint32_t v)
    {
        if (lowering->locals[v] == UINT32_MAX || last[v] >= released)
            return;
        last[v] = released;
        unused[letter_index(
                   local_letter(lowering, &lowering->function->insns[v]))]
            .push_back(lowering->locals[v]);
    }

    /* the locals the code of instruction v is the last to read */
    void release_operands(uint32_t v, uint32_t root)
    {
        vir::OperandIterator it{};
        vir::Function *f = lowering->function;

        it = vir::operand_iterator(f, &f->insns[v], false);
        while (const uint32_t *operand = vir::operand_iterator_next(&it)) {
            if (*operand >= f->insn_count)
                continue;
            if (lowering->place[*operand] != *operand)
                release_operands(*operand, root);
            else if (last[*operand] == root)
                release(*operand);
        }
    }
};

/* A local per value that has one (expression.cpp).  A value read only in
   its own block gives its local back after the instruction that reads it
   last, and a later value of that type takes it: a function of 100000
   statements has a few locals, not more than an engine allows (50000).  A
   block's parameters, which other blocks write, and a value another block
   reads keep theirs. */
static void locals_assign(Lowering *lowering)
{
    vir::Function *f = lowering->function;
    LocalAssignment state{.lowering = lowering};
    common::vector<uint32_t> home;
    constexpr uint32_t escapes = LocalAssignment::escapes;

    lowering->locals.assign(f->insn_count, UINT32_MAX);
    home.assign(f->insn_count, UINT32_MAX);
    state.last.resize(f->insn_count);
    for (uint32_t v = 0; v < f->insn_count; v++)
        state.last[v] = v;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *block = &f->blocks[b];

        for (uint32_t k = 0; k < block->insn_count; k++)
            home[block->first + k] = b;
        for (uint32_t k = 0; k < block->parameter_count; k++)
            state.last[block->first + k] = escapes;
        /* (setjmp returns again: a value read last after it is read once
           more) */
        for (uint32_t k = 0; lowering->setjmp_count && k < block->insn_count;
             k++)
            state.last[block->first + k] = escapes;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *block = &f->blocks[b];

        for (uint32_t v = block->first; v < block->first + block->insn_count;
             v++) {
            vir::OperandIterator it{};

            it = vir::operand_iterator(f, &f->insns[v], false);
            while (const uint32_t *operand = vir::operand_iterator_next(&it)) {
                if (*operand >= f->insn_count ||
                    state.last[*operand] == escapes)
                    continue;
                if (home[*operand] == b)
                    common::keep_max(state.last[*operand], lowering->place[v]);
                else
                    state.last[*operand] = escapes;
            }
        }
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *block = &f->blocks[b];

        for (uint32_t v = block->first; v < block->first + block->insn_count;
             v++) {
            vir::Insn *in = &f->insns[v];
            char letter = local_letter(lowering, in);

            if (lowering->place[v] != v)
                continue;
            if (v >= f->constant_count && letter &&
                type_letter(lowering, in->type) &&
                !is_parameter(lowering, in) &&
                (!is_terminator(in->op) || in->op == vir::Op::Invoke)) {
                common::vector<uint32_t> &list =
                    state.unused[letter_index(letter)];

                if (state.last[v] != escapes && !list.empty()) {
                    lowering->locals[v] = list.back();
                    list.pop_back();
                } else {
                    lowering->locals[v] = local_new(lowering, letter);
                }
            }
            /* (after it: an instruction may write its result before it has
               read every operand) */
            state.release_operands(v, v);
            if (state.last[v] == v)
                state.release(v);
        }
    }
    home.release();
    state.last.release();
    for (common::vector<uint32_t> &list : state.unused)
        list.release();
}

static void parameters_assign(Lowering *lowering)
{
    const vir::Function *f = lowering->function;
    const uint32_t *words = &f->extra[f->signature];
    const uint32_t count = vir::signature_group_count(words[0]);
    const bool variadic = vir::signature_is_variadic(words[0]);
    lowering->result_by_address = result_is_by_address(words);
    uint32_t next = 0;
    if (vir::group_kind(words[1]) == vir::VirGroupSret ||
        lowering->result_by_address)
        next = 1;

    signature_of_vir(lowering, words, &lowering->signature);
    lowering->parameter_count = lowering->signature.parameters.size();
    lowering->group_parameters.resize(count);
    for (uint32_t g = 0; g < count; g++) {
        const uint32_t *group = words + 3 + 2 * g;

        lowering->group_parameters[g] = next;
        if (vir::group_kind(group[0]) == vir::VirGroupMem) {
            next++;
            continue;
        }
        for (uint32_t piece = 0; piece < vir::group_piece_count(group[0]);
             piece++) {
            next++;
            if (group_piece_letter(lowering, group, piece) == 'W')
                next++;
        }
    }
    lowering->variadic_parameter = UINT32_MAX;
    if (variadic)
        lowering->variadic_parameter = lowering->parameter_count - 1;
}

/* whether the function's calls right before a return may be jumps */
static void tail_calls_allow(Lowering *lowering, uint32_t s)
{
    CodegenContext *e = lowering->context;
    const vir::Function *f = lowering->function;

    lowering->may_tail_call = false;
    if (!(lowering->features & ::wasm::FeatureTailCall) ||
        !em_tail_caller_ok(e, s) || lowering->setjmp_count)
        return;
    common::vector<uint8_t> frame_address;
    frame_address.resize(f->insn_count + 1);
    for (uint8_t &one : frame_address)
        one = 0;
    lowering->may_tail_call =
        !virbuild_tail_call_reason(e, f, frame_address.data());
}

/* -g: where the locals are in the frame, whose base is a WebAssembly local
   (a one-byte LEB128 in the frame base's expression) */
static void debug_frame_store(Lowering *lowering, uint32_t s)
{
    CodegenContext *e = lowering->context;
    uint8_t base = CODEGEN_DEBUG_NO_FRAME_BASE;

    virbuild_debug_locals_place(e, lowering->slot_offsets.data());
    /* (all in the function's scope: no address of a block's is printed) */
    for (CodegenDebugLocal &local : e->debug_locals)
        local.scope = 0;
    const uint32_t frame = lowering->local_numbers[lowering->frame_local];
    if (lowering->frame_bytes && frame < 128)
        base = static_cast<uint8_t>(frame);
    codegen_debug_frame_store(e, s, base,
                              static_cast<int64_t>(lowering->frame_bytes), 0);
}

/* -g: the code from here on is of `location`, one the front end gave.  The
   row is kept with its place in the body, and body_append prints it: a line
   between two instructions would keep them from being combined */
static void debug_row_add(Lowering *lowering, uint32_t location)
{
    CodegenContext *e = lowering->context;

    if (location == lowering->debug_location)
        return;
    lowering->debug_location = location;
    const uint32_t inline_call = debug_location_decode(e, &location);
    const uint32_t row = e->debug_rows.size();
    CodegenDebugRow next = {.record_index =
                                static_cast<uint32_t>(lowering->out->n),
                            .file = 0,
                            .line = 0,
                            .column = 0,
                            .inline_call = inline_call,
                            .mark = 0};
    if (!codegen_debug_location_get(e, location, &next.file, &next.line,
                                    &next.column))
        return;
    if (row) {
        const CodegenDebugRow &last = e->debug_rows[row - 1];
        if (next.file == last.file && next.line == last.line &&
            next.column == last.column && inline_call == last.inline_call)
            return;
    }
    e->debug_rows.push_back(next);
}

uint32_t debug_row_enter(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const uint32_t outer = lowering->debug_location;

    if (!lowering->unit->o->debug)
        return outer;
    const auto runs = common::vspan(f->locations, f->location_count);
    const auto *next =
        std::ranges::upper_bound(runs, value, {}, &vir::Location::first);
    if (next != runs.begin())
        debug_row_add(lowering, (next - 1)->source_location);
    return outer;
}

void debug_row_leave(Lowering *lowering, uint32_t outer)
{
    if (outer != UINT32_MAX)
        debug_row_add(lowering, outer);
}

/* the code of one block */
void block_lower(Lowering *lowering, uint32_t b)
{
    vir::Function *f = lowering->function;
    const vir::Block *block = &f->blocks[b];
    const uint32_t end = block->first + block->insn_count;

    lowering->block = b;
    lowering->nesting = 0;
    for (uint32_t v = block->first; lowering->setjmp_count && v < end; v++)
        if (call_jump_kind(lowering, &f->insns[v]) == 1) {
            setjmp_region_open(lowering);
            break;
        }
    for (uint32_t v = block->first; v < end; v++) {
        debug_row_enter(lowering, v);
        if (is_terminator(f->insns[v].op))
            terminator_lower(lowering, v);
        else
            instruction_lower(lowering, v);
    }
}

static void body_lower(Lowering *lowering)
{
    const vir::Function *f = lowering->function;

    lowering->debug_location = UINT32_MAX;
    lowering->context->debug_rows.clear();
    prologue(lowering);
    for (uint32_t v = 0; v < f->constant_count; v++)
        if (vector_is_wide(lowering, f->insns[v].type) &&
            !wide_instruction_lower(lowering, v))
            fail(lowering, "a constant vector");
    if (lowering->setjmp_count)
        line(lowering, "loop\n\ttry");
    control_flow_lower(lowering);
    if (lowering->setjmp_count) {
        setjmp_catch_lower(lowering);
        line(lowering, "end_try\n\tend_loop");
    }
    /* (every block ends in a branch, a return or a trap: the last return is
       the end) */
    if (!code_drop(lowering, "\treturn\n")) {
        (void)code_drop(lowering, "\tunreachable\n");
        line(lowering, "unreachable");
    }
    line(lowering, "end_function");
}

} // namespace wasm

/* as LLVM: `int main(void)`, named __main_void (symbol-name.cpp), has beside
   it a main(argc, argv) that calls it: emcc exports and runs that one */
static void main_wrapper_append(cc::Unit *c, common::Buffer *b, uint32_t s)
{
    const SymbolInfo symbol = SymbolInfo::of(c, s);
    if (symbol.name_length != 4 || memcmp(symbol.name, "main", 4) != 0)
        return;
    constexpr std::string_view bare = "__main_void";
    const size_t start = b->n;
    codegen_symbol_name_append(c, b, s);
    const bool is_bare = std::string_view(b->p + start, b->n - start) == bare;
    b->n = start;
    if (!is_bare)
        return;
    const char *address = "i64";
    if (c->o->target == pp::PpWasm32)
        address = "i32";
    common::buffer_format_append(
        b,
        "\t.section\t.text.main,\"\",@\n\t.hidden\tmain\n\t.globl\tmain\n"
        "\t.type\tmain,@function\nmain:\n"
        "\t.functype\tmain (i32, %s) -> (i32)\n"
        "\tcall\t__main_void\n\tend_function\n",
        address);
}

bool wasm_vir_function_lower(CodegenContext *e, uint32_t s, const char **why)
{
    VirbuildContext *builder = e->vir_builder;
    cc::Unit *c = e->compile_context;
    static thread_local common::Buffer body;
    /* (kept: a failure's jump runs no destructor) */
    static thread_local wasm::Lowering lowering;

    lowering.context = e;
    lowering.unit = c;
    lowering.function = &builder->f;
    lowering.out = &body;
    lowering.local_types.clear();
    lowering.local_lines.clear();
    lowering.has_assembly = false;
    lowering.declared.clear();
    lowering.declarations.clear();
    lowering.library_declared.clear();

    *why = nullptr;
    if (!body.p)
        port::vtext_init(&body, static_cast<size_t>(1) << 32);
    body.n = 0;
    lowering.has_indirect_branch = false;
    lowering.is_32 = c->o->target == pp::PpWasm32;
    lowering.features = c->o->wasm_features;
    lowering.has_simd = (lowering.features & ::wasm::FeatureSimd128) != 0;
    lowering.pad_blocks.clear();
    lowering.pad_actions.clear();
    lowering.has_invoke = false;
    bool has_alloca = false;
    memset(&lowering.tables, 0, sizeof lowering.tables);
    e->top_symbol = s;
    wasm::parameters_assign(&lowering);
    lowering.frame_local =
        wasm::local_new(&lowering, wasm::address_letter(&lowering));
    lowering.entry_stack_local =
        wasm::local_new(&lowering, wasm::address_letter(&lowering));
    lowering.block_local = wasm::local_new(&lowering, 'i');
    lowering.scratch_local = wasm::local_new(&lowering, 'l');
    lowering.setjmp_blocks.clear();
    lowering.setjmp_count = 0;
    for (uint32_t v = lowering.function->constant_count;
         v < lowering.function->insn_count; v++) {
        if (wasm::call_jump_kind(&lowering, &lowering.function->insns[v]) == 1)
            lowering.setjmp_count++;
        if (lowering.function->insns[v].op == vir::Op::Invoke)
            lowering.has_invoke = true;
        if (lowering.function->insns[v].op == vir::Op::Alloca)
            has_alloca = true;
    }
    lowering.dynamic_stack_local = UINT32_MAX;
    if (has_alloca)
        lowering.dynamic_stack_local =
            wasm::local_new(&lowering, wasm::address_letter(&lowering));
    wasm::tail_calls_allow(&lowering, s);
    if (lowering.has_invoke) {
        lowering.exception_local =
            wasm::local_new(&lowering, wasm::address_letter(&lowering));
        lowering.selector_local = wasm::local_new(&lowering, 'i');
    }
    if (lowering.setjmp_count) {
        lowering.resume_local = wasm::local_new(&lowering, 'i');
        lowering.setjmp_value_local = wasm::local_new(&lowering, 'i');
    }
    if (!lowering.setjmp_count && !lowering.has_invoke && !has_alloca)
        wasm::returns_spread(lowering.function);
    wasm::expressions_find(&lowering);
    wasm::short_values_find(&lowering);
    wasm::locals_assign(&lowering);
    wasm::frame_lay_out(&lowering);
    wasm::control_flow_analyse(&lowering);
    wasm::body_lower(&lowering);
    /* (a label whose address is taken and that no goto * reaches: any) */
    uint32_t unreached = 0;
    if (!lowering.has_indirect_branch)
        for (const auto &target : builder->indirect_targets) {
            common::vtext_string_append(&body, "\t.set\t");
            codegen_reference_name_append(c, &body, target.reference);
            common::buffer_format_append(&body, ", %u\n", ++unreached);
        }

    wasm::locals_number(&lowering);
    /* the chunk: the header, the functions named, the locals, the body */
    common::Buffer *b = &e->out;
    size_t start = b->n;
    if (!lowering.declarations.empty())
        common::vtext_append(b, lowering.declarations.data(),
                             lowering.declarations.size());
    codegen_symbol_header_append(e, b, s, true, "\t.text\n", 1);
    common::vtext_string_append(b, "\t.functype\t");
    codegen_symbol_name_append(c, b, s);
    common::vtext_char_append(b, ' ');
    wasm::signature_append(b, lowering.signature);
    common::vtext_char_append(b, '\n');
    wasm::outside_names_append(c, b, reference_make(CodegenReferenceSymbol, s));
    if (!lowering.local_types.empty()) {
        common::vtext_string_append(b, "\t.local\t");
        for (uint32_t i = 0; i < lowering.local_types.size(); i++) {
            if (i)
                common::vtext_string_append(b, ", ");
            common::vtext_string_append(
                b, wasm::letter_name(lowering.local_types[i]));
        }
        common::vtext_char_append(b, '\n');
    }
    if (c->o->debug) {
        wasm::debug_frame_store(&lowering, s);
        common::buffer_format_append(b, ".Lfb%u:\n", s);
    }
    wasm::body_append(&lowering, b);
    if (c->o->debug)
        common::buffer_format_append(b, ".Lfe%u:\n", s);
    codegen_debug_scopes_store(e, s);
    wasm::exception_table_append(&lowering, b);
    const Attrs *attributes = codegen_symbol_attributes(c, s);
    if (attributes->constructor)
        codegen_constructor_entry_append(c, b, s, false);
    if (attributes->destructor)
        codegen_constructor_entry_append(c, b, s, true);
    main_wrapper_append(c, b, s);
    e->unit->function_total++;
    function_data_emit(e);
    codegen_chunk_add(e, static_cast<uint64_t>(s) << 1, start);
    return true;
}

} // namespace codegen

} // extern "C++"
