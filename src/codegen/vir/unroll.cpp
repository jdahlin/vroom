/*
 * Full unrolling of a small loop that runs a constant number of times: acc[k] over four
 * vectors, a copy of a short array.  The counter is a constant in each copy, so simplify folds
 * the addresses and promote-again keeps the elements in registers.
 *
 * Only a straight-line loop: a header that branches on counter <cc> constant, a chain of blocks
 * joined by br back to it, no calls.  A block of the chain may leave the loop early (brif to a
 * block of its own, a search's hit: for (i = 0; i < 3; i++) if (k[i] == key) return ...): each
 * copy then ends a block there, and the exit block takes the loop's values it reads as
 * parameters, one operand per copy.
 */
#include <array>
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "simplify.h"
#include "common/span.h"

constexpr auto VIRBUILD_UNROLL_TRIPS = 16;
/* with the vectorizer, which runs later: a longer loop of scalars is its */
constexpr auto VIRBUILD_UNROLL_SCALAR_TRIPS_VECTORIZING = 8;
constexpr auto VIRBUILD_UNROLL_SIZE = 640; /* instructions after unrolling */
constexpr auto VIRBUILD_UNROLL_BLOCKS = 32;
constexpr auto VIRBUILD_UNROLL_PARAMETERS = 24;
/* the loop's values an early exit's block reads */
constexpr auto VIRBUILD_UNROLL_EXIT_VALUES = 16;

struct virbuild_unroll_loop {
    uint32_t header, entry, exit;
    uint32_t entry_index, latch_index;      /* in the header's predecessors */
    uint32_t block[VIRBUILD_UNROLL_BLOCKS]; /* the header, then the chain */
    uint32_t block_count;
    std::array<uint32_t, VIRBUILD_UNROLL_PARAMETERS> parameter;
    uint32_t parameter_count;
    uint32_t counter; /* an index into parameter */
    int64_t first, step;
    uint32_t trips, size;
    bool vectorizing; /* -fvectorize */
    bool has_vector;  /* the loop computes with vectors already */
    std::array<uint32_t, VIRBUILD_UNROLL_SIZE> from;
    std::array<uint32_t, VIRBUILD_UNROLL_SIZE> to;
    uint32_t mapped;
    /* per block of the chain: the block its brif leaves the loop to (0: none, a br) */
    std::array<uint32_t, VIRBUILD_UNROLL_BLOCKS> side_exit;
    uint32_t side_exit_count;
    /* per early exit, in the chain's order: the loop's values its block reads */
    uint32_t exit_value[VIRBUILD_UNROLL_BLOCKS][VIRBUILD_UNROLL_EXIT_VALUES];
    std::array<uint32_t, VIRBUILD_UNROLL_BLOCKS> exit_value_count;
    /* per early exit: its block and the blocks only it reaches, which it dominates */
    uint32_t exit_region[VIRBUILD_UNROLL_BLOCKS][VIRBUILD_UNROLL_BLOCKS];
    std::array<uint32_t, VIRBUILD_UNROLL_BLOCKS> exit_region_count;
};

static bool virbuild_unroll_copyable(const vir::Insn *in)
{
    if (vir::opcode_info(in->op).effects &
        (vir::VIR_EFFECT_C | vir::VIR_EFFECT_T))
        return false;
    switch (in->op) {
    case vir::Op::Call:
    case vir::Op::Asm:
    case vir::Op::VaStart:
    case vir::Op::VaArg:
    case vir::Op::Aload:
    case vir::Op::Astore:
    case vir::Op::Axchg:
    case vir::Op::Axadd:
    case vir::Op::Acas:
    case vir::Op::Afence:
    case vir::Op::Barrier:
    case vir::Op::Labeladdr:
    case vir::Op::Setjmp:
    case vir::Op::Alloca:
    case vir::Op::Stacksave:
    case vir::Op::Stackrestore:
        return false;
    default:
        return !(in->op == vir::Op::Load || in->op == vir::Op::Store) ||
               !(in->flags & vir::VIR_INSN_FLAG_VOL);
    }
}

