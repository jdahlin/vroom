/*
 * vir.c: VIR's construction and analyses: the thread's reservations, building a function, operand
 * iteration, the CFG (vir_cfg_build), dominators, use counts, the canonical form (vir_canon) and the unit's
 * tables (SPEC-vir.md 2-3, 22).
 *
 * A function's arrays live in the thread's vir_context (vir_context_get: reserved once per thread, reused by
 * every function), so vir_function_begin invalidates the previous function on that thread: two functions of one
 * thread are never alive at once, and a vir_function is not passed to another thread.  Nothing is
 * allocated or cleared per function; constants are hash-consed in a table stamped with a generation
 * (22.3), which is what keeps vir_function_begin cheap.  Analyses are cached in the function with a validity
 * bit and recomputed by the getter only when something invalidated them; a pass that changes control
 * flow or operands must say so (vir_cfg_build's and vir_dominators_build's callers rely on it).  vir_canon is the form
 * every pass receives (the verifier rejects a builder-form function whose constants are not yet
 * in the constant region).
 * Running past a limit (VIR_MAX_INS, the
 * constant or extra tables) sets the thread's fail flag and the builder call returns 0; the caller
 * checks vir_is_failed() before using the function.
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "common/startup.h"
#include "common/attributes.h"
#include "common/literal.h"
#include "vir-internal.h"
#include "common/span.h"
#include "common/fail.h"

namespace vir
{

/* ---------------- the thread's reservations (22.2) ---------------- */

static thread_local vir::Context *context_thread;

vir::Context *context_get()
{
    vir::Context *c = vir::context_thread;

    if (c)
        return c;
    c = static_cast<vir::Context *>(calloc(1, sizeof(*c)));
    if (!c)
        common::out_of_memory();
    for (int i = 0; i < 2; i++) {
        c->insns[i] = static_cast<vir::Insn *>(port::vreserve(
            static_cast<size_t>(VIR_MAX_INS) * sizeof(vir::Insn), "vir: ins"));
        c->blocks[i] = static_cast<vir::Block *>(port::vreserve(
            static_cast<size_t>(VIR_MAX_BLK) * sizeof(vir::Block), "vir: blk"));
        c->locations[i] = static_cast<vir::Location *>(port::vreserve(
            static_cast<size_t>(VIR_MAX_LOC) * sizeof(vir::Location),
            "vir: loc"));
        c->debug_values[static_cast<size_t>(i)] =
            static_cast<vir::DebugValue *>(
                port::vreserve(static_cast<size_t>(VIR_MAX_DEBUG_VALUE) *
                                   sizeof(vir::DebugValue),
                               "vir: debug values"));
    }
    c->debug_anchor = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(VIR_MAX_INS) * 4, "vir: debug anchors"));
    c->debug_joined = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(VIR_MAX_INS) * 4, "vir: debug joins"));
    c->debug_restart = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(VIR_MAX_DEBUG_VALUE) * 12, "vir: debug restarts"));
    c->slots = static_cast<vir::Slot *>(port::vreserve(
        static_cast<size_t>(VIR_MAX_SLOT) * sizeof(vir::Slot), "vir: slot"));
    c->extra_words = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(VIR_MAX_EXTRA) * 4, "vir: extra"));
    c->scratch = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(VIR_MAX_INS) * 4, "vir: tmp"));
    /* a word per value, after a word per block (join-blocks' block and value maps) */
    c->auxiliary = static_cast<uint32_t *>(port::vreserve(
        (static_cast<size_t>(VIR_MAX_INS) + VIR_MAX_BLK) * 4, "vir: aux"));
    c->ctab = static_cast<vir::Cent *>(port::vreserve(
        (static_cast<size_t>(1) << VIR_CONSTANT_TABLE_BITS) * sizeof(*c->ctab),
        "vir: constants"));
    c->ctab_spare = static_cast<vir::Cent *>(
        port::vreserve((static_cast<size_t>(1) << VIR_CONSTANT_TABLE_BITS) *
                           sizeof(*c->ctab_spare),
                       "vir: constants"));
    for (auto &b : c->bs)
        b = static_cast<uint32_t *>(port::vreserve(
            static_cast<size_t>(VIR_MAX_BLK) * 4, "vir: block scratch"));
    c->sc = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(VIR_MAX_EXTRA) * 4, "vir: successors"));
    vir::context_thread = c;
    return c;
}

bool is_failed()
{
    return vir::context_thread && vir::context_thread->fail;
}

/* a new generation: every table entry written before is empty (22.3) */
/* both tables, when the generations wrap */
static void constant_table_clear(vir::Context *c)
{
    size_t bytes =
        (static_cast<size_t>(1) << VIR_CONSTANT_TABLE_BITS) * sizeof(*c->ctab);
    memset(c->ctab, 0, bytes);
    memset(c->ctab_spare, 0, bytes);
    c->gen = 1;
}

VPRIV void constant_table_reset(vir::Context *c)
{
    /* a table takes a generation each time it grows, at most the bits */
    if (++c->gen >= UINT32_MAX - VIR_CONSTANT_TABLE_BITS) {
        vir::constant_table_clear(c);
    }
    c->cmask = VIR_CONSTANT_TABLE_FIRST - 1;
    c->ncon = 0;
}

static inline uint32_t constant_hash(vir::Op op, vir::Type ty, uint32_t a,
                                     uint32_t b, uint32_t c)
{
    uint64_t h = (static_cast<uint64_t>(op) << 8 | std::to_underlying(ty)) *
                 0x9e3779b97f4a7c15ull;

    h = (h ^ a) * 0xff51afd7ed558ccdull;
    h = (h ^ b) * 0xc4ceb9fe1a85ec53ull;
    h = (h ^ c) * 0x9e3779b97f4a7c15ull;
    return static_cast<uint32_t>(h >> 40); /* the caller masks it */
}

static inline bool constant_matches(const vir::Insn *x, vir::Op op,
                                    vir::Type ty, uint32_t a, uint32_t b,
                                    uint32_t c)
{
    return x->op == op && x->type == ty && x->a == a && x->b == b && x->c == c;
}

/* twice the entries, in the spare table: what the current generation holds
   there is rehashed, the rest is older and so empty */
