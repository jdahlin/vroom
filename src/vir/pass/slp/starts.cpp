/*
 * starts.cpp: the values of a block that a graph starts from.
 */
#include <algorithm>

#include "slp-internal.h"

namespace vir::slp
{

void Slp::start_add(const Lanes &lanes, uint32_t count)
{
    if (start_count < STARTS_MAX)
        starts[start_count++] = {.lanes = lanes, .count = count};
}

/* starts from these stores, when what they store is computed alike */
bool Slp::stores_start(const Lanes &stores, uint32_t count)
{
    Lanes values = {};
    for (uint32_t i = 0; i < count; i++)
        values[i] = f->insns[stores[i]].b;
    uint8_t negated = 0;
    if (!operation_match(values, count, &negated) &&
        vector_of(values, count) == NONE)
        return false;
    start_add(stores, count);
    return true;
}

/* ... from the pairs of floats among them */
void Slp::halves_start(const Lanes &stores, uint32_t count)
{
    if (f->insns[f->insns[stores[0]].b].type != vir::Type::F32)
        return;
    for (uint32_t i = 0; i + 1 < count; i++)
        if ((!aligned_accesses ||
             VIR_INSN_FLAG_ALIGN_LOG2(f->insns[stores[i]].flags) >= 3) &&
            stores_start({stores[i], stores[i + 1]}, 2))
            i++;
}

/* two compares alike of floats, which one instruction reads each */
bool Slp::are_testable(uint32_t x, uint32_t y) const
{
    const vir::Insn &p = f->insns[x], &q = f->insns[y];
    return x != y && p.op == vir::Op::Fcmp && q.op == vir::Op::Fcmp &&
           p.flags == q.flags && uses[x] == 1 && uses[y] == 1 &&
           f->insns[p.a].type == vir::Type::F32 &&
           f->insns[q.a].type == vir::Type::F32;
}

/* what joins two compares is their `or`, else it is their `and` */
bool Slp::is_any(uint32_t joined) const
{
    const vir::Insn &in = f->insns[joined];
    return in.op == vir::Op::Or ||
           (in.op == vir::Op::Select && is_constant(in.b));
}

/* v joins two such compares: x & y, x | y, x ? y : 0, x ? 1 : y */
void Slp::test_start(uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    uint32_t second = in.b;

    if (in.type != vir::Type::I32)
        return;
    if (in.op == vir::Op::Select) {
        uint32_t constant = in.c;
        uint64_t k = 0;
        if (is_any(v))
            constant = in.b, second = in.c;
        if (!address_integer(f, constant, &k) || k != uint64_t{is_any(v)})
            return;
    } else if (in.op != vir::Op::And && in.op != vir::Op::Or) {
        return;
    }
    if (are_testable(in.a, second) && in_region(in.a) && in_region(second))
        start_add({in.a, second, v}, 3);
}

/* the block an empty one without parameters leads on to, else b itself */
static uint32_t led_on(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const vir::Insn &out = f->insns[vir::block_terminator(f, b)];

    if (k.insn_count == 1 && out.op == vir::Op::Br &&
        !f->blocks[out.a].parameter_count)
        return out.a;
    return b;
}

/* `jump` passes the compare once, and the block `away`, a jump to the same place, passes the
   constant `known` there and otherwise the same */
static bool value_passed(const vir::Function *f, uint32_t jump,
                         uint32_t compare, uint32_t away, uint64_t known)
{
    const vir::Insn &in = f->insns[jump];
    const vir::Insn &out = f->insns[vir::block_terminator(f, away)];

    if (f->blocks[away].insn_count != 1 || out.op != vir::Op::Br ||
        out.a != in.a || f->blocks[in.a].parameter_count > PARAMETERS_MAX)
        return false;
    for (uint32_t i = 0; i < f->blocks[in.a].parameter_count; i++) {
        const uint32_t x = f->extra[in.c + i], y = f->extra[out.c + i];
        uint64_t k = 0;
        if (x == compare) {
            if (!address_integer(f, y, &k) || k != known)
                return false;
        } else if (x != y) {
            return false;
        }
    }
    return true;
}

/* the block ends in a branch on the first of two such compares */
void Slp::chain_start()
{
    const vir::Insn &out = f->insns[end];

    if (end != vir::block_terminator(f, block) || out.op != vir::Op::Brif ||
        !in_region(out.a))
        return;
    /* (`x || y`: the second compare is on the way where the first does not hold) */
    for (const bool any : {false, true}) {
        uint32_t next = out.b, away = out.c;
        if (any)
            std::swap(next, away);
        const vir::Block &n = f->blocks[next];
        if (n.predecessor_count != 1 || n.insn_count != 2 ||
            (n.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)) ||
            !are_testable(out.a, n.first))
            continue;
        const vir::Insn &branch = f->insns[n.first + 1];
        chain = {.first = out.a, .second = n.first, .any = any};
        if (branch.op == vir::Op::Brif && branch.a == n.first) {
            chain.to = branch.b, chain.other = branch.c;
            if (any)
                std::swap(chain.to, chain.other);
            if (led_on(f, away) != led_on(f, chain.other))
                continue;
        } else if (branch.op == vir::Op::Br &&
                   value_passed(f, n.first + 1, n.first, away, any)) {
            chain.jump = n.first + 1;
        } else {
            continue;
        }
        start_add({out.a}, 1);
        return;
    }
}

