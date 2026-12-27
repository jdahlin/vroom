/*
 * loop-pairs (from -O2; x86-64): two floats that a loop carries round and computes alike are two
 * lanes of one vector.
 *
 *   b1(v1:f32 l, v2:f32 t):                   b1(v1:f32x4 lt):
 *     ...                                       ...
 *     v3 = load.4 p                             v3:f64 = load.8 p
 *     v4 = fmin v1, v3                =>        v4:f32x4 = fmin v1, v3 (two lanes)
 *     v5 = load.4 p+4                           br b1(v4)
 *     v6 = fmin v2, v5                        b2:
 *     br b1(v4, v6)                             l = vextract v4, 0; t = vextract v4, 1
 *
 * The bounds of points, Skia's most used loop: smaller, larger and product of every x and y, with
 * a select that skips a NaN (fminf).  float-pairs starts from two stores and stays in a block; here
 * the pair is assumed for two parameters of the header and holds when what the latch passes for
 * them is one computation of
 *   - two parameters that are such a pair,
 *   - floats side by side in memory that nothing writes in between, or the halves of 8 bytes loaded,
 *   - two constants, or two values from outside the loop, put together in front of it, and
 *   - operations and selects of these, all in the latch.
 * Every use of the two in the loop goes with the pair, so nothing is taken out of a vector in it,
 * and all pairs together have to be fewer instructions than the floats.  Behind the loop the lanes
 * are taken out once, in the one block that it leaves to.
 *
 * As LLVM's SLP vectorizer, from its phi seeds, for two floats.
 */
#include <array>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "accessed-bytes.h"
#include "halves.h"
#include "natural-loop.h"

namespace vir
{

namespace
{

constexpr uint32_t LOOP_PARAMETERS_MAX = 32, LOOP_NODES_MAX = 64,
                   LOOP_DEPTH_MAX = 16, LOOP_ROUNDS_MAX = 16;

enum class NodeKind : uint8_t {
    Parameter, /* the pair number `a` */
    Load,
    Halves, /* of the i64 a */
    Outside,
    Operation, /* of the nodes a and b */
    Select     /* `condition` of a and b ? c : d */
};

/* the values x and y as lanes 0 and 1 */
struct Node {
    uint32_t x = 0, y = 0;
    NodeKind kind = NodeKind::Outside;
    uint32_t a = 0, b = 0, c = 0, d = 0;
    uint32_t made = 0; /* the vector */
    uint32_t mask =
        0; /* a select's: the node that made the same compare, or itself */
    uint32_t lanes = 0; /* ... and the compare's */
};

/* two parameters of the header by their numbers, and the node of what the latch passes */
struct Carried {
    uint32_t low = 0, high = 0, next = 0;
    uint32_t parameter = 0; /* the vector's */
};

struct LoopPairs {
    vir::Function *f = nullptr;
    const LoopFinder *finder = nullptr;
    const uint32_t *uses = nullptr;
    const uint8_t *escaped = nullptr;
    uint32_t *goes = nullptr; /* per value: 1, it is computed in a pair */
    uint32_t header = 0, before = 0, latch = 0, exit = VIR_BLOCK_NONE;
    uint32_t parameter_count = 0; /* the header's */
    std::array<Node, LOOP_NODES_MAX> nodes;
    uint32_t node_count = 0;
    std::array<Carried, LOOP_PARAMETERS_MAX / 2> pairs;
    uint32_t pair_count = 0;

