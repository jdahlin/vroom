/*
 * slots-around-calls: a variable whose address only some seldom made calls are passed is a value between them.
 *
 *     $v: begin, end, room                       begin, end, room are values ($w, which promote removes)
 *     loop: e = load $v+8                         loop: ...
 *           brif e != load $v+16, x, y            =>    brif end != room, x, y
 *     x:    ...; store $v+8, e+20                 x:    ...; end = end + 20
 *     y:    call grow($v, t)                      y:    store $v, begin; store $v+8, end; store $v+16, room
 *                                                       call grow($v, t)
 *                                                       begin = load $v; end = load $v+8; room = load $v+16
 *
 * What std::vector's push_back leaves in a loop: the vector's three pointers were loaded and stored at every
 * element, for a call that makes it larger.  The element too, which was made in memory for that call to read and
 * copied from there (an address passed as `const T &`).
 *
 * Right when nothing has the address but during those calls: each is of a function whose body is known
 * and does not keep it (kept-addresses.h), and everything else is a load, a store or a copy of the variable's
 * parts.  A part is always the same bytes, so that promote makes each a value.  It pays when the
 * loads and stores run more often than what is written and read around the calls (block_frequencies).
 *
 * What is read again behind a call is only what the function still reads (live_find).  A landing pad that does has
 * the variable as the call left it, so it is read there; then every invoke that goes to that pad
 * writes it, also one that is not passed the address.
 *
 * Clang has most of these by inlining the call.  As GCC's IPA-SRA and modref, seen from the caller.
 */
#include <stdlib.h>

#include <array>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "kept-addresses.h"
#include "vir/alias.h"
#include "vir/block-frequency.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t VARIABLES_MAX = 32, PARTS_MAX = 8;
constexpr uint64_t VARIABLE_BYTES_MAX = 64;

/* bytes that are read and written together, as the first access has them */
struct Part {
    int64_t offset = 0;
    uint32_t bytes = 0;
    vir::Type type = vir::Type::Void;
    uint16_t flags = 0;
    bool is_written = false;
};

struct Variable {
    uint32_t slot = 0, copy = 0; /* ... and the slot that is its own */
    uint32_t part_count = 0;
    std::array<Part, PARTS_MAX> parts = {};
    uint64_t accesses = 0, calls = 0; /* how often */
    bool is_ruled_out = false;
};

struct SlotsAroundCalls {
    vir::Function *f = nullptr;
    const vir::PassContext *ctx = nullptr;
    const uint64_t *frequency = nullptr;
    /* per slot: 1 + its variable's number */
    uint8_t *variable_of = nullptr;
    /* per landing pad: the variables (bits) that are read there */
    uint32_t *at_pad = nullptr;
    /* per block: those that are read before they are written, from its start and behind its end */
    uint32_t *live_in = nullptr, *live_out = nullptr;
    std::array<Variable, VARIABLES_MAX> variables = {};
    uint32_t count = 0;

    void candidates_find();
    void access_note(const vir::Insn &in, uint64_t often);
    void uses_find();
    void copies_find();
    void side_note(uint32_t address, int64_t length, bool is_written,
                   uint64_t often);
    uint32_t own_address(vir::Editor &ed, uint32_t address, uint32_t at) const;
    uint32_t passed(const vir::Insn &call) const;
    void calls_check();
    void ruled_out_drop();
    uint32_t live_from(uint32_t i, uint32_t end, uint32_t behind) const;
    void live_find();
    void pads_find();
    bool shares_bytes(uint32_t slot) const;
    void store_all(vir::Editor &ed, uint32_t which, uint32_t at) const;
    void load_all(vir::Editor &ed, uint32_t which, uint32_t at) const;
    void copy_made(vir::Editor &ed, const Part &part, uint32_t from,
                   uint32_t to, uint32_t at) const;
    void access_make(vir::Editor &ed, uint32_t i) const;
    void rewrite();
};

/* the landing pad of an invoke */
uint32_t pad_of(const vir::Function *f, const vir::Insn &invoke)
{
    return f->extra[invoke.c + 2 + f->extra[invoke.c]];
}