/* the instructions a copy of L's blocks has; false when one cannot be copied */
static bool virbuild_unroll_count(virbuild_context *V, virbuild_unroll_loop *L)
{
    L->size = 0;
    L->has_vector = false;
    for (auto entry : common::vspan(L->block, L->block_count))
        for (uint32_t q = V->blocks[entry].first_insn; q;
             q = V->insns[q].next) {
            if (virbuild_value_resolve(V, q) != q ||
                virbuild_promote_store_is_dead(V, q))
                continue;
            if (!virbuild_unroll_copyable(&V->insns[q].insn))
                return false;
            L->has_vector |= vir::type_is_vector(V->insns[q].insn.type);
            L->size++;
        }
    return true;
}

namespace
{

/* whether x can be an early exit's block: reached from the chain alone, no parameters */
bool virbuild_unroll_exit_block(virbuild_context *V,
                                const virbuild_unroll_loop *L, uint32_t x)
{
    const virbuild_preir_block *k = &V->blocks[x];

    if (x == L->header || x == L->exit || k->predecessor_count != 1 ||
        k->is_landing_pad || !k->terminator)
        return false;
    for (uint32_t p = k->first_parameter; p; p = V->insns[p].next)
        if (V->forward[p] == p)
            return false;
    return true;
}

/* whether the chain from block b (its index in L->block: at) leads back to the header */
bool virbuild_unroll_chain_from(virbuild_context *V, virbuild_unroll_loop *L,
                                uint32_t b, uint32_t at)
{
    L->block_count = at;
    if (b == L->header)
        return at > 1;
    const virbuild_preir_block *k = &V->blocks[b];

    if (at == VIRBUILD_UNROLL_BLOCKS || b == L->exit ||
        k->predecessor_count != 1 || !k->terminator || k->is_landing_pad)
        return false;
    for (uint32_t p = k->first_parameter; p; p = V->insns[p].next)
        if (V->forward[p] == p)
            return false;
    for (uint32_t i = 0; i < at; i++)
        if (L->block[i] == b)
            return false;
    L->block[at] = b;
    const vir::Insn *t = &V->insns[k->terminator].insn;

    if (t->op == vir::Op::Br) {
        L->side_exit[at] = 0;
        return virbuild_unroll_chain_from(V, L, t->a, at + 1);
    }
    if (t->op != vir::Op::Brif || t->b == t->c)
        return false;
    /* one successor leaves the loop, the other goes on */
    for (int side = 0; side < 2; side++) {
        uint32_t out = t->b, on = t->c;
        if (side) {
            out = t->c;
            on = t->b;
        }

        if (!virbuild_unroll_exit_block(V, L, out))
            continue;
        L->side_exit[at] = out;
        if (virbuild_unroll_chain_from(V, L, on, at + 1))
            return true;
    }
    return false;
}

/* whether the block after the header's branch starts a chain back to the header */
bool virbuild_unroll_chain(virbuild_context *V, virbuild_unroll_loop *L,
                           uint32_t b)
{
    L->block[0] = L->header;
    L->side_exit[0] = 0;
    if (!virbuild_unroll_chain_from(V, L, b, 1))
        return false;
    L->side_exit_count = 0;
    for (uint32_t i = 1; i < L->block_count; i++)
        if (L->side_exit[i])
            L->side_exit_count++;
    return true;
}

bool virbuild_unroll_in_loop(const virbuild_context *V,
                             const virbuild_unroll_loop *L, uint32_t v)
{
    uint32_t b = V->insns[v].block;

    for (uint32_t i = 0; i < L->block_count; i++)
        if (L->block[i] == b)
            return true;
    return false;
}

/* the blocks only from reaches, from included: their single-predecessor successors, at most
   VIRBUILD_UNROLL_BLOCKS of them */
uint32_t virbuild_unroll_region(virbuild_context *V,
                                const virbuild_unroll_loop *L, uint32_t from,
                                uint32_t *region)
{
    uint32_t count = 0;

    region[count++] = from;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t n = virbuild_block_successor_count(V, region[i]);

        for (uint32_t k = 0; k < n && count < VIRBUILD_UNROLL_BLOCKS; k++) {
            uint32_t t = *virbuild_block_successor_pointer(V, region[i], k);
            bool seen = t == L->header;

            for (uint32_t j = 0; j < count; j++)
                seen |= region[j] == t;
            if (!seen && V->blocks[t].predecessor_count == 1)
                region[count++] = t;
        }
    }
    return count;
}