/* v is the lower 8 bytes of two floats that were put together for it (HalfBuilder::pair) */
void Slp::join_start(uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    if (in.op != vir::Op::Vextract || in.type != vir::Type::F64 || in.b)
        return;
    const uint32_t cast = in.a;
    if (f->insns[cast].op != vir::Op::Bitcast || uses[cast] != 1)
        return;
    const uint32_t insert = f->insns[cast].a;
    const vir::Insn &joined = f->insns[insert];
    if (joined.op != vir::Op::Vinsert || joined.type != vir::Type::F32x4 ||
        joined.c != 1 || uses[insert] != 1)
        return;
    const uint32_t splat = joined.a;
    if (f->insns[splat].op != vir::Op::Vsplat || uses[splat] != 1 ||
        !in_region(splat) || !in_region(insert) || !in_region(cast))
        return;
    const Lanes values = {f->insns[splat].a, joined.b};
    uint8_t negated = 0;
    if (operation_match(values, 2, &negated) || vector_of(values, 2) != NONE ||
        are_beside(values, 2))
        start_add({splat, insert, cast, v}, 4);
}

/* the sums of integers with terms for two vectors, last first: an addition inside one is none */
void Slp::sums_start()
{
    Terms terms;

    for (uint32_t v = end; v-- > first;) {
        const vir::Insn &in = f->insns[v];
        if (in.op != vir::Op::Add || group(v) != NONE ||
            (in.type != vir::Type::I32 && in.type != vir::Type::I64))
            continue;
        const uint32_t count = terms_find(v, &terms, 0);
        uint32_t loaded = 0;
        for (uint32_t i = 0; i < count; i++)
            loaded += load_of(terms[i]) != NONE;
        if (loaded >= 32 / vir::type_size(in.type))
            start_add({v}, 1);
    }
    std::fill(group_of, group_of + (end - first), NONE);
}

void Slp::starts_find()
{
    start_count = 0;
    /* the stores in the order of their addresses: runs of them side by side */
    std::array<uint32_t, ACCESSES_MAX> stores;
    uint32_t store_count = 0;
    for (uint32_t j = 0; j < access_count; j++)
        if (f->insns[accesses[j].insn].op == vir::Op::Store)
            stores[store_count++] = j;
    std::sort(stores.begin(), stores.begin() + store_count,
              [this](uint32_t x, uint32_t y) {
                  const Bytes &p = accesses[x].bytes, &q = accesses[y].bytes;
                  if (p.is_private != q.is_private)
                      return q.is_private;
                  if (p.root != q.root)
                      return p.root < q.root;
                  if (p.offset != q.offset)
                      return p.offset < q.offset;
                  return x < y;
              });
    Lanes run = {};
    uint32_t found = 0;
    for (uint32_t j = 0; j < store_count; j++) {
        const uint32_t store = accesses[stores[j]].insn;
        const vir::Type lane = f->insns[f->insns[store].b].type;
        if (found && (f->insns[f->insns[run[0]].b].type != lane ||
                      !are_beside({run[found - 1], store}, 2))) {
            halves_start(run, found);
            found = 0;
        }
        if (vector_type(lane) == vir::Type::Void)
            continue;
        if (!found)
            run = {};
        run[found++] = store;
        if (found < 16 / vir::type_size(lane))
            continue;
        if (!stores_start(run, found))
            halves_start(run, found);
        found = 0;
    }
    if (found)
        halves_start(run, found);
    for (uint32_t v = first; v < end; v++) {
        join_start(v);
        test_start(v);
    }
    chain_start();

    sums_start();
    /* two terms added one after the other */
    for (uint32_t v = first; v < end; v++) {
        const vir::Insn &sum = f->insns[v];
        if (sum.type != vir::Type::F64 ||
            (sum.op != vir::Op::Fadd && sum.op != vir::Op::Fsub))
            continue;
        Lanes best = {};
        uint32_t most = 0;
        for (uint32_t side = 0; side < 1u + (sum.op == vir::Op::Fadd); side++) {
            uint32_t before = sum.a, term = sum.b;
            if (side)
                std::swap(before, term);
            const vir::Insn &in = f->insns[before];
            if (!in_region(before) || uses[before] != 1 ||
                (in.op != vir::Op::Fadd && in.op != vir::Op::Fsub))
                continue;
            for (uint32_t k = 0; k < 1u + (in.op == vir::Op::Fadd); k++) {
                uint32_t other = in.b;
                if (k)
                    other = in.a;
                uint8_t negated = 0;
                const Lanes lanes = {other, term};
                if (!in_region(other) || !in_region(term) || uses[other] != 1 ||
                    uses[term] != 1 || group(other) != NONE ||
                    group(term) != NONE ||
                    !operation_match(lanes, 2, &negated) || negated)
                    continue;
                const uint32_t fit = score(other, term, SCORE_DEPTH);
                if (fit > most)
                    most = fit, best = lanes;
            }
        }
        if (!most)
            continue;
        /* (nothing reads the lanes of a sum's terms in their order: the better one) */
        if (score(best[1], best[0], SCORE_DEPTH) > most)
            std::swap(best[0], best[1]);
        start_add(best, 2);
        group_of[best[0] - first] = group_of[best[1] - first] = 0;
    }
    std::fill(group_of, group_of + (end - first), NONE);
}

} // namespace vir::slp