uint32_t normal_block_of(const vir::Function *f, const vir::Insn &invoke)
{
    return f->extra[invoke.c + 1 + f->extra[invoke.c]];
}

/* the variables whose address the call is passed */
uint32_t SlotsAroundCalls::passed(const vir::Insn &call) const
{
    uint32_t which = 0;

    for (uint32_t k = 1; k <= f->extra[call.c]; k++) {
        const vir::Insn &in = f->insns[f->extra[call.c + k]];
        if (in.op == vir::Op::Slotaddr && variable_of[in.a])
            which |= uint32_t{1} << (variable_of[in.a] - 1);
    }
    return which;
}

/* the small slots that a call is passed */
void SlotsAroundCalls::candidates_find()
{
    for (const vir::Block &block : f->blocks_range())
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &call = f->insns[i];
            if (!vir::op_is_call(call.op))
                continue;
            for (uint32_t k = 1; k <= f->extra[call.c]; k++) {
                const vir::Insn &in = f->insns[f->extra[call.c + k]];
                if (in.op != vir::Op::Slotaddr || variable_of[in.a] ||
                    count == VARIABLES_MAX ||
                    f->slot[in.a].size > VARIABLE_BYTES_MAX ||
                    f->slot[in.a].flags &
                        (vir::VirSlotFlagParam | vir::VirSlotFlagPinned))
                    continue;
                variables[count].slot = in.a;
                variable_of[in.a] = static_cast<uint8_t>(++count);
            }
        }
}

void SlotsAroundCalls::access_note(const vir::Insn &in, uint64_t often)
{
    uint32_t slot = 0;
    int64_t offset = 0;

    if (!vir::alias::slot_address(f, in.a, &slot, &offset) ||
        !variable_of[slot])
        return;
    Variable &variable = variables[variable_of[slot] - 1];
    const uint32_t bytes = vir::alias::access_bytes(f, &in);
    uint32_t k = 0;
    variable.accesses += often;
    while (k < variable.part_count &&
           (variable.parts[k].offset + variable.parts[k].bytes <= offset ||
            offset + bytes <= variable.parts[k].offset))
        k++;
    if (k == PARTS_MAX || in.flags & vir::VirInsnFlagVol || offset < 0 ||
        static_cast<uint64_t>(offset) + bytes > f->slot[slot].size ||
        (k < variable.part_count && (variable.parts[k].offset != offset ||
                                     variable.parts[k].bytes != bytes))) {
        variable.is_ruled_out = true;
        return;
    }
    Part &part = variable.parts[k];
    if (k == variable.part_count) {
        part = {.offset = offset, .bytes = bytes, .type = in.type};
        if (in.op == vir::Op::Store)
            part.type = f->insns[in.b].type;
        part.flags = static_cast<uint16_t>(vir::insn_width_log2(in.flags));
        variable.part_count++;
    }
    part.is_written = part.is_written || in.op == vir::Op::Store;
}

/* what is done with the variables' addresses: loads, stores and calls alone, or the variable is ruled out */
void SlotsAroundCalls::uses_find()
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &in = f->insns[i];
            if (vir::op_is_call(in.op)) {
                const uint32_t which = passed(in);
                for (uint32_t k = 0; k < count; k++)
                    if (which >> k & 1)
                        variables[k].calls += frequency[b];
                continue;
            }
            const bool is_access =
                in.op == vir::Op::Load || in.op == vir::Op::Store;
            int64_t length = 0;
            const bool is_copy = vir::alias::memcpy_length(f, &in, &length);
            vir::Insn read = in;
            vir::value_operands_each(
                f, &read, [&](uint32_t v, uint32_t position) {
                    const vir::Insn &address = f->insns[v];
                    if (address.op == vir::Op::Slotaddr &&
                        variable_of[address.a] && !(is_access && !position) &&
                        !(is_copy && position <= 1))
                        variables[variable_of[address.a] - 1].is_ruled_out =
                            true;
                });
            if (is_access)
                access_note(in, frequency[b]);
        }
    }
}