static void constant_table_grow(vir::Context *x, const vir::Function *f)
{
    uint32_t old_mask = x->cmask, old = x->gen;
    if (++x->gen == 0)
        common::job_fail("too many constant tables in one thread");
    x->cmask = old_mask * 2 + 1;
    for (uint32_t i = 0; i <= old_mask; i++) {
        if (x->ctab[i].gen != old)
            continue;
        const vir::Insn &in = f->insns[x->ctab[i].val];
        uint32_t h =
            vir::constant_hash(in.op, in.type, in.a, in.b, in.c) & x->cmask;
        while (x->ctab_spare[h].gen == x->gen)
            h = (h + 1) & x->cmask;
        x->ctab_spare[h] = {.gen = x->gen, .val = x->ctab[i].val};
    }
    std::swap(x->ctab, x->ctab_spare);
}

/* the entry for a key: its value, or 0 and *slot at the empty entry where it goes */
VPRIV uint32_t constant_find(vir::Context *x, const vir::Function *f,
                             vir::Op op, vir::Type ty, uint32_t a, uint32_t b,
                             uint32_t c, uint32_t *slot)
{
    if (x->ncon * 2 > x->cmask &&
        x->cmask < (static_cast<uint32_t>(1) << VIR_CONSTANT_TABLE_BITS) - 1)
        vir::constant_table_grow(x, f);
    uint32_t m = x->cmask, h = vir::constant_hash(op, ty, a, b, c) & m;

    while (x->ctab[h].gen == x->gen) {
        uint32_t v = x->ctab[h].val;

        if (vir::constant_matches(&f->insns[v], op, ty, a, b, c))
            return v;
        h = (h + 1) & m;
    }
    *slot = h;
    return 0;
}

/* the table of the constants [1, nconst) of f (after canon, a load, or the verifier) */
VPRIV void constant_table_rebuild(vir::Function *f)
{
    vir::Context *x = vir::context_get();

    vir::constant_table_reset(x);
    for (uint32_t j = 1; j < f->constant_count && j < f->insn_count; j++) {
        const vir::Insn *c = &f->insns[j];
        uint32_t slot = 0;

        if (vir::opcode_is_constant(c->op) &&
            !vir::constant_find(x, f, c->op, c->type, c->a, c->b, c->c,
                                &slot) &&
            x->ncon < VIR_MAX_CONST) {
            x->ctab[slot].gen = x->gen;
            x->ctab[slot].val = j;
            x->ncon++;
        }
    }
}

void constants_rehash(vir::Function *f)
{
    vir::constant_table_rebuild(f);
}

/* ---------------- construction ---------------- */

void function_begin(vir::Function *f, vir::Target target, uint32_t sym,
                    uint32_t fl)
{
    vir::Context *c = vir::context_get();

    memset(f, 0, sizeof(*f));
    c->fail = false;
    c->current = 0;
    c->block_current = c->location_current = c->debug_value_current = 0;
    c->cfg_mark = c->cfg_end = 0;
    vir::constant_table_reset(c);
    f->version = 1;
    f->target = target;
    f->symbol = sym;
    f->flags = fl;
    f->insns = c->insns[0];
    f->blocks = c->blocks[0];
    f->slot = c->slots;
    f->extra = c->extra_words;
    f->locations = c->locations[0];
    f->debug_values = c->debug_values[0];
    f->scratch = c->scratch;
    memset(&f->insns[0], 0, sizeof(vir::Insn)); /* index 0: a nop */
    f->insn_count = 1;
    f->extra[0] = 0; /* offset 0 means "none" */
    f->extra_count = 1;
}

static inline bool block_is_open(const vir::Function *f)
{
    return f->block_count != 0;
}

static uint32_t insn_push(vir::Function *f, vir::Op op, vir::Type ty,
                          uint32_t fl, uint32_t a, uint32_t b, uint32_t c)
{
    vir::Context *x = vir::context_get();
    vir::Insn *p = nullptr;

    if (f->insn_count >= VIR_MAX_INS) {
        x->fail = true;
        return 0;
    }
    p = &f->insns[f->insn_count];
    p->op = op;
    p->type = ty;
    p->flags = static_cast<uint16_t>(fl);
    p->a = a;
    p->b = b;
    p->c = c;
    if (vir::block_is_open(f))
        f->blocks[f->block_count - 1].insn_count++;
    vir::analyses_invalidate(f);
    return f->insn_count++;
}

uint32_t constant_raw_add(vir::Function *f, vir::Op op, vir::Type ty,
                          uint32_t a, uint32_t b, uint32_t c)
{
    return vir::insn_push(f, op, ty, 0, a, b, c);
}

uint32_t constant_add(vir::Function *f, vir::Op op, vir::Type ty, uint32_t a,
                      uint32_t b, uint32_t c)
{
    vir::Context *x = vir::context_get();
    uint32_t slot = 0, v = vir::constant_find(x, f, op, ty, a, b, c, &slot);

    if (v)
        return v;
    if (x->ncon >= VIR_MAX_CONST) {
        x->fail = true;
        return 0;
    }
    v = vir::insn_push(f, op, ty, 0, a, b, c);
    if (!v)
        return 0;
    x->ctab[slot].gen = x->gen;
    x->ctab[slot].val = v;
    x->ncon++;
    return v;
}

uint32_t block_add(vir::Function *f, uint16_t fl)
{
    vir::Context *x = vir::context_get();
    vir::Block *b = nullptr;

    if (f->block_count >= VIR_MAX_BLK) {
        x->fail = true;
        return VIR_BLOCK_NONE;
    }
    b = &f->blocks[f->block_count];
    memset(b, 0, sizeof(*b));
    b->first = f->insn_count;
    b->flags = fl;
    b->immediate_dominator = VIR_BLOCK_NONE;
    vir::analyses_invalidate(f);
    return f->block_count++;
}

/* T1-T3 of one instruction against the opcode table, cheap enough for every insn_add */
static bool insn_fits_table(const vir::Function *f, uint32_t idx)
{
    const vir::Insn &in = f->insns[idx];
    const vir::OpcodeInfo &oi = vir::opcode_info(in.op);
    const std::array<uint32_t, 3> w = {in.a, in.b, in.c};

    if (!oi.name || !vir::type_is_valid(in.type) ||
        !(oi.type_mask & vir::type_bit(in.type)) || (in.flags & ~oi.flags_mask))
        return false;
    for (size_t k = 0; k < 3; k++) {
        uint32_t kd = oi.operand_kinds[k];
        if (kd == vir::VirOperandKindNone) {
            if (w[k])
                return false;
            continue;
        }
        if (!vir::operand_kind_is_value(kd))
            continue;
        if (w[k] == 0 || w[k] >= f->insn_count ||
            !vir::operand_type_fits(kd, f->insns[w[k]].type, in.type))
            return false;
    }
    return true;
}