    bool in_latch(uint32_t v) const
    {
        const vir::Block &k = f->blocks[latch];

        return v >= k.first + k.parameter_count && v < k.first + k.insn_count;
    }
    bool in_loop(uint32_t v) const
    {
        for (uint32_t b = 0; b < f->block_count; b++) {
            const vir::Block &k = f->blocks[b];

            if (v >= k.first && v < k.first + k.insn_count)
                return finder->in_loop[b] == finder->stamp;
        }
        return false; /* (a constant) */
    }
    /* nothing writes `bytes` from value v to the end of the latch */
    bool is_quiet(uint32_t v, const Bytes &bytes) const
    {
        for (uint32_t i = v + 1; i < vir::block_terminator(f, latch); i++) {
            const vir::Insn &in = f->insns[i];

            if (vir::alias::may_write(in.op) &&
                (in.op != vir::Op::Store ||
                 may_overlap(accessed_bytes(f, in, escaped), bytes)))
                return false;
        }
        return true;
    }
    bool loads_pair(uint32_t x, uint32_t y) const
    {
        const vir::Insn &p = f->insns[x], &q = f->insns[y];

        if ((p.flags | q.flags) & vir::VirInsnFlagVol)
            return false;
        Bytes bytes = accessed_bytes(f, p, escaped);
        const Bytes second = accessed_bytes(f, q, escaped);
        if (bytes.root != second.root ||
            bytes.is_private != second.is_private ||
            static_cast<uint64_t>(second.offset) -
                    static_cast<uint64_t>(bytes.offset) !=
                4)
            return false;
        bytes.size = 8;
        return is_quiet(std::min(x, y), bytes);
    }
    /* the i64 whose low (or high) half the float v is, or 0 */
    uint32_t half_of(uint32_t v, bool high) const
    {
        const vir::Insn &cast = f->insns[v];

        if (cast.op != vir::Op::Bitcast || cast.type != vir::Type::F32)
            return 0;
        const vir::Insn &part = f->insns[cast.a];
        if (part.op != vir::Op::Trunc || part.type != vir::Type::I32 ||
            f->insns[part.a].type != vir::Type::I64)
            return 0;
        if (!high)
            return part.a;
        const vir::Insn &shift = f->insns[part.a];
        int64_t k = 0;
        if (shift.op != vir::Op::Lshr ||
            !vir::alias::integer_constant(f, shift.b, &k) || k != 32)
            return 0;
        return shift.a;
    }
    static bool is_operation(vir::Op op)
    {
        return op == vir::Op::Fadd || op == vir::Op::Fsub ||
               op == vir::Op::Fmul || op == vir::Op::Fmin ||
               op == vir::Op::Fmax || is_unary(op);
    }
    static bool is_unary(vir::Op op)
    {
        return op == vir::Op::Fneg || op == vir::Op::Fabs;
    }
    uint32_t node(uint32_t x, uint32_t y, uint32_t depth);
    bool node_fill(Node *n, uint32_t depth);
    bool pair_assume(uint32_t low, uint32_t high);
    bool pays();
    bool find(uint32_t h);
};

/* the node of x and y, NODES_MAX when they are not computed alike */
uint32_t LoopPairs::node(uint32_t x, uint32_t y, uint32_t depth)
{
    for (uint32_t i = 0; i < node_count; i++)
        if (nodes[i].x == x && nodes[i].y == y)
            return i;
    Node n = {.x = x, .y = y};
    if (depth == LOOP_DEPTH_MAX || f->insns[x].type != vir::Type::F32 ||
        f->insns[y].type != vir::Type::F32 || !node_fill(&n, depth) ||
        node_count == LOOP_NODES_MAX)
        return LOOP_NODES_MAX;
    nodes[node_count] = n; /* (behind its operands) */
    return node_count++;
}

bool LoopPairs::node_fill(Node *n, uint32_t depth)
{
    const uint32_t first = f->blocks[header].first;
    const vir::Insn &p = f->insns[n->x], &q = f->insns[n->y];

    for (uint32_t i = 0; i < pair_count; i++)
        if (n->x == first + pairs[i].low && n->y == first + pairs[i].high) {
            n->kind = NodeKind::Parameter;
            n->a = i;
            return true;
        }
    if (!in_latch(n->x) || !in_latch(n->y))
        return !in_loop(n->x) && !in_loop(n->y);
    if (n->x == n->y || p.op != q.op || p.flags != q.flags)
        return false;
    if (p.op == vir::Op::Load) {
        n->kind = NodeKind::Load;
        return loads_pair(n->x, n->y);
    }
    const uint32_t whole = half_of(n->x, false);
    if (whole && whole == half_of(n->y, true)) {
        n->kind = NodeKind::Halves;
        n->a = whole;
        return true;
    }
    if (is_operation(p.op)) {
        n->kind = NodeKind::Operation;
        n->a = node(p.a, q.a, depth + 1);
        if (!is_unary(p.op) && n->a != LOOP_NODES_MAX)
            n->b = node(p.b, q.b, depth + 1);
        return n->a != LOOP_NODES_MAX && n->b != LOOP_NODES_MAX;
    }
    if (p.op != vir::Op::Select)
        return false;
    const vir::Insn &c = f->insns[p.a], &e = f->insns[q.a];
    if (c.op != vir::Op::Fcmp || e.op != vir::Op::Fcmp || c.flags != e.flags ||
        !in_latch(p.a) || !in_latch(q.a))
        return false;
    n->kind = NodeKind::Select;
    const std::array<std::array<uint32_t, 2>, 4> operands = {
        {{c.a, e.a}, {c.b, e.b}, {p.b, q.b}, {p.c, q.c}}};
    std::array<uint32_t, 4> made = {};
    for (uint32_t i = 0; i < made.size(); i++) {
        made[i] = node(operands[i][0], operands[i][1], depth + 1);
        if (made[i] == LOOP_NODES_MAX)
            return false;
    }
    n->a = made[0], n->b = made[1], n->c = made[2], n->d = made[3];
    n->mask = node_count;
    for (uint32_t i = node_count; i-- > 0;)
        if (nodes[i].kind == NodeKind::Select && nodes[i].a == n->a &&
            nodes[i].b == n->b &&
            f->insns[f->insns[nodes[i].x].a].flags == c.flags)
            n->mask = i;
    return true;
}

/* the header's parameters low and high as a pair, when what the latch passes for them is one */
bool LoopPairs::pair_assume(uint32_t low, uint32_t high)
{
    const vir::Insn &branch = f->insns[vir::block_terminator(f, latch)];
    const uint32_t first = f->blocks[header].first, nodes_before = node_count;

    pairs[pair_count++] = {.low = low, .high = high};
    const uint32_t x = f->extra[branch.c + low], y = f->extra[branch.c + high];
    const uint32_t n = node(x, y, 0);
    /* (what the loop does not change is no pair by itself) */
    if (n != LOOP_NODES_MAX && x != first + low && y != first + high &&
        nodes[n].kind != NodeKind::Outside) {
        pairs[pair_count - 1].next = n;
        return true;
    }
    pair_count--;
    node_count = nodes_before;
    return false;
}

/* every use in the loop of what the pairs carry goes with them, and the vectors are fewer than
   the instructions that go */
bool LoopPairs::pays()
{
    const vir::Block &k = f->blocks[latch], &h = f->blocks[header];
    const uint32_t end = vir::block_terminator(f, latch);
    const vir::Insn &branch = f->insns[end];

    memset(goes, 0, size_t{f->insn_count} * sizeof *goes);
    uint32_t vectors = 0;
    for (uint32_t i = 0; i < node_count; i++) {
        const Node &n = nodes[i];

        if (n.kind == NodeKind::Parameter || n.kind == NodeKind::Outside)
            continue;
        vectors++;
        if (n.kind == NodeKind::Select) /* (cmpps once; andps, andnps, orps) */
            vectors += 2 + (n.mask == i);
        goes[n.x] = goes[n.y] = 1;
        for (const uint32_t v : {n.x, n.y}) {
            const vir::Insn &in = f->insns[v];
            if (n.kind == NodeKind::Select)
                goes[in.a] = 1;
            if (n.kind == NodeKind::Halves) {
                goes[in.a] = 1;
                goes[f->insns[in.a].a] = 1;
            }
        }
        /* (loaded as two floats instead; else the number stays) */
        if (n.kind == NodeKind::Halves)
            goes[n.a] =
                f->insns[n.a].op == vir::Op::Load && in_latch(n.a) &&
                !(f->insns[n.a].flags & vir::VirInsnFlagVol) &&
                is_quiet(n.a, accessed_bytes(f, f->insns[n.a], escaped));
    }
    /* what something else reads stays, and with it what it reads: from the last on */
    common::AutoFree left = static_cast<uint32_t *>(
        malloc(size_t{f->insn_count} * sizeof(uint32_t)));
    if (!left)
        return false;
    memcpy(left, uses, size_t{f->insn_count} * sizeof(uint32_t));
    for (uint32_t i = 0; i < pair_count; i++) {
        left[f->extra[branch.c + pairs[i].low]]--;
        left[f->extra[branch.c + pairs[i].high]]--;
    }
    uint32_t scalars = 0;
    for (uint32_t v = end; v-- > k.first + k.parameter_count;) {
        if (!goes[v])
            continue;
        goes[v] = !left[v];
        if (!goes[v])
            continue;
        const vir::Insn &in = f->insns[v];
        /* (a load that its one reader takes from memory; a select of floats is a branch and
           a move) */
        scalars += in.op != vir::Op::Load || uses[v] != 1;
        scalars += in.op == vir::Op::Select;
        vir::OperandIterator it = {};
        vir::operand_iterator_init(&it, f, &f->insns[v], false);
        while (const uint32_t *o = vir::operand_iterator_next(&it))
            left[*o]--;
    }
    if (scalars <= vectors)
        return false;
    /* the parameters: what is left of their uses is behind the loop, where the exit can take the
       lanes out */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        const bool inside = finder->in_loop[b] == finder->stamp;

        if (!inside && exit != VIR_BLOCK_NONE && finder->dominates(exit, b))
            continue;
        for (uint32_t v = block.first + block.parameter_count;
             v < block.first + block.insn_count; v++) {
            vir::OperandIterator it = {};

            if (goes[v])
                continue;
            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            uint32_t at = 0;
            while (const uint32_t *o = vir::operand_iterator_next(&it)) {
                const bool passed = v == end && at < h.parameter_count;
                for (uint32_t i = 0; i < pair_count; i++) {
                    const bool is_its_own =
                        passed && (at == pairs[i].low || at == pairs[i].high);
                    if (!is_its_own && (*o == h.first + pairs[i].low ||
                                        *o == h.first + pairs[i].high))
                        return false;
                }
                at++;
            }
        }
    }
    return true;
}

/* the loop of header h and its pairs */
bool LoopPairs::find(uint32_t h)
{
    const vir::Block &k = f->blocks[h];

    header = h;
    parameter_count = k.parameter_count;
    pair_count = node_count = 0;
    latch = exit = VIR_BLOCK_NONE;
    uint32_t inside = 0;
    for (uint32_t i = 0; i < k.predecessor_count; i++) {
        const uint32_t p = f->extra[k.predecessor_first + i];

        if (finder->in_loop[p] == finder->stamp) {
            latch = p;
            inside++;
        }
    }
    if (inside != 1 || latch == h || k.parameter_count > LOOP_PARAMETERS_MAX ||
        f->insns[vir::block_terminator(f, latch)].op != vir::Op::Br)
        return false;
    /* the block it leaves to, when that is one, entered from the loop alone */
    uint32_t leaves = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &out = f->blocks[b];
        uint32_t from = 0;

        if (finder->in_loop[b] == finder->stamp)
            continue;
        for (uint32_t i = 0; i < out.predecessor_count; i++)
            from += finder->in_loop[f->extra[out.predecessor_first + i]] ==
                    finder->stamp;
        if (!from)
            continue;
        leaves++;
        if (from == out.predecessor_count &&
            !(out.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            exit = b;
    }
    if (leaves != 1)
        exit = VIR_BLOCK_NONE;
    std::array<bool, LOOP_PARAMETERS_MAX> paired = {};
    for (uint32_t i = 0; i < k.parameter_count; i++)
        for (uint32_t j = i + 1; j < k.parameter_count && !paired[i]; j++) {
            if (f->insns[k.first + i].type != vir::Type::F32 ||
                f->insns[k.first + j].type != vir::Type::F32 || paired[j])
                continue;
            if (pair_assume(i, j) || pair_assume(j, i))
                paired[i] = paired[j] = true;
        }
    return pair_count && pays();
}

struct PairMaker {
    LoopPairs &loop;
    HalfBuilder make;

    /* 8 bytes as the lower lanes, the upper ones 0: what a load of 8 bytes leaves there */
    uint32_t lanes(uint32_t both) const
    {
        const uint32_t twice = make.insn(vir::Op::Vsplat, vir::Type::F64x2,
                                         make.as(both, vir::Type::F64), 0, 0);
        if (is_constant(make.ed->f->insns[both]))
            return make.as(twice, vir::Type::F32x4);
        const uint32_t zero =
            make.insn(vir::Op::Fconst, vir::Type::F64, 0, 0, 0);
        return make.as(
            make.insn(vir::Op::Vinsert, vir::Type::F64x2, twice, zero, 1),
            vir::Type::F32x4);
    }
    uint32_t together(uint32_t x, uint32_t y) const
    {
        return lanes(make.pair(x, y, vir::Type::F64));
    }
    uint32_t loaded(const vir::Insn &from) const
    {
        uint32_t alignment = VIR_INSN_FLAG_ALIGN_LOG2(from.flags);
        if (!alignment)
            alignment = 2;
        return lanes(make.insn(vir::Op::Load, vir::Type::F64,
                               make.ed->resolve(from.a), 0, 0,
                               static_cast<uint16_t>(3u | alignment << 4)));
    }
    void node_make(Node *n) const;
    /* the block's `br` to the header, with the pairs (made by the nodes, or put together from what
       it passed) behind the other arguments */
    void branch_make(const vir::Insn &branch, bool is_latch) const;
};

void PairMaker::node_make(Node *n) const
{
    const vir::Function *f = loop.f;
    const vir::Insn x = f->insns[n->x];

    switch (n->kind) {
    case NodeKind::Parameter:
        n->made = loop.pairs[n->a].parameter;
        return;
    case NodeKind::Outside: /* (made in front of the loop) */
        return;
    case NodeKind::Load:
        n->made = loaded(x);
        return;
    case NodeKind::Halves:
        if (loop.goes[n->a])
            n->made = loaded(f->insns[n->a]);
        else
            n->made = lanes(make.ed->resolve(n->a));
        return;
    case NodeKind::Operation: {
        uint32_t b = 0;
        if (!LoopPairs::is_unary(x.op))
            b = loop.nodes[n->b].made;
        n->made = make.insn(x.op, vir::Type::F32x4, loop.nodes[n->a].made, b, 0,
                            x.flags);
        return;
    }
    case NodeKind::Select:
        break;
    }
    Node *first = &loop.nodes[n->mask];
    if (first == n)
        n->lanes =
            make.insn(vir::Op::Vfcmp, vir::Type::I32x4, loop.nodes[n->a].made,
                      loop.nodes[n->b].made, 0, f->insns[x.a].flags);
    n->made = make.insn(vir::Op::Vbitsel, vir::Type::F32x4, first->lanes,
                        loop.nodes[n->c].made, loop.nodes[n->d].made);
}

void PairMaker::branch_make(const vir::Insn &branch, bool is_latch) const
{
    vir::Function *f = loop.f;
    std::array<uint32_t, LOOP_PARAMETERS_MAX> passed = {};
    uint32_t count = 0;

    for (uint32_t i = 0; i < loop.parameter_count; i++) {
        bool stays = true;
        for (uint32_t j = 0; j < loop.pair_count; j++)
            stays = stays && i != loop.pairs[j].low && i != loop.pairs[j].high;
        if (stays)
            passed[count++] = make.ed->resolve(f->extra[branch.c + i]);
    }
    for (uint32_t j = 0; j < loop.pair_count; j++) {
        const Carried &pair = loop.pairs[j];

        if (is_latch) {
            passed[count++] = loop.nodes[pair.next].made;
            continue;
        }
        const uint32_t x = f->extra[branch.c + pair.low],
                       y = f->extra[branch.c + pair.high];
        uint32_t v = 0;
        for (uint32_t i = 0; i < j; i++) /* (the smallest and the largest) */
            if (f->extra[branch.c + loop.pairs[i].low] == x &&
                f->extra[branch.c + loop.pairs[i].high] == y)
                v = passed[count - j + i];
        if (!v)
            v = together(make.ed->resolve(x), make.ed->resolve(y));
        passed[count++] = v;
    }
    vir::Insn again = branch;
    again.c = vir::extra_add(f, passed.data(), count);
    make.insn(again.op, again.type, again.a, again.b, again.c, again.flags);
}

bool pairs_make(LoopPairs &loop, vir::PassContext *ctx)
{
    vir::Function *f = loop.f;
    vir::Editor ed(f);
    const vir::Block header = f->blocks[loop.header];
    const vir::Block before = f->blocks[loop.before];
    const vir::Block latch = f->blocks[loop.latch];
    const uint32_t enter = vir::block_terminator(f, loop.before),
                   again = vir::block_terminator(f, loop.latch);

    /* the parameters' variables have no value of their own any more, nor what they become */
    for (auto &record : common::vspan(f->debug_values, f->debug_value_count)) {
        bool gone = record.value && loop.goes[record.value];
        for (uint32_t i = 0; i < loop.pair_count; i++)
            gone = gone || record.value == header.first + loop.pairs[i].low ||
                   record.value == header.first + loop.pairs[i].high;
        if (gone)
            record.value = 0;
    }

    ed.block_restart(loop.before);
    for (uint32_t v = before.first; v < enter; v++)
        ed.copy(v);
    const PairMaker front = {.loop = loop, .make = {.ed = &ed, .at = enter}};
    for (uint32_t i = 0; i < loop.node_count; i++) {
        Node &n = loop.nodes[i];
        if (n.kind == NodeKind::Outside)
            n.made = front.together(ed.resolve(n.x), ed.resolve(n.y));
    }
    const vir::Insn entering = f->insns[enter];
    front.branch_make(entering, false);

    std::array<uint32_t, LOOP_PARAMETERS_MAX> old_parameter = {};
    for (uint32_t j = 0; j < loop.pair_count; j++) {
        old_parameter[2 * j] = header.first + loop.pairs[j].low;
        old_parameter[2 * j + 1] = header.first + loop.pairs[j].high;
    }
    ed.block_restart(loop.header);
    for (uint32_t v = header.first; v < header.first + header.insn_count; v++) {
        if (v == header.first + header.parameter_count)
            for (uint32_t j = 0; j < loop.pair_count; j++)
                loop.pairs[j].parameter = ed.insert(
                    vir::Insn{.op = vir::Op::Bparam, .type = vir::Type::F32x4},
                    old_parameter[2 * j]);
        bool stays = true;
        for (uint32_t j = 0; j < 2 * loop.pair_count; j++)
            stays = stays && v != old_parameter[j];
        if (stays)
            ed.copy(v);
    }

    /* (made where the last of the floats was, in front of the step of an address that is read.  One
       that stays for another reader counts too: is_quiet looked at what is behind it, and what is
       in front of it may write what it loads) */
    uint32_t last = again;
    while (!loop.goes[last - 1])
        last--;
    for (uint32_t i = 0; i < loop.node_count; i++)
        for (const uint32_t v : {loop.nodes[i].x, loop.nodes[i].y})
            if (loop.in_latch(v))
                last = std::max(last, v + 1);
    ed.block_restart(loop.latch);
    const PairMaker round = {.loop = loop, .make = {.ed = &ed, .at = again}};
    for (uint32_t v = latch.first; v < again; v++) {
        if (v == last)
            for (uint32_t i = 0; i < loop.node_count; i++)
                round.node_make(&loop.nodes[i]);
        if (!loop.goes[v])
            ed.copy(v);
    }
    if (last == again)
        for (uint32_t i = 0; i < loop.node_count; i++)
            round.node_make(&loop.nodes[i]);
    const vir::Insn closing = f->insns[again];
    round.branch_make(closing, true);

    if (loop.exit != VIR_BLOCK_NONE) {
        const vir::Block out = f->blocks[loop.exit];

        ed.block_restart(loop.exit);
        for (uint32_t v = out.first; v < out.first + out.insn_count; v++) {
            if (v == out.first + out.parameter_count)
                for (uint32_t j = 0; j < loop.pair_count; j++)
                    for (uint32_t lane = 0; lane < 2; lane++)
                        ed.replace(
                            old_parameter[2 * j + lane],
                            ed.insert(vir::Insn{.op = vir::Op::Vextract,
                                                .type = vir::Type::F32,
                                                .a = loop.pairs[j].parameter,
                                                .b = lane},
                                      v));
            ed.copy(v);
        }
    }
    ctx->changes += loop.pair_count;
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace

bool loop_pairs_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    if (f->flags & vir::VirFunctionFlagFenv || ctx->aligned_accesses)
        return false;
    for (uint32_t round = 0; round < LOOP_ROUNDS_MAX; round++) {
        if (!vir::cfg_build(f) || !vir::dominators_build(f))
            break;
        common::AutoFree in_loop = static_cast<uint32_t *>(
            calloc(size_t{f->block_count} * 2, sizeof(uint32_t)));
        common::AutoFree uses = static_cast<uint32_t *>(
            calloc(size_t{f->insn_count} * 2, sizeof(uint32_t)));
        if (!in_loop || !uses)
            break;
        for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                uses[*o]++;
        }
        LoopFinder finder = {
            .f = f, .in_loop = in_loop, .queue = in_loop + f->block_count};
        LoopPairs loop = {.f = f,
                          .finder = &finder,
                          .uses = uses,
                          .escaped = vir::alias::slots_escaping(f),
                          .goes = uses + f->insn_count};
        bool found = false;
        for (uint32_t h = f->block_count; h-- > 1 && !found;)
            found = finder.find(h, &loop.before) && loop.find(h);
        if (!found || !pairs_make(loop, ctx))
            break;
        changed = true;
    }
    return changed;
}

} // namespace vir