/* length bytes at the address are copied, from there or to there: of a variable, they are so many of its parts */
void SlotsAroundCalls::side_note(uint32_t address, int64_t length,
                                 bool is_written, uint64_t often)
{
    uint32_t slot = 0;
    int64_t offset = 0, covered = 0;

    if (!vir::alias::slot_address(f, address, &slot, &offset) ||
        !variable_of[slot])
        return;
    Variable &variable = variables[variable_of[slot] - 1];
    variable.accesses += often;
    for (uint32_t k = 0; k < variable.part_count; k++) {
        Part &part = variable.parts[k];
        if (part.offset < offset || part.offset + part.bytes > offset + length)
            continue;
        covered += part.bytes;
        part.is_written = part.is_written || is_written;
    }
    /* (also one that is partly outside: the bytes of a part are in no other) */
    variable.is_ruled_out = variable.is_ruled_out || covered != length;
}

/* behind uses_find, which knows the parts from the loads and stores */
void SlotsAroundCalls::copies_find()
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &in = f->insns[i];
            int64_t length = 0;
            if (!vir::alias::memcpy_length(f, &in, &length))
                continue;
            side_note(in.a, length, true, frequency[b]);
            side_note(in.b, length, false, frequency[b]);
        }
    }
}

/* rules out what does not pay (by half as much again: what is written for a call delays its reads of it), and what
   a call keeps the address of */
void SlotsAroundCalls::calls_check()
{
    for (uint32_t k = 0; k < count; k++) {
        Variable &variable = variables[k];
        uint64_t around = 0;
        for (uint32_t p = 0; p < variable.part_count; p++)
            around += 1 + uint64_t{variable.parts[p].is_written};
        variable.is_ruled_out =
            variable.is_ruled_out || !variable.part_count ||
            2 * variable.accesses <= 3 * variable.calls * around;
    }
    for (const vir::Block &block : f->blocks_range())
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &in = f->insns[i];
            if (!vir::op_is_call(in.op))
                continue;
            const uint32_t which = passed(in);
            for (uint32_t k = 0; k < count; k++)
                if (which >> k & 1 && !variables[k].is_ruled_out)
                    variables[k].is_ruled_out =
                        call_keeps_slot(f, ctx, in, variables[k].slot);
        }
}

/* another variable may have slot's bytes at another time */
bool SlotsAroundCalls::shares_bytes(uint32_t slot) const
{
    for (uint32_t k = 0; k < f->slot_count; k++)
        if (k != slot && vir::alias::slots_overlaid(f, slot, k))
            return true;
    return false;
}

/* those ruled out are as any other slot; the rest keep their numbers */
void SlotsAroundCalls::ruled_out_drop()
{
    for (uint32_t k = 0; k < count; k++)
        if (variables[k].is_ruled_out)
            variable_of[variables[k].slot] = 0;
}

/* the variables that are read, from instruction i to the end of its block, before all their parts are written;
   behind: those that are where the block ends.  A call that is passed one reads it */
uint32_t SlotsAroundCalls::live_from(uint32_t i, uint32_t end,
                                     uint32_t behind) const
{
    std::array<uint32_t, VARIABLES_MAX> written = {}; /* bytes of each */
    uint32_t live = 0, dead = 0;

    for (; i < end; i++) {
        const vir::Insn &in = f->insns[i];
        uint32_t slot = 0;
        int64_t offset = 0, length = 0;
        if (vir::op_is_call(in.op)) {
            live |= passed(in) & ~dead;
            continue;
        }
        const bool is_copy = vir::alias::memcpy_length(f, &in, &length);
        if (is_copy || in.op == vir::Op::Load) {
            const uint32_t from = is_copy ? in.b : in.a;
            if (vir::alias::slot_address(f, from, &slot, &offset) &&
                variable_of[slot])
                live |= uint32_t{1} << (variable_of[slot] - 1) & ~dead;
        }
        if ((!is_copy && in.op != vir::Op::Store) ||
            !vir::alias::slot_address(f, in.a, &slot, &offset) ||
            !variable_of[slot])
            continue;
        const uint32_t k = variable_of[slot] - 1;
        const int64_t bytes =
            is_copy ? length : int64_t{vir::alias::access_bytes(f, &in)};
        for (uint32_t p = 0; p < variables[k].part_count; p++)
            if (variables[k].parts[p].offset >= offset &&
                variables[k].parts[p].offset < offset + bytes)
                written[k] |= uint32_t{1} << p;
        if (written[k] == (uint32_t{1} << variables[k].part_count) - 1)
            dead |= uint32_t{1} << k;
    }
    return live | (behind & ~dead);
}