uint32_t insn_add(vir::Function *f, vir::Op op, vir::Type ty, uint32_t fl,
                  uint32_t a, uint32_t b, uint32_t c)
{
    vir::Block *k = nullptr;
    uint32_t v = 0;

    if (!f->block_count) {
        vir::context_get()->fail = true;
        return 0;
    }
    k = &f->blocks[f->block_count - 1];
    if (op == vir::Op::Bparam && k->parameter_count == k->insn_count) {
        if (k->parameter_count >=
            VIR_MAX_BPARAM) { /* (the count would wrap: a br's list has its length) */
            vir::context_get()->fail = true;
            return 0;
        }
        k->parameter_count++;
    }
    v = vir::insn_push(f, op, ty, fl, a, b, c);
    if (!v && op == vir::Op::Bparam && k->parameter_count > k->insn_count)
        k->parameter_count--;
    /* the table's rules of one instruction (T1-T3 of SPEC-vir.md 12), as it is made: a builder's
       mistake stops here, with the builder on the stack (doc/PLAN-vir-typed-build.md TB5);
       vir::insn_check names the rule.  Not after a limit was reached (the sticky fail: an operand
       may then be the 0 a full table returned, and the function is given up anyway) */
    if (v && op < vir::Op::TargetFirst && !vir::context_get()->fail &&
        !vir::insn_fits_table(f, v)) {
        std::array<char, 400> text{};
        common::Buffer why{};
        common::buffer_fixed(&why, text.data(), text.size());
        common::buffer_string_append(&why, "an instruction VIR rejects: ");
        vir::insn_check(f, v, &why);
        common::vbug(__FILE__, __LINE__, text.data());
    }
    return v;
}

uint32_t slot_add(vir::Function *f, uint64_t size, uint32_t align, uint32_t fl,
                  int64_t hint)
{
    vir::Slot *s = nullptr;

    if (f->slot_count >= VIR_MAX_SLOT) {
        vir::context_get()->fail = true;
        return VIR_BLOCK_NONE;
    }
    s = &f->slot[f->slot_count];
    s->size = size;
    s->align = align;
    s->flags = fl;
    s->hint = hint;
    return f->slot_count++;
}

uint32_t extra_add(vir::Function *f, const uint32_t *w, uint32_t n)
{
    uint32_t off = f->extra_count;

    if (n > VIR_MAX_EXTRA - off) {
        vir::context_get()->fail = true;
        return 0;
    }
    if (n)
        memcpy(&f->extra[off], w, static_cast<size_t>(n) * 4);
    f->extra_count += n;
    return off;
}

void location_add(vir::Function *f, uint32_t loc)
{
    if (f->location_count &&
        f->locations[f->location_count - 1].source_location == loc)
        return;
    if (f->location_count >= VIR_MAX_LOC) {
        vir::context_get()->fail = true;
        return;
    }
    f->locations[f->location_count].first = f->insn_count;
    f->locations[f->location_count].source_location = loc;
    f->location_count++;
}

void debug_value_add(vir::Function *f, uint32_t variable, uint32_t v)
{
    if (f->debug_value_count >= VIR_MAX_DEBUG_VALUE) {
        vir::context_get()->fail = true;
        return;
    }
    vir::DebugValue &d = f->debug_values[f->debug_value_count++];

    d = vir::DebugValue{.before = f->insn_count,
                        .variable = variable,
                        .value = v,
                        .sequence = 0,
                        .constant = {}};
    if (v && v < f->insn_count && vir::opcode_is_constant(f->insns[v].op)) {
        d.constant = f->insns[v];
        d.value = 0;
    }
}

void debug_values_sort(vir::Function *f)
{
    /* (std::stable_sort allocates: the position breaks ties instead) */
    for (uint32_t i = 0; i < f->debug_value_count; i++)
        f->debug_values[i].sequence = i;
    std::sort(f->debug_values, f->debug_values + f->debug_value_count,
              [](const vir::DebugValue &x, const vir::DebugValue &y) {
                  if (x.before != y.before)
                      return x.before < y.before;
                  return x.sequence < y.sequence;
              });
}

/* ---------------- operand and block-reference iteration ---------------- */

/* per opcode: the fields that hold values (low three bits) and blocks (the next three) */
std::array<uint8_t, std::to_underlying(vir::Op::TargetFirst)>
    operand_field_masks;

static void field_masks_init();
static common::AtStartup field_masks_init_startup{field_masks_init};

static void field_masks_init()
{
    for (uint32_t op = 0; op < std::to_underlying(vir::Op::TargetFirst); op++)
        for (int k = 0; k < 3; k++)
            vir::operand_field_masks[op] |= static_cast<uint8_t>(
                (vir::operand_kind_is_value(
                     vir::opcode_table[op].operand_kinds[k])
                     ? 1u
                     : 0)
                    << k |
                (vir::opcode_table[op].operand_kinds[k] ==
                         vir::VirOperandKindBlk
                     ? 8u
                     : 0)
                    << k);
    /* the opcodes operand_iterator_init_lists gives a list of extra words, or none at all */
    for (vir::Op op :
         {vir::Op::Call, vir::Op::Ret, vir::Op::Invoke, vir::Op::Br,
          vir::Op::Asm, vir::Op::Asmgoto, vir::Op::Switch, vir::Op::Ibr})
        vir::operand_field_masks[std::to_underlying(op)] |=
            vir::OperandFieldsOnly;
    for (uint32_t op = 0; op < std::to_underlying(vir::Op::TargetFirst); op++) {
        if (!vir::opcode_table[op].name)
            vir::operand_field_masks[op] = vir::OperandFieldsOnly;
        vir::operand_field_masks[op] ^= vir::OperandFieldsOnly;
    }
}

