/*
 * joined-loads (-O1 and up): a load whose bytes every way to it has just stored or loaded is a
 * block parameter with those values.
 *
 *     b1: store @tcb, v1; br b3                b1: store @tcb, v1; br b3(v1)
 *     b2: v2 = load @tcb; ...; br b3     =>    b2: v2 = load @tcb; ...; br b3(v2)
 *     b3: v3 = load @tcb                       b3(v3): ...
 *
 * The simplifier takes a load's value from an access that dominates it; here several do together.
 * A program that keeps its state in globals reads them back right behind the store
 * (Misc/richards_benchmark's schedule: `tcb = next` at the end of a round, `tcb` at the start of
 * the next), and a load waits several cycles for a store that is still on its way.  As LLVM's
 * GVN with its partial redundancy elimination.
 *
 * From the load backwards: the first access of the same bytes and type on each way is the value
 * there; what may write them otherwise ends the search.  At a join it goes on in each
 * predecessor, and the join gets a parameter (Join).  Where one predecessor of the load's own
 * block alone has no value, it gets the load, which then runs on that way only: so a load
 * that a loop's rounds hand on leaves the loop.  That needs a load that runs whenever its block does.
 *
 * Every load is decided on the function as it is, then all are edited at once: a value that is
 * itself a load that goes is what that load becomes.  At most JOINED_JOINS joins and JOINED_STEPS
 * instructions to a load.
 */
#include <array>

#include "../vir-internal.h"
#include "common/vector.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t JOINED_JOINS = 8, JOINED_STEPS = 300, JOINED_PARAMETERS = 32;

/* the bytes of a load: an offset from a slot, a symbol or a value */
struct Place {
    vir::Op origin = vir::Op::Nop; /* Slotaddr, Symaddr; Nop: another value */
    uint32_t base = 0;             /* the slot, the symbol, the value */
    uint32_t bytes = 0, flags = 0, tag = 0;
    uint32_t address = 0; /* as the access has it: root + from_root */
    uint32_t root = 0;
    int64_t from_root = 0;
    int64_t offset = 0;
    vir::Type type = vir::Type::Void;

    bool has_base_of(const Place &other) const
    {
        return origin == other.origin && base == other.base;
    }
    /* (nor may another access lie half over it) */
    bool is_apart(const Place &other) const
    {
        constexpr int64_t largest = int64_t{1} << 40;

        return offset > -largest && offset < largest &&
               other.offset > -largest && other.offset < largest &&
               (offset + bytes <= other.offset ||
                other.offset + other.bytes <= offset);
    }
};

/* what a place holds somewhere: a value, the parameter of a join, or (at the end of one block)
   what the load put there reads */
struct Held {
    enum class Kind : uint8_t { Unknown, Value, Join, Load };
    Kind kind = Kind::Unknown;
    uint32_t index = 0;
};

/* a parameter that a block with several predecessors gets for a place */
struct Join {
    Place place;
    uint32_t block = 0;
    uint32_t first = 0; /* of its arguments, one for each predecessor */
    uint32_t load = 0;  /* that it was made for */
    uint32_t given = 0; /* the block's parameters before the edit */
    /* the parameter: one that the block has already with these arguments, or a new one, known once
       the block is rebuilt */
    bool is_new = false;
    uint32_t parameter = 0;
};

struct Replaced {
    uint32_t load = 0;
    Held by;
};

/* a list of arguments whose entry waits for a join's parameter */
struct Patch {
    uint32_t entry = 0, join = 0;
};

class JoinedLoads
{
  public:
    JoinedLoads(vir::Function *function, vir::PassContext *context)
        : f(function), ctx(context),
          pointers(vir::alias::pointers_describe(function, context))
    {
    }
    bool run();

  private:
    Place place_of(const vir::Insn &in) const;
    bool is_written(const vir::Insn &in, const Place &place) const;
    bool holds(const vir::Insn &in, const Place &place, uint32_t *value,
               uint32_t v) const;
    Held held_at(uint32_t block, uint32_t end, const Place &place,
                 uint32_t load);
    bool join_fill(uint32_t join, uint32_t block);
    bool may_move_ahead(uint32_t load, uint32_t block) const;
    void load_decide(uint32_t load, uint32_t block);
    uint32_t parameter_like(const Join &from) const;
    void block_make(vir::Editor &ed, uint32_t block);
    void branch_make(vir::Editor &ed, uint32_t branch, uint32_t block);

