/*
 * WebAssembly lowering: a function.  VIR, canonical, to the assembler's text
 * (LLVM's syntax, arch/wasm/as): the symbol's header, .functype, the locals
 * and the body.
 *
 * Control flow.  The blocks are in VIR's order, each after its dominator,
 * and nest as a ladder: block i's code follows the end of the i-th of N
 * nested `block`s, so a forward branch from block i to block j is `br` to
 * depth j - i - 1 and falling into the next block is no instruction at all.
 * A backward branch (and an indirect one) stores the target's number in a
 * local and branches to a `loop` around the ladder, whose `br_table` goes
 * to that block.  A function without backward branches has neither loop nor
 * table.  (Loops as `loop`s of their own: doc/PLAN-wasm.md W6.)
 *
 * The frame.  When the function has slots, outgoing arguments in memory or
 * calls alloca, it takes its frame below __stack_pointer at entry and puts
 * the pointer back at each return.
 */
#include "lowering-internal.h"
#include "../../../codegen/walk/walk.h"
#include "common/bytes.h"
#include "port/buffer-regions.h"
#include "port/jump.h"

namespace codegen
{
namespace wasm
{

VPRIV VNORETURN VCOLD void fail(Lowering *lowering, const char *what)
{
    CodegenContext *e = lowering->context;

    if (what)
        snprintf(e->vir_builder->failure_detail,
                 sizeof e->vir_builder->failure_detail, "%s", what);
    e->vir_failure_reason = VIRBUILD_FAILURE(wasm_lowering);
    VLONGJMP(e->bail_jump, 3);
}

/* ---- control flow ---- */

/* a branch to block `target` from the block being lowered */
static void jump(Lowering *lowering, uint32_t target)
{
    const uint32_t count = lowering->function->block_count;

    if (target > lowering->block) {
        uint32_t depth = target - lowering->block - 1 + lowering->nesting;

        /* (the next block: its code is what follows) */
        if (target == lowering->block + 1 && !lowering->nesting)
            return;
        line_unsigned(lowering, "br", depth);
        return;
    }
    line_unsigned(lowering, "i32.const", target);
    line_unsigned(lowering, "local.set", lowering->block_local);
    line_unsigned(lowering, "br",
                  count - 1 - lowering->block + lowering->nesting);
}

/* the i32 on the stack nonzero: to `target`; else on */
static void jump_if(Lowering *lowering, uint32_t target)
{
    if (target > lowering->block) {
        line_unsigned(lowering, "br_if",
                      target - lowering->block - 1 + lowering->nesting);
        return;
    }
    line(lowering, "if");
    lowering->nesting++;
    jump(lowering, target);
    lowering->nesting--;
    line(lowering, "end_if");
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

        if (!vir::type_is_vector(f->insns[argument].type)) {
            value_push(lowering, argument);
            continue;
        }
        for (uint32_t word = 0;
             word < type_wide_bytes(f->insns[argument].type) / 8; word++)
            wide_word_push(lowering, argument, word);
    }
    for (uint32_t k = target->parameter_count; k-- > 0;) {
        uint32_t parameter = target->first + k;

        if (!vir::type_is_vector(f->insns[parameter].type)) {
            value_pop(lowering, parameter);
            continue;
        }
        for (uint32_t word = type_wide_bytes(f->insns[parameter].type) / 8;
             word-- > 0;)
            wide_word_pop(lowering, parameter, word);
    }
}

/* the constant a switch on a value of `type` compares with */
static long long switch_constant(vir::Type type, uint64_t value)
{
    if (type == vir::Type::I64)
        return static_cast<long long>(value);
    return static_cast<int32_t>(value);
}

static void switch_lower(Lowering *lowering, const vir::Insn *in)
{
    const vir::Function *f = lowering->function;
    const uint32_t count = vir::switch_count(f, in);
    const vir::Type kind = f->insns[in->a].type;
    const char *type = "i32";
    if (kind == vir::Type::I64)
        type = "i64";
    common::Buffer *out = lowering->out;

    for (uint32_t k = 0; k < count; k++) {
        vir::SwitchCase one = vir::switch_case_get(f, in, k);

        value_push(lowering, in->a);
        if (one.lo == one.hi) {
            common::buffer_format_append(out, "\t%s.const\t%lld\n\t%s.eq\n",
                                         type, switch_constant(kind, one.lo),
                                         type);
        } else {
            uint64_t span = one.hi - one.lo;
            common::buffer_format_append(
                out,
                "\t%s.const\t%lld\n\t%s.sub\n\t%s.const\t%lld\n\t%s.le_u\n",
                type, switch_constant(kind, one.lo), type, type,
                switch_constant(kind, span), type);
        }
        jump_if(lowering, one.block);
    }
    jump(lowering, in->b);
}

VPRIV void stack_pointer_reset(Lowering *lowering)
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