void operand_iterator_init_lists(vir::OperandIterator *it, vir::Function *f,
                                 vir::Insn *in, bool blocks)
{
    const vir::OpcodeInfo *oi = &vir::opcode_info(in->op);
    vir::Op op = in->op;
    uint32_t ne = f->extra_count;

    *it = VCC_LITERAL(vir::OperandIterator, .function = f, .insn = in,
                      .stride = 1);
    if (op >= vir::Op::TargetFirst || !oi->name)
        return;
    it->field_mask =
        (blocks ? vir::operand_field_masks[std::to_underlying(op)] >> 3
                : vir::operand_field_masks[std::to_underlying(op)]) &
        7;
    /* extra lists: n words at base (each a pointer-sized group, stride apart) */
    if (!blocks) {
        if ((op == vir::Op::Call || op == vir::Op::Ret ||
             op == vir::Op::Invoke) &&
            in->c < ne) {
            uint32_t n = f->extra[in->c];

            if (static_cast<uint64_t>(in->c) + 1 + n <= ne) {
                it->base = in->c + 1;
                it->count = n;
            }
        } else if (op == vir::Op::Br) {
            uint32_t n = 0;
            if (in->a < f->block_count) {
                n = f->blocks[in->a].parameter_count;
            } else {
                n = 0;
            }

            if (static_cast<uint64_t>(in->c) + n <= ne) {
                it->base = in->c;
                it->count = n;
            }
        } else if ((op == vir::Op::Asm || op == vir::Op::Asmgoto) &&
                   static_cast<uint64_t>(in->b) + 2 <= ne) {
            uint32_t no = f->extra[in->b], ni = f->extra[in->b + 1];

            if (static_cast<uint64_t>(in->b) + 2 + no +
                    2 * static_cast<uint64_t>(ni) <=
                ne) {
                it->base = in->b + 2 + no + 1; /* the first input's value */
                it->count = ni;
                it->stride = 2;
            }
        }
    } else if (op == vir::Op::Switch && in->c < ne) {
        uint32_t n = f->extra[in->c];
        vir::Type ty = vir::Type::Void;
        if (in->a < f->insn_count)
            ty = f->insns[in->a].type;
        uint32_t st = 0;
        if (ty == vir::Type::I32) {
            st = 3;
        } else if (ty == vir::Type::I64) {
            st = 5;
        } else {
            st = 0;
        }

        if (st &&
            static_cast<uint64_t>(in->c) + 1 + static_cast<uint64_t>(n) * st <=
                ne) {
            it->base = in->c + 1 + st - 1;
            it->count = n;
            it->stride = st;
        }
    } else if (op == vir::Op::Ibr && in->c < ne) {
        uint32_t n = f->extra[in->c];

        if (static_cast<uint64_t>(in->c) + 1 + n <= ne) {
            it->base = in->c + 1;
            it->count = n;
        }
    } else if (op == vir::Op::Asmgoto && in->c < ne) {
        uint32_t n = f->extra[in->c];

        if (static_cast<uint64_t>(in->c) + 2 + n <= ne) {
            it->base = in->c + 1;
            it->count = n + 1; /* the fallthrough block, then the labels */
        }
    } else if (op == vir::Op::Invoke && in->c < ne) {
        uint32_t n = f->extra[in->c];

        if (static_cast<uint64_t>(in->c) + 3 + n <= ne) {
            it->base = in->c + 1 + n; /* after the values: normal, unwind */
            it->count = 2;
        }
    }
}

uint32_t *operand_iterator_next(vir::OperandIterator *it)
{
    while (it->field_index < 3) {
        uint32_t k = it->field_index++;

        if (it->field_mask >> k & 1) {
            it->pos = k;
            if (k == 0) {
                return &it->insn->a;
            }
            if (k == 1) {
                return &it->insn->b;
            }
            return &it->insn->c;
        }
    }
    if (it->index < it->count) {
        it->pos = 3;
        return &it->function->extra[it->base + (it->index++) * it->stride];
    }
    return nullptr;
}

/* ---------------- control-flow graph ---------------- */

/* index of the last real instruction of block b: what is in its range that is not a constant created inside it */
VPRIV uint32_t block_terminator(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];

    for (uint32_t i = k->first + k->insn_count; i > k->first; i--)
        if (!vir::opcode_is_constant(f->insns[i - 1].op))
            return i - 1;
    return 0;
}

/* successor lists of every block (CSR: succ[off[b] .. off[b+1])); false if a target is out of range or a range is */
VPRIV bool successors_build(vir::Function *f, uint32_t *off, uint32_t *succ)
{
    uint32_t e = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t t = 0;

        off[b] = e;
        if (static_cast<uint64_t>(k->first) + k->insn_count > f->insn_count ||
            !k->insn_count)
            continue;
        t = vir::block_terminator(f, b);
        if (t && vir::opcode_is_terminator(f->insns[t].op)) {
            vir::Insn x = f->insns[t];
            vir::OperandIterator it;
            uint32_t *p = nullptr;

            vir::operand_iterator_init(&it, f, &x, true);
            while ((p = vir::operand_iterator_next(&it))) {
                if (*p >= f->block_count || e >= VIR_MAX_EXTRA)
                    return false;
                succ[e++] = *p;
            }
        }
    }
    off[f->block_count] = e;
    return true;
}

bool cfg_build(vir::Function *f)
{
    vir::Context *x = vir::context_get();
    uint32_t *off = x->bs[0], *cnt = x->bs[1], *succ = x->sc, ne = 0,
             n = f->block_count;

    if (f->valid & vir::VirValidCfg)
        return true;
    if (x->cfg_end == f->extra_count && x->cfg_end > x->cfg_mark)
        f->extra_count = x->cfg_mark; /* the lists of the last call: replaced */
    x->cfg_mark = x->cfg_end = f->extra_count;
    if (!vir::successors_build(f, off, succ))
        return false;
    ne = off[n];
    if (ne > VIR_MAX_EXTRA - f->extra_count)
        return false;
    memset(cnt, 0, static_cast<size_t>(n) * 4);
    for (auto entry : common::vspan(succ, ne))
        cnt[entry]++;
    for (uint32_t b = 0, p = f->extra_count; b < n; b++) {
        f->blocks[b].predecessor_first = p;
        f->blocks[b].predecessor_count = 0;
        p += cnt[b];
    }
    for (uint32_t b = 0; b < n; b++)
        for (uint32_t i = off[b]; i < off[b + 1]; i++) {
            vir::Block *t = &f->blocks[succ[i]];

            f->extra[t->predecessor_first + t->predecessor_count++] = b;
        }
    f->extra_count += ne;
    x->cfg_end = f->extra_count;
    f->valid |= vir::VirValidCfg;
    return true;
}

/* reverse postorder from block 0 into rpo (successors visited last to first, so that
 * the first successor comes first); returns the count of reachable blocks */
