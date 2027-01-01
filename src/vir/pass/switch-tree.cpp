/*
 * switch-tree: a switch that no one jump table does is a search over the parts of it that one does (LLVM's
 * SwitchLowering).
 *
 *     switch v, D [1..7 by table, 100, 5000, 9001..9090 by table]
 *  =>     brif (v ult 5000), L, R
 *     L:  brif (v ult 100), T, M        T: switch v, D [1..7]     M: brif (v eq 100), ..., D
 *     R:  brif (v ult 9001), ...
 *
 * Neighbouring cases that go to one block are one case, and those that go where the others go are none.
 * The cases are parted from the lowest on, each part as long as a table does (switch_is_dense); then the
 * parts are halved by their cases until one table is left or a few single cases, which the lowering
 * compares one after another.  What the compares on the way have said of the selector is not asked
 * again: a case that is all that is left is a jump.
 *
 * Without it a switch is a table or a compare for each case.  V8's JSObject::GetHeaderSize, 100 instance
 * types in four groups, was 300 compares.
 *
 * Behind every pass that reads a switch, for all targets.
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

#include "common/scoped-cleanup.h"
#include "common/vector.h"
#include <algorithm>
#include <array>

namespace vir
{

namespace
{

/* so many cases are compared in a row */
constexpr uint32_t ROW_MAX = 3;
/* switch_is_dense's: the widest table, and what a range counts */
constexpr uint64_t TABLE_SPAN_MAX = 4096;
constexpr uint64_t RANGE_COUNT_MAX = 64;
constexpr uint32_t TABLE_CASES_MIN = 6; /* where the target does not say */
constexpr uint16_t ConditionEq = 0, ConditionUlt = 6, ConditionUle = 7;

/* cases [first, end) that one table does, or one case */
struct Part {
    uint32_t first = 0, end = 0;
};

struct Tree {
    vir::Editor &ed;
    uint32_t at, selector, otherwise;
    vir::Type type;
    uint32_t table_cases_min;
    common::Owned<common::vector<vir::SwitchCase>> cases;
    common::Owned<common::vector<Part>> parts;

    void cases_read();
    uint32_t table_end(uint32_t first) const;
    void parts_find();
    /* the parts [first, end) in the open block, where low <= v <= high */
    void emit(uint32_t first, uint32_t end, uint64_t low, uint64_t high);

    void leaf(uint32_t first, uint32_t end, uint64_t low, uint64_t high);
    void branch(uint16_t condition, uint64_t value, uint32_t yes, uint32_t no);
};

/* the cases of the switch, those that say the same joined */
void Tree::cases_read()
{
    const vir::Insn in = ed.f->insns[at];
    const uint32_t count = vir::switch_count(ed.f, &in);

    for (uint32_t k = 0; k < count; k++) {
        const vir::SwitchCase one = vir::switch_case_get(ed.f, &in, k);
        if (one.block == otherwise)
            continue;
        if (!cases.empty() && cases.back().block == one.block &&
            cases.back().hi + 1 == one.lo)
            cases.back().hi = one.hi;
        else
            cases.push_back(one);
    }
}

/* the end of the longest table that starts with case `first` */
uint32_t Tree::table_end(uint32_t first) const
{
    uint64_t covered = 0;
    uint32_t end = first + 1;

    for (uint32_t k = first; k < cases.size(); k++) {
        const uint64_t span = cases[k].hi - cases[first].lo;
        if (span >= TABLE_SPAN_MAX)
            break;
        covered += std::min(cases[k].hi - cases[k].lo + 1, RANGE_COUNT_MAX);
        if (k + 1 - first >= table_cases_min && span + 1 <= 4 * covered)
            end = k + 1;
    }
    return end;
}

void Tree::parts_find()
{
    for (uint32_t first = 0; first < cases.size();) {
        const uint32_t end = table_end(first);
        parts.push_back({.first = first, .end = end});
        first = end;
    }
}

void Tree::branch(uint16_t condition, uint64_t value, uint32_t yes, uint32_t no)
{
    vir::Insn constant = {
        .op = vir::Op::Iconst, .type = type, .b = static_cast<uint32_t>(value)};
    if (type == vir::Type::I64)
        constant.c = static_cast<uint32_t>(value >> 32);
    const uint32_t against = ed.insert(constant, at);
    const uint32_t test = ed.insert({.op = vir::Op::Icmp,
                                     .type = vir::Type::I32,
                                     .flags = condition,
                                     .a = selector,
                                     .b = against},
                                    at);
    ed.insert({.op = vir::Op::Brif,
               .type = vir::Type::Void,
               .a = test,
               .b = yes,
               .c = no},
              at);
}