void SlotsAroundCalls::live_find()
{
    for (bool changed = true; changed;) {
        changed = false;
        for (uint32_t b = f->block_count; b-- > 0;) {
            const vir::Block &block = f->blocks[b];
            const uint32_t live = live_from(
                block.first, block.first + block.insn_count, live_out[b]);
            if (live == live_in[b])
                continue;
            live_in[b] = live;
            changed = true;
            for (uint32_t k = 0; k < block.predecessor_count; k++)
                live_out[f->extra[block.predecessor_first + k]] |= live;
        }
    }
}

void SlotsAroundCalls::pads_find()
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Insn &last = f->insns[vir::block_terminator(f, b)];
        if (last.op != vir::Op::Invoke)
            continue;
        const uint32_t pad = pad_of(f, last);
        at_pad[pad] |= passed(last) & live_in[pad];
    }
    /* an invoke that is not passed it may run while its bytes are another's */
    uint32_t dropped = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Insn &last = f->insns[vir::block_terminator(f, b)];
        if (last.op != vir::Op::Invoke)
            continue;
        const uint32_t others = at_pad[pad_of(f, last)] & ~passed(last);
        for (uint32_t k = 0; k < count; k++)
            if (others >> k & 1 && shares_bytes(variables[k].slot)) {
                variables[k].is_ruled_out = true;
                dropped |= uint32_t{1} << k;
            }
    }
    for (uint32_t b = 0; b < f->block_count; b++)
        at_pad[b] &= ~dropped;
}

/* one part of the variable, from one slot to the other */
void SlotsAroundCalls::copy_made(vir::Editor &ed, const Part &part,
                                 uint32_t from, uint32_t to, uint32_t at) const
{
    std::array<uint32_t, 2> address = {};
    for (uint32_t k = 0; k < 2; k++)
        address[k] = ed.insert({.op = vir::Op::Slotaddr,
                                .type = vir::Type::Ptr,
                                .a = k ? to : from,
                                .b = static_cast<uint32_t>(part.offset)},
                               at);
    const uint32_t v = ed.insert({.op = vir::Op::Load,
                                  .type = part.type,
                                  .flags = part.flags,
                                  .a = address[0]},
                                 at);
    ed.insert({.op = vir::Op::Store,
               .type = vir::Type::Void,
               .flags = part.flags,
               .a = address[1],
               .b = v},
              at);
}

/* the variables (bits) as the calls expect them */
void SlotsAroundCalls::store_all(vir::Editor &ed, uint32_t which,
                                 uint32_t at) const
{
    for (uint32_t k = 0; k < count; k++)
        for (uint32_t p = 0; which >> k & 1 && p < variables[k].part_count; p++)
            if (variables[k].parts[p].is_written)
                copy_made(ed, variables[k].parts[p], variables[k].copy,
                          variables[k].slot, at);
}

/* ... and as a call left them: also a part that is only written here, which the next call may read */
void SlotsAroundCalls::load_all(vir::Editor &ed, uint32_t which,
                                uint32_t at) const
{
    for (uint32_t k = 0; k < count; k++)
        for (uint32_t p = 0; which >> k & 1 && p < variables[k].part_count; p++)
            copy_made(ed, variables[k].parts[p], variables[k].slot,
                      variables[k].copy, at);
}

/* the address in the variable's own slot, or as it is */
uint32_t SlotsAroundCalls::own_address(vir::Editor &ed, uint32_t address,
                                       uint32_t at) const
{
    vir::Insn in = f->insns[address];

    if (in.op != vir::Op::Slotaddr || !variable_of[in.a])
        return address;
    in.a = variables[variable_of[in.a] - 1].copy;
    return ed.insert(in, at);
}