static uint32_t blocks_reverse_postorder(const vir::Function *f,
                                         const uint32_t *off,
                                         const uint32_t *succ, uint32_t *rpo,
                                         uint32_t *stk, uint32_t *pos)
{
    uint32_t n = f->block_count, sp = 0, np = 0;

    if (!n)
        return 0;
    for (uint32_t b = 0; b < n; b++)
        pos[b] = VIR_BLOCK_NONE;
    /* pos[] doubles as the visited mark (1 on the stack) while the DFS runs */
    stk[sp++] = 0;
    pos[0] = off[1] - off[0]; /* successors left to visit */
    while (sp) {
        uint32_t b = stk[sp - 1];

        if (pos[b]) {
            uint32_t s = succ[off[b] + --pos[b]];

            if (pos[s] == VIR_BLOCK_NONE) {
                pos[s] = off[s + 1] - off[s];
                stk[sp++] = s;
            }
        } else {
            rpo[np++] = b; /* postorder for now */
            pos[b] = 0;
            sp--;
        }
    }
    for (uint32_t i = 0; i < np / 2; i++) {
        uint32_t t = rpo[i];

        rpo[i] = rpo[np - 1 - i];
        rpo[np - 1 - i] = t;
    }
    for (uint32_t b = 0; b < n; b++)
        pos[b] = VIR_BLOCK_NONE;
    for (uint32_t i = 0; i < np; i++)
        pos[rpo[i]] = i;
    return np;
}

/* Semi-NCA (Georgiadis; Lengauer and Tarjan's semidominators, then each immediate dominator as
 * the nearest common ancestor on the DFS tree): near linear, where Cooper, Harvey and Kennedy's
 * iteration took quadratic time on a long switch (each case's fall-through chain walked again).
 * id[b] is b's immediate dominator (id[0] = 0), VIR_BLOCK_NONE for an unreachable block.  w
 * holds six per block scratch arrays; the vertices are numbered in DFS preorder. */
static void dominators_semi_nca(const vir::Function *f, const uint32_t *off,
                                const uint32_t *succ, uint32_t *id,
                                uint32_t **w)
{
    uint32_t n = f->block_count, cnt = 1, sp = 0;
    uint32_t *dfn = w[0], *vert = w[1], *par = w[2], *semi = w[3], *lab = w[4],
             *anc = w[5];
    uint32_t *it = id, *stk = semi; /* the DFS's own scratch, reused after it */

    for (uint32_t b = 0; b < n; b++)
        dfn[b] = VIR_BLOCK_NONE;
    dfn[0] = 0;
    vert[0] = 0;
    par[0] = 0;
    it[0] = off[0];
    stk[sp++] = 0;
    while (sp) {
        uint32_t b = stk[sp - 1];

        if (it[b] < off[b + 1]) {
            uint32_t s = succ[it[b]++];

            if (dfn[s] == VIR_BLOCK_NONE) {
                dfn[s] = cnt;
                vert[cnt] = s;
                par[cnt] = dfn[b];
                cnt++;
                it[s] = off[s];
                stk[sp++] = s;
            }
        } else
            sp--;
    }
    for (uint32_t v = 0; v < cnt; v++) {
        semi[v] = v;
        lab[v] = v;
        anc[v] = VIR_BLOCK_NONE;
    }
    for (uint32_t v = cnt; v-- > 1;) {
        const vir::Block *k = &f->blocks[vert[v]];

        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t u = dfn[f->extra[k->predecessor_first + j]];

            if (u == VIR_BLOCK_NONE)
                continue;
            if (anc[u] !=
                VIR_BLOCK_NONE) { /* eval: compress u's path, iteratively */
                uint32_t top = 0, y = u;

                while (anc[anc[y]] != VIR_BLOCK_NONE) {
                    id[top++] = y; /* id is free until the last loop */
                    y = anc[y];
                }
                while (top) {
                    uint32_t z = id[--top];

                    if (semi[lab[anc[z]]] < semi[lab[z]])
                        lab[z] = lab[anc[z]];
                    anc[z] = anc[anc[z]];
                }
                u = lab[u];
            }
            common::keep_min(semi[v], semi[u]);
        }
        anc[v] = par[v];
    }
    /* lab is free now: the immediate dominators by number */
    lab[0] = 0;
    for (uint32_t v = 1; v < cnt; v++) {
        uint32_t y = par[v];

        while (y > semi[v])
            y = lab[y];
        lab[v] = y;
    }
    for (uint32_t b = 0; b < n; b++)
        id[b] = VIR_BLOCK_NONE;
    for (uint32_t v = 0; v < cnt; v++)
        id[vert[v]] = vert[lab[v]];
}

bool dominators_build(vir::Function *f)
{
    vir::Context *x = vir::context_get();
    uint32_t n = f->block_count, np = 0, *rpo = x->bs[2], *stk = x->bs[3],
             *rn = x->bs[4], *id = x->bs[5];
    uint32_t *off = x->bs[0], *succ = x->sc, *sz = x->bs[1], *nx = x->bs[3];
    bool fresh = !(f->valid & vir::VirValidCfg);

    if (f->valid & vir::VirValidDom)
        return vir::cfg_build(
            f); /* vir_dominators_build has always left the predecessor lists behind; canon's renumbering did not */
    if (!n || !vir::cfg_build(f))
        return false;
    /* the successors must be in off/succ: vir_cfg_build left them unless it returned a cached result;
	 * stk and nx share bs[3] (the DFS is over) */
    if (!fresh && !vir::successors_build(f, off, succ))
        return false;
    np = vir::blocks_reverse_postorder(f, off, succ, rpo, stk, rn);
    vir::dominators_semi_nca(f, off, succ, id, x->bs + 6);
    /* subtree sizes, then preorder numbers: a child's range is inside its parent's */
    for (auto &entry : common::vspan(sz, n))
        entry = 1;
    for (uint32_t i = np; i-- > 1;)
        sz[id[rpo[i]]] += sz[rpo[i]];
    for (auto &block : common::vspan(f->blocks, n)) {
        block.immediate_dominator = VIR_BLOCK_NONE;
        block.preorder = block.preorder_last = VIR_BLOCK_NONE;
    }
    f->blocks[0].immediate_dominator = 0;
    f->blocks[0].preorder = 0;
    f->blocks[0].preorder_last = sz[0] - 1;
    nx[0] = 1;
    for (uint32_t i = 1; i < np; i++) {
        uint32_t b = rpo[i], p = id[b];

        f->blocks[b].immediate_dominator = p;
        f->blocks[b].preorder = nx[p];
        nx[p] += sz[b];
        nx[b] = f->blocks[b].preorder + 1;
        f->blocks[b].preorder_last = f->blocks[b].preorder + sz[b] - 1;
    }
    f->valid |= vir::VirValidDom;
    return true;
}