/* with early exits, the copies no longer all reach the code after the loop: the loop's values
   may be read in an early exit's block (made its parameters) and after the header's exit (the
   last copy's), and nowhere else; false when they are */
bool virbuild_unroll_exit_uses(virbuild_context *V, virbuild_unroll_loop *L)
{
    /* the blocks only the header's exit reaches */
    std::array<uint32_t, VIRBUILD_UNROLL_BLOCKS> after;
    uint32_t after_count = virbuild_unroll_region(V, L, L->exit, after.data());

    if (V->blocks[L->exit].predecessor_count != 1)
        after_count = 0; /* (the exit is reached otherwise too) */
    for (uint32_t i = 0; i < L->block_count; i++) {
        L->exit_value_count[i] = 0;
        L->exit_region_count[i] = 0;
        if (L->side_exit[i])
            L->exit_region_count[i] = virbuild_unroll_region(
                V, L, L->side_exit[i], L->exit_region[i]);
    }
    for (uint32_t o = 0; o < V->block_order_count; o++) {
        uint32_t b = V->block_order[o];
        uint32_t exit_of = 0;
        bool after_exit = false;

        if (!V->blocks[b].is_reachable)
            continue;
        for (uint32_t i = 0; i < L->block_count; i++) {
            if (L->block[i] == b)
                exit_of = VIRBUILD_BLOCK_NONE;
            for (uint32_t j = 0; j < L->exit_region_count[i]; j++)
                if (L->exit_region[i][j] == b && exit_of != VIRBUILD_BLOCK_NONE)
                    exit_of = i;
        }
        if (exit_of == VIRBUILD_BLOCK_NONE)
            continue; /* (in the loop) */
        for (uint32_t j = 0; j < after_count; j++)
            after_exit |= after[j] == b;
        bool ok = true;

        for (uint32_t q = V->blocks[b].first_parameter;; q = V->insns[q].next) {
            uint32_t x = q;
            if (!q)
                x = V->blocks[b].first_insn;
            for (; x; x = V->insns[x].next) {
                if (virbuild_value_resolve(V, x) != x)
                    continue;
                VIRBUILD_FOR_EACH_OPERAND(V, x, o_, {
                    uint32_t v = virbuild_value_resolve(V, *o_);
                    if (virbuild_unroll_in_loop(V, L, v)) {
                        if (exit_of) {
                            uint32_t *n = &L->exit_value_count[exit_of];
                            bool known = false;
                            for (uint32_t j = 0; j < *n; j++)
                                known |= L->exit_value[exit_of][j] == v;
                            if (!known) {
                                if (*n == VIRBUILD_UNROLL_EXIT_VALUES)
                                    ok = false;
                                else
                                    L->exit_value[exit_of][(*n)++] = v;
                            }
                        } else if (!after_exit ||
                                   V->insns[v].block != L->header) {
                            ok = false;
                        }
                    }
                });
            }
            if (!q)
                break;
        }
        uint32_t t = V->blocks[b].terminator;
        if (t && V->insns[t].insn.op != vir::Op::Br)
            VIRBUILD_FOR_EACH_OPERAND(V, t, o_, {
                uint32_t v = virbuild_value_resolve(V, *o_);
                if (virbuild_unroll_in_loop(V, L, v)) {
                    if (exit_of) {
                        uint32_t *n = &L->exit_value_count[exit_of];
                        bool known = false;
                        for (uint32_t j = 0; j < *n; j++)
                            known |= L->exit_value[exit_of][j] == v;
                        if (!known && *n == VIRBUILD_UNROLL_EXIT_VALUES)
                            ok = false;
                        else if (!known)
                            L->exit_value[exit_of][(*n)++] = v;
                    } else if (!after_exit || V->insns[v].block != L->header) {
                        ok = false;
                    }
                }
            });
        if (!ok)
            return false;
    }
    return true;
}

} // namespace