/* a table, or a few cases */
void Tree::leaf(uint32_t first, uint32_t end, uint64_t low, uint64_t high)
{
    const vir::SwitchCase one = cases[first];
    if (end - first == 1 && one.lo <= low && one.hi >= high) {
        ed.insert({.op = vir::Op::Br, .type = vir::Type::Void, .a = one.block},
                  at);
        return;
    }
    if (end - first == 1 && one.lo == one.hi) {
        branch(ConditionEq, one.lo, one.block, otherwise);
        return;
    }
    if (end - first == 1 && one.lo <= low) {
        branch(ConditionUle, one.hi, one.block, otherwise);
        return;
    }
    if (end - first == 1 && one.hi >= high) {
        branch(ConditionUlt, one.lo, otherwise, one.block);
        return;
    }
    common::Owned<common::vector<uint32_t>> words;
    words.push_back(end - first);
    for (uint32_t k = first; k < end; k++) {
        const std::array<uint64_t, 2> bounds = {cases[k].lo, cases[k].hi};
        for (const uint64_t bound : bounds) {
            words.push_back(static_cast<uint32_t>(bound));
            if (type == vir::Type::I64)
                words.push_back(static_cast<uint32_t>(bound >> 32));
        }
        words.push_back(cases[k].block);
    }
    ed.insert({.op = vir::Op::Switch,
               .type = vir::Type::Void,
               .a = selector,
               .b = otherwise,
               .c = vir::extra_add(ed.f, words.data(), words.size())},
              at);
}

void Tree::emit(uint32_t first, uint32_t end, uint64_t low, uint64_t high)
{
    const uint32_t from = parts[first].first, to = parts[end - 1].end;

    if (end - first == 1 || to - from <= ROW_MAX) {
        leaf(from, to, low, high);
        return;
    }
    /* as many cases on each side as the parts allow */
    uint32_t middle = first + 1;
    while (middle + 1 < end && 2 * (parts[middle].first - from) < to - from)
        middle++;
    const uint64_t pivot = cases[parts[middle].first].lo;
    vir::Function *f = ed.f;
    branch(ConditionUlt, pivot, 0, 0);
    const uint32_t out = f->insn_count - 1;
    const uint32_t left = ed.block_add(0);
    f->insns[out].b = left;
    emit(first, middle, low, pivot - 1);
    const uint32_t right = ed.block_add(0);
    f->insns[out].c = right;
    emit(middle, end, pivot, high);
}

} // namespace

bool switch_tree_run(vir::Function *f, vir::PassContext *ctx)
{
    const uint32_t count = f->block_count;
    bool has_switch = false;

    for (uint32_t b = 0; b < count && !has_switch; b++) {
        const uint32_t t = vir::block_terminator(f, b);

        has_switch = t && f->insns[t].op == vir::Op::Switch;
    }
    if (!has_switch)
        return false;

    uint32_t table_cases_min = TABLE_CASES_MIN;
    if (ctx->table_cases_min)
        table_cases_min = ctx->table_cases_min;
    /* (then no part is a table, and none is left that the lowerings make one:
       they want more cases than are compared in a row) */
    if (ctx->no_jump_tables)
        table_cases_min = UINT32_MAX;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < count; b++) {
        const uint32_t t = vir::block_terminator(f, b);
        if (!t || f->insns[t].op != vir::Op::Switch)
            continue;
        const vir::Insn in = f->insns[t];
        Tree tree{.ed = ed,
                  .at = t,
                  .selector = in.a,
                  .otherwise = in.b,
                  .type = f->insns[in.a].type,
                  .table_cases_min = table_cases_min,
                  .cases = {},
                  .parts = {}};
        tree.cases_read();
        tree.parts_find();
        const uint32_t kept = tree.cases.size();
        const bool wraps = !ctx->no_jump_tables &&
                           vir::switch_is_dense(f, &in, nullptr, nullptr);
        /* (a table across zero is one, and a few cases stay as they are) */
        if (kept && !wraps &&
            (tree.parts.size() > 1 || kept < vir::switch_count(f, &in)) &&
            vir::switch_count(f, &in) > ROW_MAX) {
            uint64_t high = UINT32_MAX;
            if (tree.type == vir::Type::I64)
                high = UINT64_MAX;
            const vir::Block block = f->blocks[b];
            ed.block_restart(b);
            for (uint32_t v = block.first; v < t; v++)
                ed.copy(v);
            tree.emit(0, tree.parts.size(), 0, high);
        }
    }
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    if (!ed.finish())
        return false;
    vir::blocks_reverse_postorder(f);
    return true;
}

} // namespace vir