void uses_count(const vir::Function *f, uint8_t *cnt)
{
    memset(cnt, 0, f->insn_count);
    for (const auto &block : f->blocks_range()) {
        const vir::Block *k = &block;

        for (uint32_t i = k->first;
             i < k->first + k->insn_count && i < f->insn_count; i++) {
            vir::Insn x = f->insns[i];
            vir::OperandIterator it;
            uint32_t *p = nullptr;

            if (vir::opcode_is_constant(x.op))
                continue;
            vir::operand_iterator_init(&it, VUNCONST(vir::Function *, f), &x,
                                       false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->insn_count && cnt[*p] != 255)
                    cnt[*p]++;
        }
    }
}

/* ---------------- the canonical form (2.4, 22.5) ---------------- */

bool canon(vir::Function *f, bool reverse_postorder)
{
    vir::analyses_invalidate(
        f); /* the order is read from this run's scratch (bs[2]), not from a cached result */
    if (!f->block_count || !f->insn_count || !vir::dominators_build(f))
        return false;
    return vir::canon_dominated(f, nullptr, reverse_postorder);
}

/* vir::canon after a dominators_build of f's present control flow that nothing ran after:
   the reverse postorder is still in bs[2].  A value operand v reads as replaced[v] when
   replaced is given (vir::Editor::finish's map, every chain followed to its end), so that
   the renaming and the renumbering are one sweep */
/* the first debug value at or after instruction q (they are sorted by before) */
VPRIV uint32_t debug_value_first(const vir::Function *f, uint32_t q)
{
    uint32_t lo = 0, hi = f->debug_value_count;

    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;

        if (f->debug_values[m].before < q)
            lo = m + 1;
        else
            hi = m;
    }
    return lo;
}

/* canon's copy of debug value d before new instruction k: its value through replaced (a
   replacement by a constant becomes the constant) and renumbered by tmp; gone: none */
static void debug_value_renumber(const vir::Function *f, vir::DebugValue d,
                                 uint32_t k, const uint32_t *replaced,
                                 const uint32_t *tmp, vir::DebugValue *out,
                                 uint32_t *count)
{
    if (d.value) {
        uint32_t v = d.value;

        if (replaced && v < f->insn_count)
            v = replaced[v];
        d.value = 0;
        if (v < f->insn_count && vir::opcode_is_constant(f->insns[v].op)) {
            if (f->insns[v].op != vir::Op::Labeladdr)
                d.constant = f->insns[v];
        } else if (v < f->insn_count && tmp[v] != 0xffffffffu) {
            d.value = tmp[v];
        }
    } else if (d.constant.op == vir::Op::Labeladdr) {
        d.constant = vir::Insn{}; /* (its block id is not renumbered: none) */
    }
    d.before = k;
    if (*count < VIR_MAX_DEBUG_VALUE)
        out[(*count)++] = d;
}