/* the loop's counter and trip count from the header's branch; false when not constant */
static bool virbuild_unroll_trips(virbuild_context *V, virbuild_unroll_loop *L,
                                  bool continues_when_true)
{
    const vir::Insn *branch = &V->insns[V->blocks[L->header].terminator].insn;
    uint32_t test = virbuild_value_resolve(V, branch->a);
    vir::Insn compare = V->insns[test].insn;

    if (compare.op != vir::Op::Icmp || V->insns[test].block != L->header)
        return false;
    uint32_t a = virbuild_value_resolve(V, compare.a);
    uint32_t b = virbuild_value_resolve(V, compare.b);
    int64_t bound = 0;

    if (!virbuild_value_integer_constant(V, b, &bound))
        return false;
    for (uint32_t i = 0; i < L->parameter_count; i++) {
        uint32_t p = L->parameter[i];

        if (p != a)
            continue;
        const uint32_t *incoming = &V->extra[V->insns[p].insn.b];
        uint32_t first = virbuild_value_resolve(V, incoming[L->entry_index]);
        uint32_t next = virbuild_value_resolve(V, incoming[L->latch_index]);
        vir::Insn add = V->insns[next].insn;

        if (add.op != vir::Op::Add || virbuild_value_resolve(V, add.a) != p ||
            !virbuild_value_integer_constant(
                V, virbuild_value_resolve(V, add.b), &L->step) ||
            !virbuild_value_integer_constant(V, first, &L->first))
            return false;
        vir::Type type = V->insns[p].insn.type;

        if (type != vir::Type::I32 && type != vir::Type::I64)
            return false;
        L->counter = i;
        int64_t v = L->first;
        for (L->trips = 0; L->trips <= VIRBUILD_UNROLL_TRIPS; L->trips++) {
            bool holds =
                virbuild_compare_constants(compare.flags & 15, type, v, bound);

            if (holds != continues_when_true)
                return true;
            v = static_cast<int64_t>(static_cast<uint64_t>(v) +
                                     static_cast<uint64_t>(L->step));
            if (type == vir::Type::I32)
                v = static_cast<int32_t>(v);
        }
        return false;
    }
    return false;
}

static bool virbuild_unroll_find(virbuild_context *V, virbuild_unroll_loop *L,
                                 uint32_t h)
{
    const virbuild_preir_block *k = &V->blocks[h];

    if (!k->is_reachable || k->predecessor_count != 2 || !k->terminator ||
        k->is_landing_pad || V->insns[k->terminator].insn.op != vir::Op::Brif)
        return false;
    L->header = h;
    L->parameter_count = 0;
    for (uint32_t p = k->first_parameter; p; p = V->insns[p].next)
        if (V->forward[p] == p) {
            if (L->parameter_count == VIRBUILD_UNROLL_PARAMETERS)
                return false;
            L->parameter[L->parameter_count++] = p;
        }
    for (int side = 0; side < 2; side++) {
        uint32_t body = *virbuild_block_successor_pointer(
            V, h, static_cast<uint32_t>(side));

        L->exit = *virbuild_block_successor_pointer(
            V, h, static_cast<uint32_t>(1 - side));
        if (L->exit == h || !virbuild_unroll_chain(V, L, body))
            continue;
        uint32_t latch = L->block[L->block_count - 1];
        uint32_t first = V->predecessors[k->predecessor_first];
        uint32_t second = V->predecessors[k->predecessor_first + 1];

        if (first == latch)
            L->latch_index = 0;
        else if (second == latch)
            L->latch_index = 1;
        else
            return false;
        L->entry_index = 1 - L->latch_index;
        L->entry = V->predecessors[k->predecessor_first + L->entry_index];
        const virbuild_preir_block *entry = &V->blocks[L->entry];

        if (L->entry == latch || !entry->terminator ||
            V->insns[entry->terminator].insn.op != vir::Op::Br)
            return false;
        return virbuild_unroll_trips(V, L, side == 0) &&
               virbuild_unroll_count(V, L) &&
               (!L->side_exit_count || virbuild_unroll_exit_uses(V, L)) &&
               (!L->vectorizing || L->has_vector ||
                L->trips <= VIRBUILD_UNROLL_SCALAR_TRIPS_VECTORIZING) &&
               L->size * (L->trips + 1) <= VIRBUILD_UNROLL_SIZE;
    }
    return false;
}

