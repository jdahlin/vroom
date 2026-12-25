/*
 * coroutine-frame.cpp: the function a coroutine is resumed by, its state in
 * the coroutine's frame (codegen/gen.h, FunctionBuilder::frame_in).
 *
 * The front end builds it as any function: a slot for each variable and
 * temporary, and values used wherever they are needed.  Its entry goes to
 * the point it is resumed at, so a value made before a suspension does not
 * dominate its uses after it.  Here the slots become places in the frame,
 * and each value with a use that its definition does not dominate is
 * stored in the frame where it is made and loaded in front of those uses.
 * What the entry block makes dominates everything, and is made again by
 * every resumption: the frame's addresses.
 */
#include <algorithm>
#include <bit>

#include "codegen/gen.h"
#include "common/bytes.h"
#include "common/fail.h"
#include "vir/edit.h"

namespace codegen::gen
{

namespace
{

constexpr uint64_t FRAME_ALIGNMENT = 16;

uint32_t value_bytes(vir::Type t)
{
    if (t == vir::Type::I32 || t == vir::Type::F32)
        return 4;
    if (t == vir::Type::I64x4)
        return 32;
    if (t == vir::Type::I64x8)
        return 64;
    if (vir::type_is_vector(t))
        return 16;
    return 8;
}

/* a load's or store's flags for a value kept (its lane's width; the frame is
   aligned to 16 bytes, SPEC-vir.md 7.2, 7.5.1) */
uint16_t kept_flags(vir::Type t)
{
    uint32_t lane = value_bytes(t);
    if (t == vir::Type::I16x8)
        lane = 2;
    else if (vir::type_is_vector(t))
        lane = value_bytes(vir::type_element(t));
    uint64_t align = std::min<uint64_t>(value_bytes(t), FRAME_ALIGNMENT);
    return static_cast<uint16_t>(std::countr_zero(lane) |
                                 std::countr_zero(align) << 4);
}

class FrameConversion
{
  public:
    FrameConversion(vir::Function *function, uint64_t header,
                    const common::vector<uint32_t> &stack_slots)
        : f(function), size(header), on_stack(stack_slots)
    {
    }
    bool run(uint64_t *frame_size);

  private:
    void find_values();
    void place_slots();
    void rebuild();
    void entry_addresses(uint32_t at);
    void restore_operands(uint32_t block, uint32_t q);
    void keep(uint32_t v, uint32_t at);
    void address_slots(uint32_t at);
    /* a place of `bytes` in the frame */
    uint64_t place(uint64_t bytes, uint64_t alignment)
    {
        uint64_t at = valign_up(size, alignment);
        size = at + bytes;
        return at;
    }