    common::buffer_format_append(
        lowering->out, "\t%s.const\t0\n\t%s.load\t__stack_chk_guard\n", type,
        type);
}

VPRIV void epilogue(Lowering *lowering)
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
        uint32_t value = f->extra[in->c + 1];
        char have = type_letter(lowering, f->insns[value].type);

        value_push(lowering, value);
        if (have == 'l' && lowering->signature.result == 'i')
            line(lowering, "i32.wrap_i64");
        else if (have == 'i' && lowering->signature.result == 'l')
            line(lowering, "i64.extend_i32_u");
        else if (have != lowering->signature.result)
            fail(lowering, "a return of another type than the result's");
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
    common::buffer_format_append(lowering->out,
                                 "\t%s.const\t__wasm_lpad_context\n",
                                 address_type(lowering));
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
        common::buffer_format_append(
            out, "\t%s.const\t.Lvcclsda%u\n\t%s.store\t%u\n", type,
            lowering->context->top_symbol, type, word);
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

VPRIV void terminator_lower(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];

    switch (in->op) {
    case vir::Op::Br:
        block_arguments_move(lowering, in);
        jump(lowering, in->a);
        return;
    case vir::Op::Brif:
        condition_push(lowering, in->a);
        jump_if(lowering, in->b);
        jump(lowering, in->c);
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
        line_unsigned(lowering, "br",
                      f->block_count - 1 - lowering->block + lowering->nesting);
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

/* whether any branch goes to a block that is not after its own */
static bool has_backward_branch(const vir::Function *f)
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *block = &f->blocks[b];
        const vir::Insn *in = &f->insns[block->first + block->insn_count - 1];

        switch (in->op) {
        case vir::Op::Br:
            if (in->a <= b)
                return true;
            break;
        case vir::Op::Brif:
            if (in->b <= b || in->c <= b)
                return true;
            break;
        case vir::Op::Switch:
            if (in->b <= b)
                return true;
            for (uint32_t k = 0; k < vir::switch_count(f, in); k++)
                if (vir::switch_case_get(f, in, k).block <= b)
                    return true;
            break;
        case vir::Op::Ibr:
            return true;
        case vir::Op::Invoke: {
            const uint32_t count = f->extra[in->c];

            if (f->extra[in->c + 1 + count] <= b ||
                f->extra[in->c + 2 + count] <= b)
                return true;
            break;
        }
        default:
            break;
        }
    }
    return false;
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
        if (!type_is_wide(in->type))
            continue;
        if (in->type == vir::Type::Multi && in->op != vir::Op::Call &&
            in->op != vir::Op::Invoke && in->op != vir::Op::Asm)
            continue;
        lowering->wide_offsets[v] = wide;
        if (in->op == vir::Op::Asm)
            wide += common::align_up_power(
                uint64_t{std::max(f->extra[in->b], 2u)} * 8, 16);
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
    default:
        return 3;
    }
}

/* A local per value.  A value read only in its own block gives its local
   back after the instruction that reads it last, and a later value of that
   type takes it: a function of 100000 statements has a few locals, not more
   than an engine allows (50000).  A block's parameters, which other blocks
   write, and a value another block reads keep theirs. */