bool canon_dominated(vir::Function *f, const uint32_t *replaced,
                     bool reverse_postorder)
{
    vir::Context *x = vir::context_get();
    uint32_t n = f->block_count, np = 0, *rpo = nullptr, *order = nullptr,
             nord = 0, *tmp = f->scratch, *nb = nullptr;
    vir::Insn *dst = nullptr;
    vir::Block *nbk = nullptr;
    vir::Location *nl = nullptr;
    uint32_t nc = 1, k = 0;
    bool keep = true;

    rpo = x->bs[2];
    if (reverse_postorder) {
        /* each block's last successor follows it where it can (an invoke's first, its
           normal block: SPEC-vir.md 8.8), so successors are walked in operand order */
        uint32_t *off = x->bs[0], *succ = x->sc;

        if (!vir::successors_build(f, off, succ))
            return false;
        for (uint32_t b = 0; b < n; b++)
            if (off[b + 1] != off[b] &&
                f->insns[vir::block_terminator(f, b)].op != vir::Op::Invoke)
                std::reverse(succ + off[b], succ + off[b + 1]);
        blocks_reverse_postorder(f, off, succ, rpo, x->bs[3], x->bs[4]);
    }
    np = 0;
    for (uint32_t b = 0; b < n; b++)
        np += f->blocks[b].immediate_dominator != VIR_BLOCK_NONE;
    /* keep the array order when every block comes after its immediate dominator */
    keep = !reverse_postorder;
    for (uint32_t b = 1; b < n; b++)
        if (f->blocks[b].immediate_dominator != VIR_BLOCK_NONE &&
            f->blocks[b].immediate_dominator > b)
            keep = false;
    order =
        x->bs
            [3]; /* [0, np): the new order of blocks (the dominators' nx is dead) */
    nb =
        x->bs
            [0]; /* old block id -> new, VIR_BLOCK_NONE if dropped (off[] is dead now) */
    for (uint32_t b = 0; b < n; b++)
        nb[b] = VIR_BLOCK_NONE;
    if (keep) {
        for (uint32_t b = 0; b < n; b++)
            if (f->blocks[b].immediate_dominator != VIR_BLOCK_NONE)
                order[nord++] = b;
    } else {
        for (auto entry : common::vspan(rpo, np))
            order[nord++] = entry;
    }
    for (uint32_t i = 0; i < nord; i++)
        nb[order[i]] = i;
    /* pass 1: the constants in order of first use (duplicates unified), written to dst */
    dst = x->insns[x->current ^ 1];
    memset(&dst[0], 0, sizeof(vir::Insn));
    memset(tmp, 0xff, static_cast<size_t>(f->insn_count) * 4);
    tmp[0] = 0;
    vir::constant_table_reset(x);
    {
        vir::Function g = *f; /* the table is searched in dst's numbering */

        g.insns = dst;
        for (auto entry : common::vspan(order, nord)) {
            const vir::Block *kb = &f->blocks[entry];

            if (static_cast<uint64_t>(kb->first) + kb->insn_count >
                f->insn_count)
                return false;
            for (uint32_t q = kb->first; q < kb->first + kb->insn_count; q++) {
                vir::Insn *y = &f->insns[q]; /* only read */
                vir::OperandIterator it;
                uint32_t *p = nullptr;

                if (y->op == vir::Op::Nop || vir::opcode_is_constant(y->op))
                    continue;
                vir::operand_iterator_init(&it, f, y, false);
                while ((p = vir::operand_iterator_next(&it))) {
                    uint32_t v = *p;

                    if (replaced && v < f->insn_count)
                        v = replaced[v];
                    if (v >= f->insn_count || tmp[v] != 0xffffffffu ||
                        !vir::opcode_is_constant(f->insns[v].op))
                        continue;
                    {
                        vir::Insn cc = f->insns[v];
                        uint32_t slot = 0, h = 0;

                        if (cc.op == vir::Op::Labeladdr) {
                            if (cc.a >= n || nb[cc.a] == VIR_BLOCK_NONE)
                                return false;
                            cc.a = nb[cc.a];
                        }
                        h = vir::constant_find(x, &g, cc.op, cc.type, cc.a,
                                               cc.b, cc.c, &slot);
                        if (!h) {
                            if (nc >= VIR_MAX_CONST)
                                return false;
                            h = nc++;
                            dst[h] = cc;
                            dst[h].flags = 0;
                            x->ctab[slot].gen = x->gen;
                            x->ctab[slot].val = h;
                            x->ncon++;
                        }
                        tmp[v] = h;
                    }
                }
            }
        }
    }
    /* pass 2: the block instructions, renumbered; lists are rewritten in place */
    nbk = x->blocks[x->block_current ^ 1];
    nl = x->locations[x->location_current ^ 1];
    vir::DebugValue *nd =
        x->debug_values[static_cast<size_t>(x->debug_value_current ^ 1)];
    uint32_t ndv = 0;

    k = nc;
    {
        uint32_t nnl = 0;

        for (uint32_t i = 0; i < nord; i++) {
            const vir::Block *kb = &f->blocks[order[i]];
            vir::Block *o = &nbk[i];
            uint32_t first = k;

            *o = *kb;
            o->immediate_dominator = nb
                [kb->immediate_dominator]; /* the tree over the reachable blocks only changes names; pre and post stay */
            o->first = first;
            o->parameter_count = 0;
            o->predecessor_count = o->predecessor_first = 0;
            /* the run that holds the block's first instruction, then followed forward: a
               block's instructions are in order */
            uint32_t run = 0;

            if (f->location_count) {
                uint32_t lo = 0, hi = f->location_count;

                while (lo < hi) {
                    uint32_t m = (lo + hi) / 2;

                    if (f->locations[m].first <= kb->first)
                        lo = m + 1;
                    else
                        hi = m;
                }
                run = lo;
            }
            /* the debug values in the block's range, each before the first instruction kept
               from its own on that is not a parameter */
            uint32_t dv = vir::debug_value_first(f, kb->first),
                     dv_end =
                         vir::debug_value_first(f, kb->first + kb->insn_count);

            for (uint32_t q = kb->first; q < kb->first + kb->insn_count; q++) {
                vir::Op op = f->insns[q].op;
                vir::OperandIterator iv, ib;
                uint32_t *p = nullptr;

                if (op == vir::Op::Nop || vir::opcode_is_constant(op))
                    continue;
                if (op != vir::Op::Bparam)
                    for (; dv < dv_end && f->debug_values[dv].before <= q; dv++)
                        vir::debug_value_renumber(f, f->debug_values[dv], k,
                                                  replaced, tmp, nd, &ndv);
                if (k >= VIR_MAX_INS)
                    return false;
                /* renumbered in place in its new slot (both iterators read the fields first) */
                vir::Insn &z = dst[k];

                z = f->insns[q];
                vir::operand_iterator_init(&iv, f, &z, false);
                vir::operand_iterator_init(&ib, f, &z, true);
                while ((p = vir::operand_iterator_next(&iv))) {
                    uint32_t v = *p;

                    if (replaced && v < f->insn_count)
                        v = replaced[v];

                    if (v < f->insn_count && tmp[v] != 0xffffffffu) {
                        *p = tmp[v];
                    } else {
                        *p = 0;
                    }
                }
                while ((p = vir::operand_iterator_next(&ib))) {
                    if (*p < n && nb[*p] != VIR_BLOCK_NONE) {
                        *p = nb[*p];
                    } else {
                        *p = 0;
                    }
                }
                if (z.op == vir::Op::Bparam && o->parameter_count == k - first)
                    o->parameter_count++;
                tmp[q] = k;
                if (f->location_count && nl) {
                    while (run < f->location_count &&
                           f->locations[run].first <= q)
                        run++;
                    uint32_t l = 0xffffffffu;

                    if (run)
                        l = f->locations[run - 1].source_location;

                    if (l != 0xffffffffu &&
                        (!nnl || nl[nnl - 1].source_location != l) &&
                        nnl < VIR_MAX_LOC) {
                        nl[nnl].first = k;
                        nl[nnl].source_location = l;
                        nnl++;
                    }
                }
                k++;
            }
            for (; dv < dv_end && k > first; dv++)
                vir::debug_value_renumber(f, f->debug_values[dv], k - 1,
                                          replaced, tmp, nd, &ndv);
            o->insn_count = k - first;
        }
        f->location_count = nnl;
    }
    f->debug_values = nd;
    f->debug_value_count = ndv;
    x->debug_value_current ^= 1;
    /* a block (and the constants) may only mention what is renumbered: operands defined later are 0 */
    f->insns = dst;
    f->blocks = nbk;
    f->locations = nl;
    x->current ^= 1;
    x->block_current ^= 1;
    x->location_current ^= 1;
    f->insn_count = k;
    f->constant_count = nc;
    f->block_count = nord;
    vir::constant_table_rebuild(f);
    f->extra_count = x->cfg_mark; /* the old predecessor lists */
    x->cfg_end = x->cfg_mark;
    f->valid = vir::
        VirValidDom; /* renumbered above; the predecessor lists are built when asked for */
    return true;
}

/* ---------------- units ---------------- */

void unit_init(vir::Unit *u)
{
    memset(u, 0, sizeof(*u));
}

VPRIV void *unit_alloc(vir::Unit *u, size_t n)
{
    size_t __size = 0;
    if (n) {
        __size = n;
    } else {
        __size = 1;
    }
    void *p = malloc(__size);

    if (!p)
        common::out_of_memory();
    if (u->heap_size == u->heap_capacity) {
        if (u->heap_capacity) {
            u->heap_capacity = u->heap_capacity * 2;
        } else {
            u->heap_capacity = 64;
        }
        u->heap = static_cast<void **>(
            realloc(u->heap, u->heap_capacity * sizeof(void *)));
        if (!u->heap)
            common::out_of_memory();
    }
    u->heap[u->heap_size++] = p;
    return p;
}

