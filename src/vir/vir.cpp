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
 * Running past a limit (vir::MAX_INS, the
 * constant or extra tables) sets the thread's fail flag and the builder call returns 0; the caller
 * checks vir_is_failed() before using the function.
 */
#include <optional>
#include <algorithm>
#include "common/hash.h"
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
            static_cast<size_t>(vir::MAX_INS) * sizeof(vir::Insn), "vir: ins"));
        c->blocks[i] = static_cast<vir::Block *>(port::vreserve(
            static_cast<size_t>(vir::MAX_BLK) * sizeof(vir::Block),
            "vir: blk"));
        c->locations[i] = static_cast<vir::Location *>(port::vreserve(
            static_cast<size_t>(vir::MAX_LOC) * sizeof(vir::Location),
            "vir: loc"));
        c->debug_values[static_cast<size_t>(i)] =
            static_cast<vir::DebugValue *>(
                port::vreserve(static_cast<size_t>(vir::MAX_DEBUG_VALUE) *
                                   sizeof(vir::DebugValue),
                               "vir: debug values"));
    }
    c->debug_anchor = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(vir::MAX_INS) * 4, "vir: debug anchors"));
    c->debug_joined = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(vir::MAX_INS) * 4, "vir: debug joins"));
    c->debug_restart = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(vir::MAX_DEBUG_VALUE) * 12, "vir: debug restarts"));
    c->slots = static_cast<vir::Slot *>(port::vreserve(
        static_cast<size_t>(vir::MAX_SLOT) * sizeof(vir::Slot), "vir: slot"));
    c->extra_words = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(vir::MAX_EXTRA) * 4, "vir: extra"));
    c->scratch = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(vir::MAX_INS) * 4, "vir: tmp"));
    /* a word per value, after a word per block (join-blocks' block and value maps) */
    c->auxiliary = static_cast<uint32_t *>(port::vreserve(
        (static_cast<size_t>(vir::MAX_INS) + vir::MAX_BLK) * 4, "vir: aux"));
    for (auto &b : c->bs)
        b = static_cast<uint32_t *>(port::vreserve(
            static_cast<size_t>(vir::MAX_BLK) * 4, "vir: block scratch"));
    c->sc = static_cast<uint32_t *>(port::vreserve(
        static_cast<size_t>(vir::MAX_EXTRA) * 4, "vir: successors"));
    vir::context_thread = c;
    return c;
}

ContextScope::ContextScope() : outer(vir::context_get())
{
    vir::context_thread = outer->inner;
    outer->inner = vir::context_get();
}

ContextScope::~ContextScope()
{
    vir::context_thread = outer;
}

bool is_failed()
{
    return vir::context_thread && vir::context_thread->fail;
}

static inline uint32_t constant_hash(vir::Op op, vir::Type ty, uint32_t a,
                                     uint32_t b, uint32_t c)
{
    uint64_t h = common::hash_combine(0, common::pair_key(a, b));
    h = common::hash_combine(
        h, common::pair_key(
               static_cast<uint32_t>(op) << 8 | std::to_underlying(ty), c));
    return static_cast<uint32_t>(h);
}

static inline bool constant_matches(const vir::Insn *x, vir::Op op,
                                    vir::Type ty, uint32_t a, uint32_t b,
                                    uint32_t c)
{
    return x->op == op && x->type == ty && x->a == a && x->b == b && x->c == c;
}

/* the constant's value, or 0 when f has none */
uint32_t constant_find(const vir::Context *x, const vir::Function *f,
                       vir::Op op, vir::Type ty, uint32_t a, uint32_t b,
                       uint32_t c)
{
    uint32_t v =
        x->constants.find(vir::constant_hash(op, ty, a, b, c), [&](uint32_t i) {
            return vir::constant_matches(&f->insns[i], op, ty, a, b, c);
        });
    if (v == common::no_index)
        return 0;
    return v;
}

/* the value `v` from now on that of the constant k (constant_find found none) */
void constant_enter(vir::Context *x, const vir::Insn &k, uint32_t v)
{
    x->constants.insert(vir::constant_hash(k.op, k.type, k.a, k.b, k.c), v);
}