static void locals_assign(Lowering *lowering)
{
    vir::Function *f = lowering->function;
    constexpr uint32_t escapes = UINT32_MAX, released = UINT32_MAX - 1;
    /* per value: the instruction that reads it last in its block (itself
       when nothing reads it) */
    common::vector<uint32_t> last, home;
    std::array<common::vector<uint32_t>, 4> unused;
    auto release = [&](uint32_t v) {
        if (lowering->locals[v] == UINT32_MAX || last[v] >= released)
            return;
        last[v] = released;
        unused[letter_index(type_letter(lowering, f->insns[v].type))].push_back(
            lowering->locals[v]);
    };

    lowering->locals.resize(f->insn_count);
    last.resize(f->insn_count);
    home.resize(f->insn_count);
    for (uint32_t v = 0; v < f->insn_count; v++) {
        lowering->locals[v] = UINT32_MAX;
        last[v] = v;
        home[v] = UINT32_MAX;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *block = &f->blocks[b];

        for (uint32_t k = 0; k < block->insn_count; k++)
            home[block->first + k] = b;
        for (uint32_t k = 0; k < block->parameter_count; k++)
            last[block->first + k] = escapes;
        /* (setjmp returns again: a value read last after it is read once
           more) */
        for (uint32_t k = 0; lowering->setjmp_count && k < block->insn_count;
             k++)
            last[block->first + k] = escapes;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *block = &f->blocks[b];

        for (uint32_t v = block->first; v < block->first + block->insn_count;
             v++) {
            vir::OperandIterator it{};

            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            while (const uint32_t *operand = vir::operand_iterator_next(&it)) {
                if (*operand >= f->insn_count || last[*operand] == escapes)
                    continue;
                last[*operand] = escapes;
                if (home[*operand] == b)
                    last[*operand] = v;
            }
        }
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *block = &f->blocks[b];

        for (uint32_t v = block->first; v < block->first + block->insn_count;
             v++) {
            vir::Insn *in = &f->insns[v];
            char letter = type_letter(lowering, in->type);

            if (v >= f->constant_count && letter &&
                (!is_terminator(in->op) || in->op == vir::Op::Invoke)) {
                common::vector<uint32_t> &list = unused[letter_index(letter)];

                if (last[v] != escapes && !list.empty()) {
                    lowering->locals[v] = list.back();
                    list.pop_back();
                } else {
                    lowering->locals[v] = local_new(lowering, letter);
                }
            }
            /* (after it: an instruction may write its result before it has
               read every operand) */
            vir::OperandIterator it{};

            vir::operand_iterator_init(&it, f, in, false);
            while (const uint32_t *operand = vir::operand_iterator_next(&it))
                if (*operand < f->insn_count && last[*operand] == v)
                    release(*operand);
            if (last[v] == v)
                release(v);
        }
    }
}