    vir::Function *f;
    vir::PassContext *ctx;
    vir::alias::Pointers pointers;
    common::Owned<common::vector<Join>> joins;
    common::Owned<common::vector<Held>> arguments;
    common::Owned<common::vector<Replaced>> replaced;
    common::Owned<common::vector<Patch>> patches;
    uint32_t steps = 0;
};

/* the bytes that a load or store accesses */
Place JoinedLoads::place_of(const vir::Insn &in) const
{
    uint64_t offset = 0;
    Place place = {.bytes = vir::alias::access_bytes(f, &in),
                   .tag = vir::access_tag(&in),
                   .address = in.a,
                   .type = in.type};

    place.base = vir::alias::without_constants(f, in.a, &offset);
    place.root = place.base;
    place.from_root = static_cast<int64_t>(offset);
    const vir::Insn &from = f->insns[place.base];
    if (from.op == vir::Op::Slotaddr || from.op == vir::Op::Symaddr) {
        place.origin = from.op;
        place.base = from.a;
        offset += from.b | static_cast<uint64_t>(from.c) << 32;
    }
    place.offset = static_cast<int64_t>(offset);
    if (in.op == vir::Op::Store)
        place.type = f->insns[in.b].type;
    else
        place.flags = in.flags;
    return place;
}

/* in, no access that gives the place its value, may write the place */
bool JoinedLoads::is_written(const vir::Insn &in, const Place &place) const
{
    /* (it returns again with the memory that a longjmp left) */
    if (in.op == vir::Op::Setjmp)
        return true;
    if (!vir::alias::may_write(in.op) ||
        (vir::op_is_call(in.op) &&
         (in.flags & (vir::VirInsnFlagCallPure | vir::VirInsnFlagCallConst))))
        return false;
    if (in.op == vir::Op::Store) {
        const Place written = place_of(in);

        if (written.has_base_of(place))
            return !written.is_apart(place);
        if (!(in.flags & vir::VirInsnFlagVol) &&
            !vir::may_alias(written.tag, place.tag))
            return false;
    }
    if (in.op == vir::Op::Store)
        return !vir::alias::accesses_distinct(
            pointers,
            {.address = in.a, .bytes = vir::alias::access_bytes(f, &in)},
            {.address = place.address, .bytes = place.bytes});
    if (in.op == vir::Op::Memcpy || in.op == vir::Op::Memset)
        return !vir::alias::pointers_distinct(pointers, in.a, place.address);
    if (place.origin != vir::Op::Slotaddr || pointers.exposed[place.base])
        return true;
    /* (a call of memset or memcpy writes a slot that is not exposed) */
    vir::OperandIterator it = {};
    vir::Insn call = in;
    vir::operand_iterator_init(&it, f, &call, false);
    for (const uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        if (f->insns[*o].type == vir::Type::Ptr && *o != in.a &&
            !vir::alias::pointers_distinct(pointers, *o, place.address))
            return true;
    return false;
}

/* instruction v is an access of the whole place: *value is what it holds behind it */
bool JoinedLoads::holds(const vir::Insn &in, const Place &place,
                        uint32_t *value, uint32_t v) const
{
    if ((in.op != vir::Op::Load && in.op != vir::Op::Store) ||
        (in.flags & vir::VirInsnFlagVol))
        return false;
    const Place here = place_of(in);

    if (!here.has_base_of(place) || here.offset != place.offset ||
        here.bytes != place.bytes || here.type != place.type)
        return false;
    *value = v;
    if (in.op == vir::Op::Load)
        return ((here.flags ^ place.flags) & 7) == 0;
    /* (a store of a part of a register leaves the rest of it as it was) */
    *value = in.b;
    return place.bytes == vir::type_size(place.type);
}

/* what the place holds in front of instruction `end` of the block */
Held JoinedLoads::held_at(uint32_t block, uint32_t end, const Place &place,
                          uint32_t load)
{
    while (true) {
        const vir::Block &k = f->blocks[block];

        for (uint32_t v = end; v-- > k.first + k.parameter_count;) {
            const vir::Insn &in = f->insns[v];
            uint32_t value = 0;

            if (holds(in, place, &value, v))
                return {.kind = Held::Kind::Value, .index = value};
            if (!steps || v == place.base || is_written(in, place))
                return {};
            steps--;
        }
        if (!k.predecessor_count || !steps ||
            (place.origin == vir::Op::Nop && place.base >= k.first &&
             place.base < k.first + k.parameter_count))
            return {};
        if (k.predecessor_count == 1) {
            block = f->extra[k.predecessor_first];
            end = f->blocks[block].first + f->blocks[block].insn_count;
            steps--;
            continue;
        }
        for (uint32_t j = 0; j < joins.size(); j++) {
            const Place &other = joins[j].place;
            if (joins[j].block == block && other.has_base_of(place) &&
                other.offset == place.offset && other.bytes == place.bytes &&
                other.type == place.type && other.flags == place.flags &&
                other.tag == place.tag)
                return {.kind = Held::Kind::Join, .index = j};
        }
        uint32_t parameters = k.parameter_count + 1;
        for (const Join &join : joins)
            parameters += static_cast<uint32_t>(join.block == block);
        if ((k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)) ||
            parameters > JOINED_PARAMETERS)
            return {};
        joins.push_back({.place = place,
                         .block = block,
                         .load = load,
                         .given = k.parameter_count});
        return {.kind = Held::Kind::Join, .index = joins.size() - 1};
    }
}