/* the table of the constants [1, nconst) of f (after canon, a load, or the verifier) */
void constant_table_rebuild(vir::Function *f)
{
    vir::Context *x = vir::context_get();

    x->constants.clear();
    for (uint32_t j = 1; j < f->constant_count && j < f->insn_count; j++) {
        const vir::Insn *c = &f->insns[j];

        if (vir::opcode_is_constant(c->op) &&
            !vir::constant_find(x, f, c->op, c->type, c->a, c->b, c->c) &&
            x->constants.size() < vir::MAX_CONST)
            vir::constant_enter(x, *c, j);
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
    c->constants.clear();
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

    if (f->insn_count >= vir::MAX_INS) {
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
    if (!vir::opcode_is_constant(op)) /* (a constant is no block's edge) */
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
    uint32_t v = vir::constant_find(x, f, op, ty, a, b, c);

    if (v)
        return v;
    if (x->constants.size() >= vir::MAX_CONST) {
        x->fail = true;
        return 0;
    }
    v = vir::insn_push(f, op, ty, 0, a, b, c);
    if (!v)
        return 0;
    vir::constant_enter(x, f->insns[v], v);
    return v;
}

uint32_t block_add(vir::Function *f, uint16_t fl)
{
    vir::Context *x = vir::context_get();
    vir::Block *b = nullptr;

    if (f->block_count >= vir::MAX_BLK) {
        x->fail = true;
        return vir::BLOCK_NONE;
    }
    b = &f->blocks[f->block_count];
    memset(b, 0, sizeof(*b));
    b->first = f->insn_count;
    b->flags = fl;
    b->immediate_dominator = vir::BLOCK_NONE;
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
            vir::
                MAX_BPARAM) { /* (the count would wrap: a br's list has its length) */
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

    if (f->slot_count >= vir::MAX_SLOT) {
        vir::context_get()->fail = true;
        return vir::BLOCK_NONE;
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

    if (n > vir::MAX_EXTRA - off) {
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
    if (f->location_count >= vir::MAX_LOC) {
        vir::context_get()->fail = true;
        return;
    }
    f->locations[f->location_count].first = f->insn_count;
    f->locations[f->location_count].source_location = loc;
    f->location_count++;
}

vir::DebugValue *debug_value_push(vir::Function *f,
                                  const vir::DebugValue &value)
{
    if (f->debug_values_dropped)
        return nullptr;
    if (f->debug_value_count >= vir::MAX_DEBUG_VALUE) {
        /* (the records stay, without values: an edit counts on their places) */
        for (auto &d : common::vspan(f->debug_values, f->debug_value_count)) {
            d.value = 0;
            d.constant = vir::Insn{};
        }
        f->debug_values_dropped = true;
        return nullptr;
    }
    vir::DebugValue *d = &f->debug_values[f->debug_value_count++];

    *d = value;
    return d;
}

vir::DebugValue *debug_value_add(vir::Function *f, uint32_t variable,
                                 uint32_t v)
{
    vir::DebugValue d = {.before = f->insn_count,
                         .variable = variable,
                         .value = v,
                         .sequence = 0,
                         .constant = {}};

    if (v && v < f->insn_count && vir::opcode_is_constant(f->insns[v].op)) {
        d.constant = f->insns[v];
        d.value = 0;
    }
    return vir::debug_value_push(f, d);
}

void debug_values_forget(vir::Function *f, uint32_t v)
{
    for (uint32_t i = 0; i < f->debug_value_count; i++)
        if (f->debug_values[i].value == v)
            f->debug_values[i].value = 0;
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

vir::OperandIterator operand_iterator_lists(vir::Function *f, vir::Insn *in,
                                            bool blocks)
{
    const vir::OpcodeInfo *oi = &vir::opcode_info(in->op);
    vir::Op op = in->op;
    uint32_t ne = f->extra_count;

    vir::OperandIterator it = {
        .function = f, .fields = vir::operand_fields(in), .stride = 1};
    if (op >= vir::Op::TargetFirst || !oi->name)
        return it;
    it.field_mask =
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
                it.base = in->c + 1;
                it.count = n;
            }
        } else if (op == vir::Op::Br) {
            uint32_t n = 0;
            if (in->a < f->block_count) {
                n = f->blocks[in->a].parameter_count;
            } else {
                n = 0;
            }

            if (static_cast<uint64_t>(in->c) + n <= ne) {
                it.base = in->c;
                it.count = n;
            }
        } else if ((op == vir::Op::Asm || op == vir::Op::Asmgoto) &&
                   static_cast<uint64_t>(in->b) + 2 <= ne) {
            uint32_t no = f->extra[in->b], ni = f->extra[in->b + 1];

            if (static_cast<uint64_t>(in->b) + 2 + no +
                    2 * static_cast<uint64_t>(ni) <=
                ne) {
                it.base = in->b + 2 + no + 1; /* the first input's value */
                it.count = ni;
                it.stride = 2;
            }
        }
    } else if (op == vir::Op::Switch && in->c < ne) {
        uint32_t n = f->extra[in->c];
        vir::Type ty = vir::Type::Void;
        if (in->a < f->insn_count)
            ty = f->insns[in->a].type;
        uint32_t st = 0;
        if (ty == vir::Type::I32 || ty == vir::Type::I64 ||
            ty == vir::Type::Ptr)
            st = vir::switch_stride(ty);

        if (st &&
            static_cast<uint64_t>(in->c) + 1 + static_cast<uint64_t>(n) * st <=
                ne) {
            it.base = in->c + 1 + st - 1;
            it.count = n;
            it.stride = st;
        }
    } else if (op == vir::Op::Ibr && in->c < ne) {
        uint32_t n = f->extra[in->c];

        if (static_cast<uint64_t>(in->c) + 1 + n <= ne) {
            it.base = in->c + 1;
            it.count = n;
        }
    } else if (op == vir::Op::Asmgoto && in->c < ne) {
        uint32_t n = f->extra[in->c];

        if (static_cast<uint64_t>(in->c) + 2 + n <= ne) {
            it.base = in->c + 1;
            it.count = n + 1; /* the fallthrough block, then the labels */
        }
    } else if (op == vir::Op::Invoke && in->c < ne) {
        uint32_t n = f->extra[in->c];

        if (static_cast<uint64_t>(in->c) + 3 + n <= ne) {
            it.base = in->c + 1 + n; /* after the values: normal, unwind */
            it.count = 2;
        }
    }
    return it;
}

/* ---------------- control-flow graph ---------------- */

/* successor lists of every block (CSR: succ[off[b] .. off[b+1])); false if a target is out of range or a range is */
bool successors_build(vir::Function *f, uint32_t *off, uint32_t *succ)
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
        const vir::Insn &branch = f->insns[t];
        if (branch.op == vir::Op::Br || branch.op == vir::Op::Brif) {
            /* (nearly every block; the iterator is for the lists of the others) */
            if (e + 2 > vir::MAX_EXTRA)
                return false;
            succ[e++] = branch.a;
            if (branch.op == vir::Op::Brif) {
                succ[e - 1] = branch.b;
                succ[e++] = branch.c;
                if (branch.b >= f->block_count)
                    return false;
            }
            if (succ[e - 1] >= f->block_count)
                return false;
        } else if (t && vir::opcode_is_terminator(branch.op)) {
            vir::Insn x = f->insns[t];
            uint32_t *p = nullptr;

            vir::OperandIterator it = vir::operand_iterator(f, &x, true);
            while ((p = vir::operand_iterator_next(&it))) {
                if (*p >= f->block_count || e >= vir::MAX_EXTRA)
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
    if (ne > vir::MAX_EXTRA - f->extra_count)
        return false;
    memset(cnt, 0, static_cast<size_t>(n) * 4);
    for (auto entry : common::vspan(succ, ne))
        cnt[entry]++;
    for (uint32_t b = 0, p = f->extra_count; b < n; b++) {
        f->blocks[b].predecessor_first = p;
        f->blocks[b].predecessor_count = 0;
        p += cnt[b];
    }
    f->has_loops = false;
    for (uint32_t b = 0; b < n; b++)
        for (uint32_t i = off[b]; i < off[b + 1]; i++) {
            vir::Block *t = &f->blocks[succ[i]];

            f->has_loops = f->has_loops || succ[i] <= b;

            f->extra[t->predecessor_first + t->predecessor_count++] = b;
        }
    f->extra_count += ne;
    x->cfg_end = f->extra_count;
    f->valid |= vir::VirValidCfg;
    return true;
}

uint32_t blocks_postorder(const vir::Function *f, const uint32_t *off,
                          const uint32_t *succ, uint32_t *order,
                          uint32_t *stack, uint32_t *left)
{
    uint32_t n = f->block_count, sp = 0, np = 0, unreached = 0;

    if (!n)
        return 0;
    for (uint32_t b = 0; b < n; b++)
        left[b] = vir::BLOCK_NONE;
    /* left doubles as the visited mark (1 on the stack) while the DFS runs */
    stack[sp++] = 0;
    left[0] = off[1] - off[0]; /* successors left to visit */
    while (sp) {
        uint32_t b = stack[sp - 1];

        if (left[b]) {
            uint32_t s = succ[off[b] + --left[b]];

            if (left[s] == vir::BLOCK_NONE) {
                left[s] = off[s + 1] - off[s];
                stack[sp++] = s;
            }
        } else {
            order[np++] = b;
            left[b] = 0;
            sp--;
        }
    }
    unreached = np;
    for (uint32_t b = 0; b < n; b++)
        if (left[b] == vir::BLOCK_NONE)
            order[unreached++] = b;
    return np;
}

/* reverse postorder from block 0 into rpo (successors visited last to first, so that
 * the first successor comes first); returns the count of reachable blocks */
static uint32_t blocks_reverse_postorder(const vir::Function *f,
                                         const uint32_t *off,
                                         const uint32_t *succ, uint32_t *rpo,
                                         uint32_t *stk, uint32_t *pos)
{
    uint32_t n = f->block_count,
             np = vir::blocks_postorder(f, off, succ, rpo, stk, pos);

    for (uint32_t i = 0; i < np / 2; i++) {
        uint32_t t = rpo[i];

        rpo[i] = rpo[np - 1 - i];
        rpo[np - 1 - i] = t;
    }
    for (uint32_t b = 0; b < n; b++)
        pos[b] = vir::BLOCK_NONE;
    for (uint32_t i = 0; i < np; i++)
        pos[rpo[i]] = i;
    return np;
}

/* Semi-NCA (Georgiadis; Lengauer and Tarjan's semidominators, then each immediate dominator as
 * the nearest common ancestor on the DFS tree): near linear, where Cooper, Harvey and Kennedy's
 * iteration took quadratic time on a long switch (each case's fall-through chain walked again).
 * id[b] is b's immediate dominator (id[0] = 0), vir::BLOCK_NONE for an unreachable block.  w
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
        dfn[b] = vir::BLOCK_NONE;
    dfn[0] = 0;
    vert[0] = 0;
    par[0] = 0;
    it[0] = off[0];
    stk[sp++] = 0;
    while (sp) {
        uint32_t b = stk[sp - 1];

        if (it[b] < off[b + 1]) {
            uint32_t s = succ[it[b]++];

            if (dfn[s] == vir::BLOCK_NONE) {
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
        anc[v] = vir::BLOCK_NONE;
    }
    for (uint32_t v = cnt; v-- > 1;) {
        const vir::Block *k = &f->blocks[vert[v]];

        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t u = dfn[f->extra[k->predecessor_first + j]];

            if (u == vir::BLOCK_NONE)
                continue;
            if (anc[u] !=
                vir::BLOCK_NONE) { /* eval: compress u's path, iteratively */
                uint32_t top = 0, y = u;

                while (anc[anc[y]] != vir::BLOCK_NONE) {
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
        id[b] = vir::BLOCK_NONE;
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
        block.immediate_dominator = vir::BLOCK_NONE;
        block.preorder = block.preorder_last = vir::BLOCK_NONE;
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

void uses_count(const vir::Function *f, uint32_t *count)
{
    memset(count, 0, f->insn_count * sizeof *count);
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::value_operands_each(const_cast<vir::Function *>(f), &f->insns[v],
                                 [count](uint32_t o, uint32_t) { count[o]++; });
    }
}

void uses_count(const vir::Function *f, uint8_t *cnt)
{
    memset(cnt, 0, f->insn_count);
    for (const auto &block : f->blocks_range()) {
        const vir::Block *k = &block;

        for (uint32_t i = k->first;
             i < k->first + k->insn_count && i < f->insn_count; i++) {
            if (vir::opcode_is_constant(f->insns[i].op))
                continue;
            vir::value_operands_each(const_cast<vir::Function *>(f),
                                     &f->insns[i], [&](uint32_t v, uint32_t) {
                                         if (v < f->insn_count && cnt[v] != 255)
                                             cnt[v]++;
                                     });
        }
    }
}

/* The analyses of `which` marked valid in f are computed again and compared.  Debug runs only: it
 * copies what it compares (malloc), puts f back as it found it, and returns the name of the first
 * stale analysis or NULL. */
const char *analyses_stale(vir::Function *f, uint32_t which)
{
    vir::Context *x = vir::context_get();
    uint32_t was = f->valid, checked = was & which, nextra = f->extra_count,
             mark = x->cfg_mark, end = x->cfg_end, nb = f->block_count;
    vir::Block *snap = nullptr;
    uint32_t *lists = nullptr, nl = 0;
    const char *stale = nullptr;

    if (!checked || !nb)
        return nullptr;
    snap = static_cast<vir::Block *>(
        malloc(static_cast<size_t>(nb) * sizeof *snap));
    if (!snap)
        return nullptr;
    memcpy(snap, f->blocks, static_cast<size_t>(nb) * sizeof *snap);
    if ((checked & vir::VirValidCfg) && end >= mark && end <= f->extra_count) {
        nl = end - mark;
        size_t selected = 0;
        if (nl) {
            selected = nl;
        } else {
            selected = 1;
        }
        lists = static_cast<uint32_t *>(malloc(selected * 4));
        if (!lists) {
            free(snap);
            return nullptr;
        }
        memcpy(lists, f->extra + mark, static_cast<size_t>(nl) * 4);
    }
    f->valid = 0;
    if (!vir::cfg_build(f)) {
        stale = "cfg";
    } else {
        if (checked & vir::VirValidCfg) {
            for (uint32_t b = 0; b < nb && !stale; b++) {
                if (f->blocks[b].predecessor_count != snap[b].predecessor_count)
                    stale = "cfg";
                else
                    for (uint32_t j = 0; j < snap[b].predecessor_count; j++)
                        if (f->extra[f->blocks[b].predecessor_first + j] !=
                            lists[snap[b].predecessor_first + j - mark])
                            stale = "cfg";
            }
        }
        if (!stale && (checked & vir::VirValidDom)) {
            if (!vir::dominators_build(f))
                stale = "dom";
            for (uint32_t b = 0; b < nb && !stale; b++)
                if (f->blocks[b].immediate_dominator !=
                        snap[b].immediate_dominator ||
                    f->blocks[b].preorder != snap[b].preorder ||
                    f->blocks[b].preorder_last != snap[b].preorder_last)
                    stale = "dom";
        }
    }
    memcpy(f->blocks, snap, static_cast<size_t>(nb) * sizeof *snap);
    if (lists)
        memcpy(f->extra + mark, lists, static_cast<size_t>(nl) * 4);
    f->extra_count = nextra;
    x->cfg_mark = mark;
    x->cfg_end = end;
    f->valid = was;
    free(lists);
    free(snap);
    return stale;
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

bool dominators_keep_order(const vir::Function *f)
{
    if (!(f->valid & vir::VirValidDom))
        return false;
    for (uint32_t b = 1; b < f->block_count; b++)
        if (f->blocks[b].immediate_dominator != vir::BLOCK_NONE &&
            f->blocks[b].immediate_dominator > b)
            return false;
    return true;
}

/* vir::canon after a dominators_build of f's present control flow that nothing ran after:
   the reverse postorder is still in bs[2].  A value operand v reads as replaced[v] when
   replaced is given (vir::Editor::finish's map, every chain followed to its end), so that
   the renaming and the renumbering are one sweep */
/* the first debug value at or after instruction q (they are sorted by before) */
uint32_t debug_value_first(const vir::Function *f, uint32_t q)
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
        } else if (v < f->insn_count && tmp[v] < 0xfffffffeu) {
            d.value = tmp[v];
        }
    } else if (d.constant.op == vir::Op::Labeladdr) {
        d.constant = vir::Insn{}; /* (its block id is not renumbered: none) */
    }
    d.before = k;
    if (*count < vir::MAX_DEBUG_VALUE)
        out[(*count)++] = d;
}

/* what canon asks about an opcode, in one read */
struct CanonOpcode {
    /* the fields that are values, as operand_field_masks */
    static constexpr uint8_t ValueA = 1, ValueB = 2, ValueC = 4;
    /* a nop or a constant: not a block's */
    static constexpr uint8_t Skipped = 8;
    /* its operands are fields alone, and it is none of the next two */
    static constexpr uint8_t Plain = 16;
    static constexpr uint8_t Terminator = 32, Parameter = 64;
    /* it has no list of operands: to read it, its fields are enough */
    static constexpr uint8_t NoList = 128;
};
constexpr std::array<uint8_t, 256> canon_opcodes_make()
{
    std::array<uint8_t, 256> table = {};
    for (uint32_t i = 0; i < table.size(); i++) {
        const auto op = static_cast<vir::Op>(i);
        if (op == vir::Op::Nop || vir::opcode_is_constant(op)) {
            table[i] = CanonOpcode::Skipped;
            continue;
        }
        if (vir::operand_field_masks[i] & vir::OperandFieldsOnly)
            table[i] = CanonOpcode::NoList | (vir::operand_field_masks[i] & 7);
        if (op == vir::Op::Bparam)
            table[i] |= CanonOpcode::Parameter;
        else if (op < vir::Op::TargetFirst && vir::opcode_is_terminator(op))
            table[i] |= CanonOpcode::Terminator;
        else if (op < vir::Op::TargetFirst && (table[i] & CanonOpcode::NoList))
            table[i] |= CanonOpcode::Plain;
    }
    return table;
}
constexpr auto canon_opcodes = canon_opcodes_make();

/* canon's questions about an operand, asked of every one in a function: what they read is in
   members, so that the sweep holds it in registers, and their calls are inline by force */
template <bool HasMap> struct OperandNumbers {
    /* in numbers: a value without one, and a constant that no operand has been yet */
    static constexpr uint32_t None = 0xffffffffu, NewConstant = 0xfffffffeu;
    const uint32_t *replaced;
    uint32_t *numbers;
    uint32_t insn_count;

    /* the value that operand v reads as; 0, which is none, for one out of range */
    VALWAYS_INLINE uint32_t value(uint32_t v) const
    {
        v = v < insn_count ? v : 0;
        return HasMap ? replaced[v] : v;
    }
    VALWAYS_INLINE bool is_new_constant(uint32_t v) const
    {
        return numbers[value(v)] == NewConstant;
    }
    /* operand v's number; 0: it has none */
    VALWAYS_INLINE uint32_t number(uint32_t v) const
    {
        const uint32_t n = numbers[value(v)];
        return n < NewConstant ? n : 0;
    }
    /* the first instruction from q on, before `end`, that has a list of operands or reads a new
       constant.  Most of a function has neither, and a loop of its own keeps what it needs in registers */
    VNOINLINE uint32_t plain_read(const vir::Insn *insns, uint32_t q,
                                  uint32_t end) const
    {
        const OperandNumbers here = *this;
        for (; q < end; q++) {
            const vir::Insn &in = insns[q];
            const uint32_t opcode = canon_opcodes[std::to_underlying(in.op)];
            if (!(opcode & (CanonOpcode::NoList | CanonOpcode::Skipped)) ||
                ((opcode & CanonOpcode::ValueA) &&
                 here.is_new_constant(in.a)) ||
                ((opcode & CanonOpcode::ValueB) &&
                 here.is_new_constant(in.b)) ||
                ((opcode & CanonOpcode::ValueC) && here.is_new_constant(in.c)))
                break;
        }
        return q;
    }
    /* the plain instructions and block parameters from q on, before `end`, renumbered from `to` on,
       which goes on with them; the first that is neither */
    VNOINLINE uint32_t plain_write(const vir::Insn *insns, uint32_t q,
                                   uint32_t end, vir::Insn *out,
                                   uint32_t *to) const
    {
        const OperandNumbers here = *this;
        uint32_t k = *to;
        for (; q < end; q++) {
            vir::Insn in = insns[q];
            const uint32_t opcode = canon_opcodes[std::to_underlying(in.op)];
            if (!(opcode & (CanonOpcode::Plain | CanonOpcode::Parameter))) {
                if (opcode & CanonOpcode::Skipped)
                    continue;
                break;
            }
            if (opcode & CanonOpcode::ValueA)
                in.a = here.number(in.a);
            if (opcode & CanonOpcode::ValueB)
                in.b = here.number(in.b);
            if (opcode & CanonOpcode::ValueC)
                in.c = here.number(in.c);
            out[k] = in;
            here.numbers[q] = k++;
        }
        *to = k;
        return q;
    }
};

/* canon_dominated with the question whether there is a replacement map answered at compile
   time: Editor::finish always has one, vir::canon never (its two sweeps then read and write
   operands without the map's load and its tests) */
template <bool HasMap>
static bool canon_sweep(vir::Function *f, const uint32_t *replaced,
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
        np += f->blocks[b].immediate_dominator != vir::BLOCK_NONE;
    /* keep the array order when every block comes after its immediate dominator */
    keep = !reverse_postorder;
    for (uint32_t b = 1; b < n; b++)
        if (f->blocks[b].immediate_dominator != vir::BLOCK_NONE &&
            f->blocks[b].immediate_dominator > b)
            keep = false;
    order =
        x->bs
            [3]; /* [0, np): the new order of blocks (the dominators' nx is dead) */
    nb =
        x->bs
            [0]; /* old block id -> new, vir::BLOCK_NONE if dropped (off[] is dead now) */
    for (uint32_t b = 0; b < n; b++)
        nb[b] = vir::BLOCK_NONE;
    if (keep) {
        for (uint32_t b = 0; b < n; b++)
            if (f->blocks[b].immediate_dominator != vir::BLOCK_NONE)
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
    vir::Insn *const insns = f->insns;
    for (uint32_t v = 0; v < f->insn_count; v++)
        tmp[v] = vir::opcode_is_constant(insns[v].op)
                     ? OperandNumbers<HasMap>::NewConstant
                     : OperandNumbers<HasMap>::None;
    tmp[0] = 0;
    x->constants.clear();
    const OperandNumbers<HasMap> operands = {
        .replaced = replaced, .numbers = tmp, .insn_count = f->insn_count};
    {
        vir::Function g = *f; /* the table is searched in dst's numbering */

        g.insns = dst;
        bool fits = true;
        const auto constant_enter = [&](uint32_t v) {
            vir::Insn cc = f->insns[v];
            uint32_t h = 0;

            if (cc.op == vir::Op::Labeladdr) {
                if (cc.a >= n || nb[cc.a] == vir::BLOCK_NONE)
                    return false;
                cc.a = nb[cc.a];
            }
            h = vir::constant_find(x, &g, cc.op, cc.type, cc.a, cc.b, cc.c);
            if (!h) {
                if (nc >= vir::MAX_CONST)
                    return false;
                h = nc++;
                dst[h] = cc;
                dst[h].flags = 0;
                vir::constant_enter(x, cc, h);
            }
            tmp[v] = h;
            return true;
        };
        for (auto entry : common::vspan(order, nord)) {
            const vir::Block *kb = &f->blocks[entry];

            if (static_cast<uint64_t>(kb->first) + kb->insn_count >
                f->insn_count)
                return false;
            const uint32_t end = kb->first + kb->insn_count;
            for (uint32_t q = kb->first;
                 (q = operands.plain_read(insns, q, end)) < end; q++) {
                vir::Insn *y = &insns[q]; /* only read */

                if (canon_opcodes[std::to_underlying(y->op)] &
                    CanonOpcode::Skipped)
                    continue;
                const auto operand_read = [&](uint32_t v) {
                    if (operands.is_new_constant(v))
                        fits = fits && constant_enter(operands.value(v));
                };
                if (y->op == vir::Op::Br && y->a < n) {
                    const uint32_t count = f->blocks[y->a].parameter_count;
                    if (static_cast<uint64_t>(y->c) + count <= f->extra_count)
                        for (const uint32_t v :
                             common::vspan(f->extra + y->c, count))
                            operand_read(v);
                    continue;
                }
                vir::value_operands_each(
                    f, y, [&](uint32_t v, uint32_t) { operand_read(v); });
            }
            if (!fits)
                return false;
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
        const vir::Location *const locations = f->locations;
        uint32_t location_count = f->location_count;
        if (!nl)
            location_count = 0;
        uint32_t nnl = 0;
        /* the runs of locations that begin at or before the last instruction looked at */
        uint32_t run = 0;

        for (uint32_t i = 0; i < nord; i++) {
            const vir::Block *kb = &f->blocks[order[i]];
            vir::Block *o = &nbk[i];
            uint32_t first = k;

            *o = *kb;
            o->immediate_dominator = nb
                [kb->immediate_dominator]; /* the tree over the reachable blocks only changes names; pre and post stay */
            o->first = first;
            o->predecessor_count = o->predecessor_first = 0;
            /* the run that holds the block's first instruction: where the block in front of it ended, most often;
               then followed forward, as a block's instructions are in order.  location_at: where the next
               begins, or the block's own does */
            uint32_t location_at = vir::BLOCK_NONE;

            if (location_count) {
                if ((run && locations[run - 1].first > kb->first) ||
                    (run < location_count &&
                     locations[run].first <= kb->first)) {
                    uint32_t lo = 0, hi = location_count;

                    while (lo < hi) {
                        uint32_t m = (lo + hi) / 2;

                        if (locations[m].first <= kb->first)
                            lo = m + 1;
                        else
                            hi = m;
                    }
                    run = lo;
                }
                location_at = kb->first;
            }
            /* the debug values in the block's range, each before the first instruction kept
               from its own on that is not a parameter */
            uint32_t dv = 0, dv_end = 0;
            if (f->debug_value_count) {
                dv = vir::debug_value_first(f, kb->first);
                dv_end = vir::debug_value_first(f, kb->first + kb->insn_count);
            }

            const uint32_t end = kb->first + kb->insn_count;
            for (uint32_t q = kb->first; q < end; q++) {
                /* (the plain ones up to where a debug value or a location is) */
                uint32_t stop = std::min(end, location_at);
                if (dv < dv_end)
                    stop = std::min(stop, f->debug_values[dv].before);
                if (q < stop && stop - q < vir::MAX_INS - k)
                    q = operands.plain_write(insns, q, stop, dst, &k);
                if (q >= end)
                    break;
                const uint32_t opcode =
                    canon_opcodes[std::to_underlying(insns[q].op)];
                if (opcode & CanonOpcode::Skipped)
                    continue;
                if (!(opcode & CanonOpcode::Parameter))
                    for (; dv < dv_end && f->debug_values[dv].before <= q; dv++)
                        vir::debug_value_renumber(f, f->debug_values[dv], k,
                                                  replaced, tmp, nd, &ndv);
                if (k >= vir::MAX_INS)
                    return false;
                /* renumbered in place in its new slot (no field is both a value and a block) */
                vir::Insn &z = dst[k];

                z = insns[q];
                const auto block_rename = [nb, n](uint32_t &word) {
                    word =
                        word < n && nb[word] != vir::BLOCK_NONE ? nb[word] : 0;
                };
                if (z.op == vir::Op::Br && z.a < n) {
                    /* (nearly every block ends in one of these two) */
                    const uint32_t count = f->blocks[z.a].parameter_count;
                    if (static_cast<uint64_t>(z.c) + count <= f->extra_count)
                        for (uint32_t &word :
                             common::vspan(f->extra + z.c, count))
                            word = operands.number(word);
                    block_rename(z.a);
                } else if (z.op == vir::Op::Brif) {
                    z.a = operands.number(z.a);
                    block_rename(z.b);
                    block_rename(z.c);
                } else {
                    /* only a terminator names blocks; its iterator is made before its values change
                       (a switch's cases depend on the type of its operand) */
                    std::optional<vir::OperandIterator> blocks;

                    if (opcode & CanonOpcode::Terminator)
                        blocks = vir::operand_iterator(f, &z, true);
                    vir::value_operands_each(
                        f, &z, [operands](uint32_t &word, uint32_t) {
                            word = operands.number(word);
                        });
                    if (blocks)
                        while (uint32_t *p =
                                   vir::operand_iterator_next(&*blocks))
                            block_rename(*p);
                }
                tmp[q] = k;
                if (q >= location_at) {
                    while (run < location_count && locations[run].first <= q)
                        run++;
                    location_at = vir::BLOCK_NONE;
                    if (run < location_count)
                        location_at = locations[run].first;
                    uint32_t l = 0xffffffffu;

                    if (run)
                        l = locations[run - 1].source_location;

                    if (l != 0xffffffffu &&
                        (!nnl || nl[nnl - 1].source_location != l) &&
                        nnl < vir::MAX_LOC) {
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
            uint32_t parameters = 0;
            while (parameters < o->insn_count &&
                   dst[first + parameters].op == vir::Op::Bparam)
                parameters++;
            o->parameter_count = static_cast<uint16_t>(parameters);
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
    /* (x->constants has the constants of dst since pass 1) */
    /* the old predecessor lists go, unless the edit appended lists behind them */
    if (x->cfg_end == f->extra_count)
        f->extra_count = x->cfg_mark;
    x->cfg_mark = x->cfg_end = f->extra_count;
    f->valid = vir::
        VirValidDom; /* renumbered above; the predecessor lists are built when asked for */
    return true;
}

bool canon_dominated(vir::Function *f, const uint32_t *replaced,
                     bool reverse_postorder)
{
    if (replaced)
        return vir::canon_sweep<true>(f, replaced, reverse_postorder);
    return vir::canon_sweep<false>(f, replaced, reverse_postorder);
}

/* ---------------- units ---------------- */

void unit_init(vir::Unit *u)
{
    memset(static_cast<void *>(u), 0, sizeof(*u));
}

const char *unit_string_copy(vir::Unit *u, const char *s, size_t n)
{
    char *p = static_cast<char *>(u->memory.allocate(n + 1));

    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

static void function_copy_free(const vir::Function &copy)
{
    free(copy.insns);
    free(copy.blocks);
    free(copy.slot);
    free(copy.extra);
    free(copy.locations);
    free(copy.debug_values);
}

void unit_functions_keep(vir::Unit *u, const common::vector<uint8_t> &kept)
{
    uint32_t to = 0;
    for (uint32_t i = 0; i < u->functions.size(); i++) {
        if (!kept[i]) {
            vir::function_copy_free(u->functions[i]);
            continue;
        }
        u->functions[to] = u->functions[i];
        u->function_symbols[to++] = u->function_symbols[i];
    }
    u->functions.resize(to);
    u->function_symbols.resize(to);
}

void unit_free(vir::Unit *u)
{
    for (const auto &function : u->functions)
        vir::function_copy_free(function);
    u->memory.release();
    u->symbols.release();
    u->signatures.release();
    u->signature_words.release();
    u->asms.release();
    u->item.release();
    u->functions.release();
    u->function_symbols.release();
    *u = {};
}

uint32_t unit_symbol_intern(vir::Unit *u, const char *name, size_t n)
{
    for (uint32_t i = 0; i < u->symbols.size(); i++)
        if (strlen(u->symbols[i].name) == n &&
            !memcmp(u->symbols[i].name, name, n))
            return i;
    vir::UnitSymbol &symbol = u->symbols.emplace_back();
    symbol.name = vir::unit_string_copy(u, name, n);
    symbol.kind = vir::SymbolKind::Undeclared;
    return u->symbols.size() - 1;
}

uint32_t unit_signature_words_intern(vir::Unit *u, const uint32_t *w,
                                     uint32_t n)
{
    for (uint32_t i = 0; i < u->signatures.size(); i++)
        if (u->signatures[i].count == n &&
            !memcmp(&u->signature_words[u->signatures[i].offset], w,
                    static_cast<size_t>(n) * 4))
            return i;
    u->signatures.push_back({.offset = u->signature_words.size(), .count = n});
    if (n)
        memcpy(u->signature_words.extend(n), w, size_t{n} * 4);
    return u->signatures.size() - 1;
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
    vir::function_copy(&u->functions.emplace_back(), f);
    u->function_symbols.push_back(sym);
}

void function_store(vir::Unit *u, uint32_t i, const vir::Function *f)
{
    vir::Function *d = &u->functions[i];

    vir::function_copy_free(*d);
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
    f->debug_values_dropped = s->debug_values_dropped;
    f->insn_count = s->insn_count;
    f->constant_count = s->constant_count;
    f->block_count = s->block_count;
    f->slot_count = s->slot_count;
    f->extra_count = s->extra_count;
    f->location_count = s->location_count;
    vir::constant_table_rebuild(f);
}

} // namespace vir