VPRIV const char *unit_string_copy(vir::Unit *u, const char *s, size_t n)
{
    char *p = static_cast<char *>(vir::unit_alloc(u, n + 1));

    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

#define VIR_UNIT_GROW(arr, n, cap)                                             \
    do {                                                                       \
        if ((n) == (cap)) {                                                    \
            (cap) = (cap) ? (cap) * 2 : 16;                                    \
            (arr) =                                                            \
                (decltype(arr))realloc((arr), (size_t)(cap) * sizeof(*(arr))); \
            if (!(arr))                                                        \
                common::out_of_memory();                                       \
        }                                                                      \
    } while (0)

void *unit_allocate(vir::Unit *u, size_t n)
{
    return vir::unit_alloc(u, n);
}

void unit_free(vir::Unit *u)
{
    for (const auto &function :
         common::vspan(u->functions, u->function_count)) {
        free(function.insns);
        free(function.blocks);
        free(function.slot);
        free(function.extra);
        free(function.locations);
        free(function.debug_values);
    }
    for (auto *entry : common::vspan(u->heap, u->heap_size))
        free(entry);
    free(u->heap);
    free(u->symbols);
    free(u->signatures);
    free(u->signature_words);
    free(u->asms);
    free(u->item);
    free(u->functions);
    free(u->function_symbols);
    memset(u, 0, sizeof(*u));
}

uint32_t unit_symbol_intern(vir::Unit *u, const char *name, size_t n)
{
    for (uint32_t i = 0; i < u->symbol_count; i++)
        if (strlen(u->symbols[i].name) == n &&
            !memcmp(u->symbols[i].name, name, n))
            return i;
    VIR_UNIT_GROW(u->symbols, u->symbol_count, u->symbol_capacity);
    memset(&u->symbols[u->symbol_count], 0, sizeof(vir::UnitSymbol));
    u->symbols[u->symbol_count].name = vir::unit_string_copy(u, name, n);
    u->symbols[u->symbol_count].kind = vir::SymbolKind::Undeclared;
    return u->symbol_count++;
}

uint32_t unit_signature_words_intern(vir::Unit *u, const uint32_t *w,
                                     uint32_t n)
{
    for (uint32_t i = 0; i < u->signature_count; i++)
        if (u->signatures[i].count == n &&
            !memcmp(&u->signature_words[u->signatures[i].offset], w,
                    static_cast<size_t>(n) * 4))
            return i;
    while (u->signature_word_count + n > u->signature_word_capacity) {
        if (u->signature_word_capacity) {
            u->signature_word_capacity = u->signature_word_capacity * 2;
        } else {
            u->signature_word_capacity = 64;
        }
        u->signature_words = static_cast<uint32_t *>(
            realloc(u->signature_words,
                    static_cast<size_t>(u->signature_word_capacity) * 4));
        if (!u->signature_words)
            common::out_of_memory();
    }
    VIR_UNIT_GROW(u->signatures, u->signature_count, u->signature_capacity);
    memcpy(&u->signature_words[u->signature_word_count], w,
           static_cast<size_t>(n) * 4);
    u->signatures[u->signature_count].offset = u->signature_word_count;
    u->signatures[u->signature_count].count = n;
    u->signature_word_count += n;
    return u->signature_count++;
}

static void *array_duplicate(const void *p, size_t n)
{
    size_t __size = 0;
    if (n) {
        __size = n;
    } else {
        __size = 1;
    }
    void *q = malloc(__size);

    if (!q)
        common::out_of_memory();
    if (n)
        memcpy(q, p, n);
    return q;
}

static void function_copy(vir::Function *d, const vir::Function *f)
{
    *d = *f;
    d->insns = static_cast<vir::Insn *>(vir::array_duplicate(
        f->insns, static_cast<size_t>(f->insn_count) * sizeof(vir::Insn)));
    d->blocks = static_cast<vir::Block *>(vir::array_duplicate(
        f->blocks, static_cast<size_t>(f->block_count) * sizeof(vir::Block)));
    d->slot = static_cast<vir::Slot *>(vir::array_duplicate(
        f->slot, static_cast<size_t>(f->slot_count) * sizeof(vir::Slot)));
    d->extra = static_cast<uint32_t *>(vir::array_duplicate(
        f->extra, static_cast<size_t>(f->extra_count) * 4));
    d->locations = static_cast<vir::Location *>(vir::array_duplicate(
        f->locations,
        static_cast<size_t>(f->location_count) * sizeof(vir::Location)));
    d->debug_values = static_cast<vir::DebugValue *>(vir::array_duplicate(
        f->debug_values,
        static_cast<size_t>(f->debug_value_count) * sizeof(vir::DebugValue)));
    d->scratch = nullptr;
}

void function_save(vir::Unit *u, const vir::Function *f, uint32_t sym)
{
    VIR_UNIT_GROW(u->functions, u->function_count, u->function_capacity);
    u->function_symbols = static_cast<uint32_t *>(
        realloc(u->function_symbols,
                static_cast<size_t>(u->function_capacity) * sizeof(uint32_t)));
    if (!u->function_symbols)
        common::out_of_memory();
    vir::function_copy(&u->functions[u->function_count], f);
    u->function_symbols[u->function_count] = sym;
    u->function_count++;
}

void function_store(vir::Unit *u, uint32_t i, const vir::Function *f)
{
    vir::Function *d = &u->functions[i];

    free(d->insns);
    free(d->blocks);
    free(d->slot);
    free(d->extra);
    free(d->locations);
    free(d->debug_values);
    vir::function_copy(d, f);
}

void function_load(vir::Function *f, const vir::Unit *u, uint32_t i)
{
    const vir::Function *s = &u->functions[i];

    vir::function_begin(f, s->target, s->symbol, s->flags);
    f->version = s->version;
    f->signature = s->signature;
    f->personality = s->personality;
    memcpy(f->insns, s->insns,
           static_cast<size_t>(s->insn_count) * sizeof(vir::Insn));
    memcpy(f->blocks, s->blocks,
           static_cast<size_t>(s->block_count) * sizeof(vir::Block));
    memcpy(f->slot, s->slot,
           static_cast<size_t>(s->slot_count) * sizeof(vir::Slot));
    memcpy(f->extra, s->extra, static_cast<size_t>(s->extra_count) * 4);
    memcpy(f->locations, s->locations,
           static_cast<size_t>(s->location_count) * sizeof(vir::Location));
    memcpy(f->debug_values, s->debug_values,
           static_cast<size_t>(s->debug_value_count) * sizeof(vir::DebugValue));
    f->debug_value_count = s->debug_value_count;
    f->insn_count = s->insn_count;
    f->constant_count = s->constant_count;
    f->block_count = s->block_count;
    f->slot_count = s->slot_count;
    f->extra_count = s->extra_count;
    f->location_count = s->location_count;
    vir::constant_table_rebuild(f);
}

} // namespace vir