/* the load runs whenever its block does, and could run in front of the block as well */
bool JoinedLoads::may_move_ahead(uint32_t load, uint32_t block) const
{
    const vir::Block &k = f->blocks[block];

    if (load < k.first || load >= k.first + k.insn_count)
        return false;
    for (uint32_t v = k.first; v < load; v++)
        if (vir::opcode_info(f->insns[v].op).effects &
            (vir::VirEffectC | vir::VirEffectA | vir::VirEffectT))
            return false;
    return true;
}

/* the join's arguments; false: a predecessor has none, and cannot get any */
bool JoinedLoads::join_fill(uint32_t join, uint32_t block)
{
    const uint32_t b = joins[join].block, load = joins[join].load;
    const Place place = joins[join].place;
    const vir::Block &k = f->blocks[b];
    const uint32_t first = arguments.size();
    bool moved = false;

    joins[join].first = first;
    for (uint32_t i = 0; i < k.predecessor_count; i++)
        arguments.push_back({});
    for (uint32_t i = 0; i < k.predecessor_count; i++) {
        const uint32_t p = f->extra[k.predecessor_first + i],
                       end = vir::block_terminator(f, p);

        if (f->insns[end].op != vir::Op::Br)
            return false;
        Held held = held_at(p, end, place, load);
        if (held.kind == Held::Kind::Unknown) {
            /* (not from the start of a round to the end of each) */
            if (moved || b != block || !may_move_ahead(load, b) ||
                vir::block_dominates(f, b, p) ||
                (f->blocks[p].flags & vir::VirBlockFlagCold))
                return false;
            moved = true;
            held = {.kind = Held::Kind::Load, .index = load};
        }
        arguments[first + i] = held;
    }
    return true;
}

void JoinedLoads::load_decide(uint32_t load, uint32_t block)
{
    const vir::Insn &in = f->insns[load];
    const uint32_t joins_before = joins.size(),
                   arguments_before = arguments.size();
    const Place place = place_of(in);

    if (place.origin == vir::Op::Slotaddr &&
        (f->slot[place.base].flags & vir::VirSlotFlagPinned))
        return;
    steps = JOINED_STEPS;
    const Held held = held_at(block, load, place, load);
    bool filled = held.kind != Held::Kind::Unknown;
    for (uint32_t j = joins_before; j < joins.size() && filled; j++)
        filled =
            joins.size() - joins_before <= JOINED_JOINS && join_fill(j, block);
    if (filled) {
        replaced.push_back({.load = load, .by = held});
        return;
    }
    joins.resize(joins_before);
    arguments.resize(arguments_before);
}

/* a parameter that the join's block has already with the same arguments, 0: none */
uint32_t JoinedLoads::parameter_like(const Join &from) const
{
    const vir::Block &k = f->blocks[from.block];

    for (uint32_t j = 0; j < k.parameter_count; j++) {
        bool same = f->insns[k.first + j].type == from.place.type;

        for (uint32_t i = 0; i < k.predecessor_count && same; i++) {
            const uint32_t p = f->extra[k.predecessor_first + i];
            const vir::Insn &br = f->insns[vir::block_terminator(f, p)];
            const Held &held = arguments[from.first + i];

            same = held.kind == Held::Kind::Value &&
                   held.index == f->extra[br.c + j];
        }
        if (same)
            return k.first + j;
    }
    return 0;
}