static void parameters_assign(Lowering *lowering)
{
    const vir::Function *f = lowering->function;
    const uint32_t *words = &f->extra[f->signature];
    const uint32_t count = VIR_SIGNATURE_GROUP_COUNT(words[0]);
    const bool variadic = VIR_SIGNATURE_IS_VARIADIC(words[0]);
    lowering->result_by_address = result_is_by_address(words);
    uint32_t next = 0;
    if (VIR_GROUP_KIND(words[1]) == vir::VirGroupSret ||
        lowering->result_by_address)
        next = 1;

    signature_of_vir(lowering, words, &lowering->signature);
    lowering->parameter_count = lowering->signature.parameters.size();
    lowering->group_parameters.resize(count);
    for (uint32_t g = 0; g < count; g++) {
        const uint32_t *group = words + 3 + 2 * g;

        lowering->group_parameters[g] = next;
        if (VIR_GROUP_KIND(group[0]) == vir::VirGroupMem) {
            next++;
            continue;
        }
        for (uint32_t piece = 0; piece < VIR_GROUP_PIECE_COUNT(group[0]);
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

/* a source position, the last a line-table row was written for */
struct DebugPosition {
    uint32_t location = UINT32_MAX;
    uint32_t file = 0, row = 0, column = 0;
};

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
    if (lowering->frame_bytes && lowering->frame_local < 128)
        base = static_cast<uint8_t>(lowering->frame_local);
    codegen_debug_frame_store(e, s, base,
                              static_cast<int64_t>(lowering->frame_bytes), 0);
}

/* -g: the line-table row of instruction `value`, if a run of one source
   location (*run) starts there or, at a block's start, is under way */
static void debug_row_lower(Lowering *lowering, uint32_t value, uint32_t *run,
                            DebugPosition *last)
{
    const vir::Function *f = lowering->function;
    CodegenContext *e = lowering->context;

    if (!lowering->unit->o->debug)
        return;
    while (*run < f->location_count && f->locations[*run].first <= value)
        ++*run;
    if (!*run)
        return;
    uint32_t location = f->locations[*run - 1].source_location;
    if (location == last->location)
        return;
    last->location = location;
    debug_location_decode(e, &location);
    uint32_t file = 0, row = 0, column = 0;
    if (!codegen_debug_location_get(e, location, &file, &row, &column) ||
        (file == last->file && row == last->row && column == last->column))
        return;
    const char *end = "";
    if (!last->row)
        end = " prologue_end";
    last->file = file;
    last->row = row;
    last->column = column;
    common::buffer_format_append(lowering->out, "\t.loc\t%u %u %u%s\n", file,
                                 row, column, end);
}

static void body_lower(Lowering *lowering)
{
    const vir::Function *f = lowering->function;
    const uint32_t count = f->block_count;
    uint32_t run = 0;
    DebugPosition last;

    prologue(lowering);
    for (uint32_t v = 0; v < f->constant_count; v++)
        if (vir::type_is_vector(f->insns[v].type) &&
            !wide_instruction_lower(lowering, v))
            fail(lowering, "a constant vector");
    if (lowering->setjmp_count)
        line(lowering, "loop\n\ttry");
    if (lowering->has_dispatch)
        line(lowering, "loop");
    for (uint32_t b = 1; b < count; b++)
        line(lowering, "block");
    if (lowering->has_dispatch) {
        line(lowering, "block");
        common::Buffer *out = lowering->out;

        line_unsigned(lowering, "local.get", lowering->block_local);
        common::vtext_string_append(out, "\tbr_table\t{");
        for (uint32_t b = 0; b < count; b++) {
            common::vtext_unsigned_append(out, b);
            common::vtext_string_append(out, ", ");
        }
        /* (a number that is no block's: the last, which nothing computes) */
        common::vtext_unsigned_append(out, count - 1);
        common::vtext_string_append(out, "}\n");
    }
    for (uint32_t b = 0; b < count; b++) {
        const vir::Block *block = &f->blocks[b];

        if (b || lowering->has_dispatch)
            line(lowering, "end_block");
        lowering->block = b;
        lowering->nesting = 0;
        if (lowering->setjmp_count)
            for (uint32_t v = block->first;
                 v < block->first + block->insn_count; v++)
                if (call_jump_kind(lowering, &f->insns[v]) == 1) {
                    setjmp_region_open(lowering);
                    break;
                }
        for (uint32_t v = block->first; v < block->first + block->insn_count;
             v++) {
            debug_row_lower(lowering, v, &run, &last);
            if (is_terminator(f->insns[v].op))
                terminator_lower(lowering, v);
            else
                instruction_lower(lowering, v);
        }
    }
    if (lowering->has_dispatch)
        line(lowering, "end_loop");
    if (lowering->setjmp_count) {
        setjmp_catch_lower(lowering);
        line(lowering, "end_try\n\tend_loop");
    }
    /* (every block ends in a branch, a return or a trap) */
    line(lowering, "unreachable");
    line(lowering, "end_function");
}

} // namespace wasm

VPRIV bool wasm_vir_function_lower(CodegenContext *e, uint32_t s,
                                   const char **why)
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
    wasm::locals_assign(&lowering);
    wasm::frame_lay_out(&lowering);
    lowering.has_dispatch = lowering.setjmp_count != 0 ||
                            wasm::has_backward_branch(lowering.function);
    wasm::body_lower(&lowering);
    /* (a label whose address is taken and that no goto * reaches: any) */
    uint32_t unreached = 0;
    if (!lowering.has_indirect_branch)
        for (const auto &target : builder->indirect_targets) {
            common::vtext_string_append(&body, "\t.set\t");
            codegen_reference_name_append(c, &body, target.reference);
            common::buffer_format_append(&body, ", %u\n", ++unreached);
        }

    /* the chunk: the header, the functions named, the locals, the body */
    common::Buffer *b = &e->out;
    size_t start = b->n;
    common::vtext_append(b, lowering.declarations.data(),
                         lowering.declarations.size());
    codegen_symbol_header_append(e, b, s, true, "\t.text\n", 1);
    common::vtext_string_append(b, "\t.functype\t");
    codegen_symbol_name_append(c, b, s);
    common::vtext_char_append(b, ' ');
    wasm::signature_append(b, lowering.signature);
    common::vtext_char_append(b, '\n');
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
    common::vtext_append(b, body.p, body.n);
    if (c->o->debug)
        common::buffer_format_append(b, ".Lfe%u:\n", s);
    wasm::exception_table_append(&lowering, b);
    const Attrs *attributes = codegen_symbol_attributes(c, s);
    if (attributes->constructor)
        codegen_constructor_entry_append(c, b, s, false);
    if (attributes->destructor)
        codegen_constructor_entry_append(c, b, s, true);
    e->unit->function_total++;
    em_switch_values_emit(e);
    codegen_chunk_add(e, static_cast<uint64_t>(s) << 1, start);
    return true;
}

} // namespace codegen