/* v in the copy being made */
static uint32_t virbuild_unroll_value(virbuild_context *V,
                                      const virbuild_unroll_loop *L, uint32_t v)
{
    v = virbuild_value_resolve(V, v);
    for (uint32_t i = 0; i < L->mapped; i++)
        if (L->from[i] == v)
            return L->to[i];
    return v;
}

static void virbuild_unroll_map(virbuild_unroll_loop *L, uint32_t from,
                                uint32_t to)
{
    for (uint32_t i = 0; i < L->mapped; i++)
        if (L->from[i] == from) {
            L->to[i] = to;
            return;
        }
    L->from[L->mapped] = from;
    L->to[L->mapped++] = to;
}

/* one copy of block b's instructions at the end of block into */
static void virbuild_unroll_copy(codegen_context *e, virbuild_unroll_loop *L,
                                 uint32_t b, uint32_t into)
{
    virbuild_context *V = e->vir_builder;

    for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next) {
        if (virbuild_value_resolve(V, q) != q ||
            virbuild_promote_store_is_dead(V, q))
            continue;
        vir::Insn in = V->insns[q].insn;
        const vir::OpcodeInfo *info = &vir::opcode_info(in.op);
        std::array<uint32_t *, 3> operand = {&in.a, &in.b, &in.c};

        for (int k = 0; k < 3; k++)
            if (virbuild_operand_kind_is_value(info->operand_kinds[k]))
                *operand[static_cast<size_t>(k)] = virbuild_unroll_value(
                    V, L, *operand[static_cast<size_t>(k)]);
        uint32_t copy = virbuild_block_insn_append(e, into, in.op, in.type,
                                                   in.flags, in.a, in.b, in.c);

        V->insns[copy].location = V->insns[q].location;
        V->insns[copy].slot_plus_one = V->insns[q].slot_plus_one;
        virbuild_unroll_map(L, q, copy);
    }
}

namespace
{

/* the predecessors of block b: a new list of count, filled by the caller */
uint32_t *virbuild_unroll_predecessors_new(codegen_context *e, uint32_t b,
                                           uint32_t count)
{
    virbuild_context *V = e->vir_builder;

    if (V->predecessor_count + count > V->predecessor_capacity) {
        uint32_t capacity = V->predecessor_capacity * 2 + count + 16;
        void *grown =
            realloc(V->predecessors, capacity * sizeof *V->predecessors);
        if (!grown)
            virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
        V->predecessors = static_cast<uint32_t *>(grown);
        V->predecessor_capacity = capacity;
    }
    V->blocks[b].predecessor_first = V->predecessor_count;
    V->blocks[b].predecessor_count = count;
    V->predecessor_count += count;
    return &V->predecessors[V->blocks[b].predecessor_first];
}

/* the copy's block into ends in the chain block i's brif: its early exit or on to a new block,
   which it returns; the exit's parameters get this copy's values */
uint32_t virbuild_unroll_side_exit(codegen_context *e, virbuild_unroll_loop *L,
                                   uint32_t i, uint32_t into, uint32_t trip,
                                   uint32_t **parameter)
{
    virbuild_context *V = e->vir_builder;
    vir::Insn branch = V->insns[V->blocks[L->block[i]].terminator].insn;
    uint32_t on = virbuild_block_new(e);
    uint32_t x = L->side_exit[i];

    branch.a = virbuild_unroll_value(V, L, branch.a);
    if (branch.b == x)
        branch.c = on;
    else
        branch.b = on;
    V->blocks[into].terminator =
        virbuild_preir_insn_add(e, vir::Op::Brif, vir::Type::Void, branch.flags,
                                branch.a, branch.b, branch.c, into);
    V->blocks[on].is_reachable = 1;
    *virbuild_unroll_predecessors_new(e, on, 1) = into;
    V->predecessors[V->blocks[x].predecessor_first + trip] = into;
    for (uint32_t j = 0; j < L->exit_value_count[i]; j++)
        V->extra[V->insns[parameter[i][j]].insn.b + trip] =
            virbuild_unroll_value(V, L, L->exit_value[i][j]);
    return on;
}

} // namespace