/* the branch with an argument more for each join of the block it goes to */
void JoinedLoads::branch_make(vir::Editor &ed, uint32_t branch, uint32_t block)
{
    const vir::Insn br = f->insns[branch];
    const vir::Block &to = f->blocks[br.a];
    std::array<uint32_t, JOINED_PARAMETERS> list = {}, waits = {};
    uint32_t count = 0, place = 0;

    while (f->extra[to.predecessor_first + place] != block)
        place++;
    for (const Join &join : joins) {
        if (join.block != br.a || !join.is_new)
            continue;
        for (; count < join.given; count++)
            list[count] = f->extra[br.c + count];
        const Held &held = arguments[join.first + place];
        list[count] = held.index;
        if (held.kind == Held::Kind::Load) {
            vir::Insn load = f->insns[join.load];
            load.a = join.place.root;
            if (join.place.from_root)
                load.a = vir::address_past(ed, load.a, join.place.from_root,
                                           join.load);
            list[count] = ed.insert(load, join.load);
        } else if (held.kind == Held::Kind::Join) {
            list[count] = branch; /* (until edit() puts the parameter there) */
            waits[count] = held.index + 1;
        }
        count++;
    }
    if (!count) {
        ed.copy(branch);
        return;
    }
    const uint32_t made = vir::extra_add(f, list.data(), count);
    if (!made) {
        ed.failed = true;
        return;
    }
    for (uint32_t j = 0; j < count; j++)
        if (waits[j])
            patches.push_back({.entry = made + j, .join = waits[j] - 1});
    f->insns[ed.copy(branch)].c = made;
}

void JoinedLoads::block_make(vir::Editor &ed, uint32_t block)
{
    const vir::Block k = f->blocks[block];
    uint32_t v = k.first;

    ed.block_restart(block);
    for (; v < k.first + k.parameter_count; v++)
        ed.copy(v);
    for (Join &join : joins)
        if (join.block == block && join.is_new)
            join.parameter = ed.insert(
                {.op = vir::Op::Bparam, .type = join.place.type}, join.load);
    for (; v < k.first + k.insn_count; v++) {
        bool goes = false;

        if (f->insns[v].op == vir::Op::Load)
            for (const Replaced &r : replaced)
                goes = goes || r.load == v;
        if (f->insns[v].op == vir::Op::Br)
            branch_make(ed, v, block);
        else if (!goes)
            ed.copy(v);
    }
}

bool JoinedLoads::run()
{
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    for (uint32_t b = 1; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        if (k.flags & vir::VirBlockFlagCold)
            continue;
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
            if (f->insns[v].op == vir::Op::Load &&
                !(f->insns[v].flags & vir::VirInsnFlagVol))
                load_decide(v, b);
    }
    if (replaced.empty())
        return false;
    for (Join &join : joins) {
        join.parameter = parameter_like(join);
        join.is_new = !join.parameter;
    }
    /* the blocks that change: with a load that goes, with a new parameter, and those in front */
    uint32_t *changes = vir::context_get()->bs[10];
    for (uint32_t b = 0; b < f->block_count; b++)
        changes[b] = 0;
    for (const Replaced &r : replaced)
        for (uint32_t b = 0; b < f->block_count; b++)
            if (r.load - f->blocks[b].first < f->blocks[b].insn_count)
                changes[b] = 1;
    for (const Join &join : joins) {
        const vir::Block &k = f->blocks[join.block];

        changes[join.block] = 1;
        for (uint32_t i = 0; i < k.predecessor_count; i++)
            changes[f->extra[k.predecessor_first + i]] = 1;
    }
    const uint32_t blocks = f->block_count;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++)
        if (changes[b])
            block_make(ed, b);
    for (const Patch &patch : patches)
        f->extra[patch.entry] = joins[patch.join].parameter;
    for (const Replaced &r : replaced) {
        if (r.by.kind == Held::Kind::Join)
            ed.replace(r.load, joins[r.by.index].parameter);
        else
            ed.replace(r.load, r.by.index);
    }
    ctx->changes += replaced.size();
    return ed.finish();
}

} // namespace

bool joined_loads_run(vir::Function *f, vir::PassContext *ctx)
{
    JoinedLoads loads(f, ctx);

    return loads.run();
}

} // namespace vir