void SlotsAroundCalls::access_make(vir::Editor &ed, uint32_t i) const
{
    const vir::Insn in = f->insns[i];
    uint32_t a = in.a, b = in.b;

    if (in.op == vir::Op::Load || in.op == vir::Op::Store ||
        in.op == vir::Op::Memcpy)
        a = own_address(ed, a, i);
    if (in.op == vir::Op::Memcpy)
        b = own_address(ed, b, i);
    const uint32_t made = ed.copy(i);
    f->insns[made].a = a;
    f->insns[made].b = b;
}

void SlotsAroundCalls::rewrite()
{
    const uint32_t old_blocks = f->block_count;
    common::AutoFree at_normal =
        static_cast<uint32_t *>(calloc(old_blocks, sizeof(uint32_t)));

    if (!at_normal)
        common::out_of_memory();
    for (uint32_t b = 0; b < old_blocks; b++) {
        const vir::Insn &last = f->insns[vir::block_terminator(f, b)];
        if (last.op == vir::Op::Invoke)
            at_normal[normal_block_of(f, last)] =
                passed(last) & live_in[normal_block_of(f, last)];
    }
    for (uint32_t k = 0; k < count; k++) {
        if (variables[k].is_ruled_out)
            continue;
        const vir::Slot slot = f->slot[variables[k].slot];
        variables[k].copy =
            vir::slot_add(f, slot.size, slot.align, slot.flags, INT64_MIN);
    }
    /* (a debugger finds the variable where the program has it) */
    for (uint32_t i = 0; i < f->debug_value_count; i++) {
        vir::Insn &constant = f->debug_values[i].constant;
        if (constant.op == vir::Op::Slotaddr && variable_of[constant.a])
            constant.a = variables[variable_of[constant.a] - 1].copy;
    }
    vir::Editor ed(f);
    for (uint32_t b = 0; b < old_blocks; b++) {
        const vir::Block old = f->blocks[b];
        uint32_t load = at_normal[b] | at_pad[b];

        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            const vir::Insn in = f->insns[i];
            /* (behind the parameters, the pad and what takes a call's results) */
            if (load && in.op != vir::Op::Bparam && in.op != vir::Op::Proj &&
                in.op != vir::Op::Landingpad) {
                load_all(ed, load, i);
                load = 0;
            }
            if (!vir::op_is_call(in.op)) {
                access_make(ed, i);
                continue;
            }
            const uint32_t which = passed(in);
            uint32_t store = which;
            if (in.op == vir::Op::Invoke)
                store |= at_pad[pad_of(f, in)];
            store_all(ed, store, i);
            ed.copy(i);
            if (in.op == vir::Op::Call &&
                !(in.flags & (vir::VirInsnFlagCallNoreturn |
                              vir::VirInsnFlagCallMusttail)))
                load = which & live_from(i + 1, old.first + old.insn_count,
                                         live_out[b]);
        }
    }
    ed.finish();
}

} // namespace

bool slots_around_calls_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!f->slot_count || ctx->for_size)
        return false;
    common::AutoFree variable_of =
        static_cast<uint8_t *>(calloc(f->slot_count, 1));
    const size_t blocks = f->block_count;
    common::AutoFree frequency =
        static_cast<uint64_t *>(calloc(blocks, sizeof(uint64_t)));
    common::AutoFree sets =
        static_cast<uint32_t *>(calloc(3 * blocks, sizeof(uint32_t)));
    if (!variable_of || !frequency || !sets)
        common::out_of_memory();
    SlotsAroundCalls pass = {.f = f,
                             .ctx = ctx,
                             .frequency = frequency,
                             .variable_of = variable_of,
                             .at_pad = sets,
                             .live_in = sets + blocks,
                             .live_out = sets + 2 * blocks};
    pass.candidates_find();
    if (!pass.count || !vir::cfg_build(f) ||
        !vir::block_frequencies(f, frequency))
        return false;
    pass.uses_find();
    pass.copies_find();
    pass.calls_check();
    pass.ruled_out_drop();
    pass.live_find();
    pass.pads_find();
    pass.ruled_out_drop();
    uint32_t left = 0;
    for (uint32_t k = 0; k < pass.count; k++)
        left += uint32_t{!pass.variables[k].is_ruled_out};
    if (!left)
        return false;
    pass.rewrite();
    ctx->changes += left;
    return true;
}

} // namespace vir