    vir::Function *f;
    uint64_t size;
    const common::vector<uint32_t> &on_stack;
    /* by slot: its place, all ones for one that stays on the stack */
    common::Owned<common::vector<uint64_t>> slot_places;
    /* the largest alignment of a slot, when over the frame's */
    uint64_t slot_alignment = FRAME_ALIGNMENT;
    /* by value: the block that makes it, plus 1; its number among the kept,
       plus 1 (0: not kept) */
    common::Owned<common::vector<uint32_t>> made_in, kept;
    /* by kept value: its place, the address made in the entry block, and the
       load in the block rebuilt last that needed one */
    common::Owned<common::vector<uint64_t>> places;
    common::Owned<common::vector<uint32_t>> addresses, loads, loaded_in;
    vir::Editor *editor = nullptr;
    /* the values made at the end of the last rebuilt block's instruction run
       that are not stored yet */
    common::Owned<common::vector<uint32_t>> pending;
    /* each kept result of an invoke, and the block it goes on to normally */
    common::Owned<common::vector<uint32_t>> invokes, invoked_in;
    uint32_t frame = 0;
};

void FrameConversion::find_values()
{
    for (uint32_t v = 0; v < f->insn_count; v++) {
        made_in.push_back(0);
        kept.push_back(0);
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        if (block.immediate_dominator == VIR_BLOCK_NONE)
            continue;
        for (uint32_t q = block.first; q < block.first + block.insn_count; q++)
            made_in[q] = b + 1;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        if (block.immediate_dominator == VIR_BLOCK_NONE)
            continue;
        for (uint32_t q = block.first; q < block.first + block.insn_count;
             q++) {
            vir::Insn &in = f->insns[q];
            if (in.op == vir::Op::Nop || vir::opcode_is_constant(in.op))
                continue;
            vir::OperandIterator it{};
            vir::operand_iterator_init(&it, f, &in, false);
            while (uint32_t *operand = vir::operand_iterator_next(&it)) {
                uint32_t v = *operand;
                if (vir::opcode_is_constant(f->insns[v].op) || kept[v] ||
                    vir::block_dominates(f, made_in[v] - 1, b))
                    continue;
                vir::Type t = f->insns[v].type;
                /* (its parts are taken where it is made) */
                if (t == vir::Type::Multi || t == vir::Type::Void)
                    VBUG("a value of no type kept across a suspension");
                uint64_t bytes = value_bytes(t);
                places.push_back(
                    place(bytes, std::min<uint64_t>(bytes, FRAME_ALIGNMENT)));
                addresses.push_back(0);
                loads.push_back(0);
                loaded_in.push_back(0);
                kept[v] = places.size();
                const vir::Insn &made = f->insns[v];
                if (made.op == vir::Op::Invoke) {
                    const uint32_t *list = &f->extra[made.c];
                    invokes.push_back(v);
                    invoked_in.push_back(list[1 + list[0]]);
                }
            }
        }
    }
}

void FrameConversion::place_slots()
{
    for (uint32_t s = 0; s < f->slot_count; s++)
        slot_places.push_back(0);
    for (uint32_t i = 0; i < on_stack.size(); i++)
        slot_places[on_stack[i]] = UINT64_MAX;
    for (uint32_t s = 0; s < f->slot_count; s++)
        if (!slot_places[s])
            slot_alignment =
                std::max<uint64_t>(slot_alignment, f->slot[s].align);
    /* (the first of them at a multiple of the largest alignment past the
       base made in the entry block) */
    size = valign_up(size, FRAME_ALIGNMENT);
    /* (those with a hint may share bytes as in any frame, SPEC-vir.md 6.8) */
    uint64_t shared = valign_up(size, slot_alignment);
    for (uint32_t s = 0; s < f->slot_count; s++) {
        const vir::Slot &slot = f->slot[s];
        if (slot_places[s] || slot.hint < 0)
            continue;
        slot_places[s] = shared + static_cast<uint64_t>(slot.hint);
        size = std::max(size, slot_places[s] + slot.size);
    }
    for (uint32_t s = 0; s < f->slot_count; s++)
        if (!slot_places[s])
            slot_places[s] =
                place(f->slot[s].size, std::max(f->slot[s].align, 1U));
}

/* each address of a slot, a constant until now, is made in the entry block
   from the frame's */
void FrameConversion::address_slots(uint32_t at)
{
    uint32_t base = at;
    if (slot_alignment > FRAME_ALIGNMENT) {
        uint32_t word = editor->insert(
            {.op = vir::Op::P2i, .type = vir::Type::I64, .a = base}, at);
        uint32_t past =
            editor->insert({.op = vir::Op::Iconst,
                            .type = vir::Type::I64,
                            .b = static_cast<uint32_t>(slot_alignment) - 1},
                           at);
        uint32_t sum = editor->insert(
            {.op = vir::Op::Add, .type = vir::Type::I64, .a = word, .b = past},
            at);
        uint64_t mask = ~(slot_alignment - 1);
        uint32_t masks =
            editor->insert({.op = vir::Op::Iconst,
                            .type = vir::Type::I64,
                            .b = static_cast<uint32_t>(mask),
                            .c = static_cast<uint32_t>(mask >> 32)},
                           at);
        uint32_t aligned = editor->insert(
            {.op = vir::Op::And, .type = vir::Type::I64, .a = sum, .b = masks},
            at);
        base = editor->insert(
            {.op = vir::Op::I2p, .type = vir::Type::Ptr, .a = aligned}, at);
        size += slot_alignment;
    }
    for (uint32_t v = 1; v < editor->old_insn_count; v++) {
        vir::Insn in = f->insns[v];
        if (in.op != vir::Op::Slotaddr || slot_places[in.a] == UINT64_MAX)
            continue;
        uint64_t offset = static_cast<uint64_t>(in.c) << 32 | in.b;
        editor->replace(v, vir::address_past(
                               *editor, base,
                               static_cast<int64_t>(slot_places[in.a] + offset),
                               at));
    }
}

void FrameConversion::entry_addresses(uint32_t at)
{
    uint32_t base = editor->resolve(at);
    for (uint32_t i = 0; i < places.size(); i++)
        addresses[i] = vir::address_past(*editor, base,
                                         static_cast<int64_t>(places[i]), at);
    address_slots(base);
}

/* `v`, just made in the open block, stored */
void FrameConversion::keep(uint32_t v, uint32_t at)
{
    vir::Type t = f->insns[v].type;
    editor->insert({.op = vir::Op::Store,
                    .type = vir::Type::Void,
                    .flags = kept_flags(t),
                    .a = addresses[kept[v] - 1],
                    .b = v},
                   at);
}

/* the operands of instruction `q` that its block's own values do not give:
   loaded in front of it, once a block */
void FrameConversion::restore_operands(uint32_t block, uint32_t q)
{
    vir::Insn &in = f->insns[q];
    vir::OperandIterator it{};
    vir::operand_iterator_init(&it, f, &in, false);
    while (uint32_t *operand = vir::operand_iterator_next(&it)) {
        uint32_t v = *operand;
        if (v >= editor->old_insn_count || !kept[v] ||
            vir::block_dominates(f, made_in[v] - 1, block))
            continue;
        uint32_t k = kept[v] - 1;
        if (loaded_in[k] != block + 1) {
            vir::Type t = f->insns[v].type;
            loads[k] = editor->insert({.op = vir::Op::Load,
                                       .type = t,
                                       .flags = kept_flags(t),
                                       .a = addresses[k]},
                                      q);
            loaded_in[k] = block + 1;
        }
        *operand = loads[k];
    }
}

void FrameConversion::rebuild()
{
    /* (the entry first: the addresses the others name are made there) */
    uint32_t count = f->block_count;
    for (uint32_t b = 0; b < count; b++) {
        vir::Block old = f->blocks[b];
        if (old.immediate_dominator == VIR_BLOCK_NONE)
            continue;
        editor->block_restart(b);
        /* an invoke's result is there where it goes on normally, in a block
           of its own */
        uint32_t invoked = 0;
        for (uint32_t i = 0; i < invokes.size(); i++)
            if (invoked_in[i] == b)
                invoked = invokes[i];
        if (invoked && old.predecessor_count != 1)
            VBUG("an invoke's normal block has another predecessor");
        bool started = false;
        uint32_t end = old.first + old.insn_count;
        for (uint32_t q = old.first; q < end; q++) {
            vir::Op op = f->insns[q].op;
            if (op == vir::Op::Nop || vir::opcode_is_constant(op))
                continue;
            bool leads = op == vir::Op::Bparam || op == vir::Op::Param ||
                         op == vir::Op::Landingpad;
            if (!leads && !started) {
                started = true;
                if (b == 0)
                    entry_addresses(frame);
                if (invoked)
                    keep(invoked, q);
            }
            /* (a multi's parts are taken before anything else) */
            if (!leads && op != vir::Op::Proj) {
                for (uint32_t i = 0; i < pending.size(); i++)
                    keep(pending[i], q);
                pending.clear();
            }
            restore_operands(b, q);
            editor->copy(q);
            if (kept[q] && op != vir::Op::Invoke)
                pending.push_back(q);
        }
    }
}

bool FrameConversion::run(uint64_t *frame_size)
{
    vir::analyses_invalidate(f);
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    /* (the one parameter) */
    frame = f->blocks[0].first;
    while (f->insns[frame].op != vir::Op::Param)
        frame++;
    find_values();
    place_slots();
    vir::Editor edit(f);
    editor = &edit;
    rebuild();
    *frame_size = valign_up(size, FRAME_ALIGNMENT);
    return edit.finish();
}

} // namespace

bool frame_conversion(vir::Function *f, uint64_t header,
                      const common::vector<uint32_t> &on_stack,
                      uint64_t *frame_size)
{
    return FrameConversion(f, header, on_stack).run(frame_size);
}

} // namespace codegen::gen