static void virbuild_unroll_apply(codegen_context *e, virbuild_unroll_loop *L)
{
    virbuild_context *V = e->vir_builder;
    std::array<uint32_t, VIRBUILD_UNROLL_PARAMETERS> value;
    vir::Type type = V->insns[L->parameter[L->counter]].insn.type;
    int64_t counter = L->first;
    /* the copies' code goes on in a new block after each early exit */
    uint32_t into = L->entry;
    uint32_t parameter_space[VIRBUILD_UNROLL_BLOCKS]
                            [VIRBUILD_UNROLL_EXIT_VALUES];
    std::array<uint32_t *, VIRBUILD_UNROLL_BLOCKS> parameter;

    /* an early exit's block: a predecessor per copy, a parameter per loop value it reads */
    for (uint32_t i = 0; i < L->block_count; i++) {
        parameter[i] = parameter_space[i];
        uint32_t x = L->side_exit[i];
        if (!x)
            continue;
        virbuild_unroll_predecessors_new(e, x, L->trips);
        for (uint32_t j = 0; j < L->exit_value_count[i]; j++) {
            uint32_t v = L->exit_value[i][j];
            uint32_t p = virbuild_parameter_new(e, x, 0, V->insns[v].insn.type);

            std::array<uint32_t, VIRBUILD_UNROLL_TRIPS + 1> operands = {};
            V->insns[p].insn.b =
                virbuild_extra_append(e, operands.data(), L->trips);
            parameter[i][j] = p;
        }
        /* its region's reads of them (not the new parameters') */
        for (uint32_t r = 0; r < L->exit_region_count[i]; r++) {
            const virbuild_preir_block *k = &V->blocks[L->exit_region[i][r]];
            for (int list = 0; list < 3; list++) {
                uint32_t y = k->first_parameter;
                if (list == 1)
                    y = k->first_insn;
                else if (list == 2)
                    y = k->terminator;
                for (; y; y = V->insns[y].next) {
                    bool added = false;
                    for (uint32_t j = 0; j < L->exit_value_count[i]; j++)
                        added |= parameter[i][j] == y;
                    if (added || virbuild_value_resolve(V, y) != y ||
                        V->insns[y].insn.op == vir::Op::Br)
                        continue;
                    VIRBUILD_FOR_EACH_OPERAND(V, y, o_, {
                        uint32_t v = virbuild_value_resolve(V, *o_);
                        for (uint32_t j = 0; j < L->exit_value_count[i]; j++)
                            if (L->exit_value[i][j] == v)
                                *o_ = parameter[i][j];
                    });
                    if (list == 2)
                        break; /* (a terminator is in no list) */
                }
            }
        }
    }

    L->mapped = 0;
    for (uint32_t i = 0; i < L->parameter_count; i++)
        value[i] = virbuild_value_resolve(
            V, V->extra[V->insns[L->parameter[i]].insn.b + L->entry_index]);
    /* the trips, then the header once more for the test that leaves */
    for (uint32_t trip = 0; trip <= L->trips; trip++) {
        value[L->counter] = virbuild_constant_integer(e, type, counter);
        for (uint32_t i = 0; i < L->parameter_count; i++)
            virbuild_unroll_map(L, L->parameter[i], value[i]);
        uint32_t blocks = L->block_count;

        if (trip == L->trips)
            blocks = 1;
        for (uint32_t i = 0; i < blocks; i++) {
            virbuild_unroll_copy(e, L, L->block[i], into);
            if (L->side_exit[i] && trip < L->trips)
                into = virbuild_unroll_side_exit(e, L, i, into, trip,
                                                 parameter.data());
        }
        if (trip == L->trips)
            break;
        std::array<uint32_t, VIRBUILD_UNROLL_PARAMETERS> next;

        for (uint32_t i = 0; i < L->parameter_count; i++)
            next[i] = virbuild_unroll_value(
                V, L,
                V->extra[V->insns[L->parameter[i]].insn.b + L->latch_index]);
        for (uint32_t i = 0; i < L->parameter_count; i++)
            value[i] = next[i];
        counter = static_cast<int64_t>(static_cast<uint64_t>(counter) +
                                       static_cast<uint64_t>(L->step));
    }
    /* the exit now follows the entry block */
    virbuild_preir_block *exit = &V->blocks[L->exit];

    for (uint32_t j = 0; j < exit->predecessor_count; j++)
        if (V->predecessors[exit->predecessor_first + j] == L->header) {
            V->predecessors[exit->predecessor_first + j] = into;
            for (uint32_t p = exit->first_parameter; p; p = V->insns[p].next)
                if (V->forward[p] == p) {
                    uint32_t at = V->insns[p].insn.b + j;

                    V->extra[at] = virbuild_unroll_value(V, L, V->extra[at]);
                }
        }
    if (into == L->entry)
        V->insns[V->blocks[L->entry].terminator].insn.a = L->exit;
    else
        V->blocks[into].terminator = virbuild_preir_insn_add(
            e, vir::Op::Br, vir::Type::Void, 0, L->exit, 0, 0, into);
    /* what the loop defined is what its last copy did, for those after it */
    for (uint32_t i = 0; i < L->block_count; i++) {
        virbuild_preir_block *k = &V->blocks[L->block[i]];

        for (uint32_t p = k->first_parameter; p; p = V->insns[p].next)
            if (V->forward[p] == p)
                V->forward[p] = virbuild_unroll_value(V, L, p);
        for (uint32_t q = k->first_insn; q; q = V->insns[q].next) {
            if (V->forward[q] != q)
                continue;
            uint32_t last = virbuild_unroll_value(V, L, q);

            V->insns[q].insn = VCC_LITERAL(vir::Insn, vir::Op::Nop,
                                           vir::Type::Void, 0, 0, 0, 0);
            V->insns[q].slot_plus_one = 0;
            if (last != q)
                V->forward[q] = last;
        }
        k->first_insn = k->last_insn = k->terminator = 0;
        k->first_parameter = k->last_parameter = 0;
        k->predecessor_count = 0;
        k->is_reachable = 0;
    }
}

VPRIV bool virbuild_loops_unroll(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;
    virbuild_unroll_loop L;
    bool changed = false;

    if (V->indirect_dispatch && V->indirect_dispatch != VIRBUILD_BLOCK_NONE)
        return false;
    L.vectorizing = e->unit->options->optimize.vectorize;
    bool blocks_added = false;
    /* inner loops come later in the order: a loop whose inner one is gone may then qualify */
    for (uint32_t i = V->block_order_count; i-- > 0;)
        if (V->blocks[V->block_order[i]].is_reachable &&
            virbuild_unroll_find(V, &L, V->block_order[i])) {
            virbuild_unroll_apply(e, &L);
            changed = true;
            blocks_added |= L.side_exit_count != 0;
        }
    if (!changed)
        return false;
    if (blocks_added) {
        virbuild_block_order_compute(e);
        return true;
    }
    uint32_t n = 0;

    for (auto entry : V->block_order_range())
        if (V->blocks[entry].is_reachable)
            V->block_order[n++] = entry;
    V->block_order_count = n;
    return true;
}
