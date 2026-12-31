/*
 * debug_locations_build (PLAN-debuginfo D5c): where each source variable's value is after
 * register allocation, as runs of one location each.
 *
 * Two steps.  First, which debug value (record) is current for each variable at each block's
 * entry: a forward dataflow over the blocks, where a block's records replace the variable's
 * and the entry is the record every predecessor agrees on (one that disagrees: no value).
 * Second, the allocation checker's own walk (alloc_observe) gives the state of every register
 * and spill slot at three points of each instruction; at each point a variable keeps its
 * location while that location holds its value, and else moves to another that does (a
 * register first, then the value's spill slot) or has none.  A constant or a memory record
 * has one location for as long as the record holds.  Runs end at their block's end; the
 * writer (D5d) joins runs that continue in the next block of the layout.  While a call that saves
 * registers itself (AllocKept) runs, what it saved is in none: a debugger that looks at the function from
 * the one called would read the callee's value there, so the runs in them stop in front of the call and go on behind it.
 *
 * Cost: per block, a look at each variable and each register; per point, only the locations
 * the walk wrote since the last one, and of the variables those whose value left or came to
 * one of them (kept in a list per value).  Only with -g.
 */
#include <algorithm>
#include <utility>
#include "vir-internal.h"
#include "vir/register-allocation.h"
#include "common/fail.h"
#include "common/span.h"

namespace vir
{

namespace
{

inline constexpr uint32_t DEBUG_NO_RECORD = vir::BLOCK_NONE;
inline constexpr uint32_t DEBUG_CONFLICT = vir::BLOCK_NONE - 1;
inline constexpr uint32_t DEBUG_LOCATION_COUNT_REGISTERS = 256;

struct VariableState {
    uint32_t record; /* DEBUG_NO_RECORD: no value */
    uint32_t start;  /* the open run's first point; DEBUG_NO_RECORD none open */
    uint32_t number;
    vir::DebugLocation kind;
    /* the other variables with this one's value (Tracker::holders), DEBUG_NO_RECORD the end */
    uint32_t next, previous;
};

struct Tracker {
    vir::Function *function{};
    const vir::AllocOut *out{};
    uint32_t *symbols{}; /* the variables, sorted */
    uint32_t variable_count{};
    uint32_t
        *entry{}; /* per block, per variable: the current record at its entry */
    VariableState *state{};
    uint32_t block{}, next_record{};
    /* per value, the first variable whose record it is (constants and memory never move,
       and are in no list) */
    uint32_t *holders{};
    common::vector<vir::DebugRun> runs;
};

void *debug_allocate(size_t n)
{
    void *p = calloc(n, 1);

    if (!p)
        common::out_of_memory();
    return p;
}

uint32_t debug_variable_index(const Tracker *t, uint32_t symbol)
{
    const uint32_t *p =
        std::lower_bound(t->symbols, t->symbols + t->variable_count, symbol,
                         [](uint32_t a, uint32_t b) { return a < b; });

    return static_cast<uint32_t>(p - t->symbols);
}

/* the first record at or after instruction q */
uint32_t debug_record_first(const vir::Function *f, uint32_t q)
{
    const vir::DebugValue *p = std::lower_bound(
        f->debug_values, f->debug_values + f->debug_value_count, q,
        [](const vir::DebugValue &d, uint32_t x) { return d.before < x; });

    return static_cast<uint32_t>(p - f->debug_values);
}

/* the records of block b applied to a variable map (the block's exit) */
void debug_block_records_apply(const Tracker *t, uint32_t b, uint32_t *map)
{
    const vir::Function *f = t->function;
    const vir::Block &k = f->blocks[b];
    uint32_t end = k.first + k.insn_count;

    for (uint32_t r = debug_record_first(f, k.first);
         r < f->debug_value_count && f->debug_values[r].before < end; r++)
        map[debug_variable_index(t, f->debug_values[r].variable)] = r;
}

/* two records agree: the same value, or the same constant */
bool debug_records_agree(const vir::Function *f, uint32_t x, uint32_t y)
{
    if (x == y)
        return true;
    if (x >= DEBUG_CONFLICT || y >= DEBUG_CONFLICT)
        return false;
    const vir::DebugValue &a = f->debug_values[x];
    const vir::DebugValue &b = f->debug_values[y];

    if (a.value || b.value)
        return a.value == b.value;
    return memcmp(&a.constant, &b.constant, sizeof(a.constant)) == 0;
}

/* step one: entry[b * variables + v] */
void debug_entries_compute(Tracker *t)
{
    vir::Function *f = t->function;
    uint32_t nb = f->block_count, nv = t->variable_count;
    auto *seen = static_cast<bool *>(debug_allocate(nb));
    auto *queued = static_cast<bool *>(debug_allocate(nb));
    auto *worklist = static_cast<uint32_t *>(debug_allocate(nb * 4ull));
    auto *exit = static_cast<uint32_t *>(debug_allocate(nv * 4ull + 4));
    uint32_t count = 0;

    t->entry = static_cast<uint32_t *>(debug_allocate(4ull * nb * nv + 4));
    std::fill_n(t->entry, static_cast<size_t>(nb) * nv, DEBUG_NO_RECORD);
    seen[0] = queued[0] = true;
    worklist[count++] = 0;
    while (count) {
        uint32_t b = worklist[--count];
        const vir::Block &k = f->blocks[b];
        uint32_t *p = nullptr;

        queued[b] = false;
        std::copy_n(t->entry + static_cast<size_t>(b) * nv, nv, exit);
        debug_block_records_apply(t, b, exit);
        if (!k.insn_count)
            continue;
        vir::OperandIterator it = vir::operand_iterator(
            f, &f->insns[k.first + k.insn_count - 1], true);
        while ((p = vir::operand_iterator_next(&it))) {
            uint32_t to = *p, *en = t->entry + static_cast<size_t>(to) * nv;
            bool changed = false;

            if (!seen[to]) {
                std::copy_n(exit, nv, en);
                seen[to] = changed = true;
            } else {
                for (uint32_t v = 0; v < nv; v++)
                    if (en[v] != DEBUG_CONFLICT &&
                        !debug_records_agree(f, en[v], exit[v])) {
                        en[v] = DEBUG_CONFLICT;
                        changed = true;
                    }
            }
            if (changed && !queued[to]) {
                queued[to] = true;
                worklist[count++] = to;
            }
        }
    }
    free(seen);
    free(queued);
    free(worklist);
    free(exit);
}

void debug_run_close(Tracker *t, uint32_t v, uint32_t point)
{
    VariableState &s = t->state[v];

    if (s.start == DEBUG_NO_RECORD)
        return;
    if (s.start < point) {
        t->runs.push_back({.start = s.start,
                           .end = point,
                           .variable = t->symbols[v],
                           .record = s.record,
                           .number = s.number,
                           .kind = s.kind});
    }
    s.start = DEBUG_NO_RECORD;
}

/* the value of variable v's record: 0 for a constant or memory record and for none */
uint32_t debug_state_value(const Tracker *t, const VariableState &s)
{
    const vir::DebugValue &d = t->function->debug_values[s.record];

    if (d.value >= t->function->constant_count)
        return d.value;
    return 0;
}

/* variable v into the list of its record's value, when that is one that can move */
void debug_holder_add(Tracker *t, uint32_t v)
{
    VariableState &s = t->state[v];

    if (s.record >= DEBUG_CONFLICT)
        return;
    uint32_t value = debug_state_value(t, s);

    if (!value)
        return;
    s.previous = DEBUG_NO_RECORD;
    s.next = t->holders[value];
    if (s.next != DEBUG_NO_RECORD)
        t->state[s.next].previous = v;
    t->holders[value] = v;
}

void debug_holder_remove(Tracker *t, uint32_t v)
{
    const VariableState &s = t->state[v];

    if (s.record >= DEBUG_CONFLICT)
        return;
    uint32_t value = debug_state_value(t, s);

    if (!value)
        return;
    if (s.next != DEBUG_NO_RECORD)
        t->state[s.next].previous = s.previous;
    if (s.previous != DEBUG_NO_RECORD)
        t->state[s.previous].next = s.next;
    else
        t->holders[value] = s.next;
}

/* opens a run for variable v, whose record is a constant or memory, at point */
void debug_run_open_fixed(Tracker *t, uint32_t v, uint32_t point)
{
    VariableState &s = t->state[v];
    const vir::DebugValue &d = t->function->debug_values[s.record];

    s.kind = vir::DebugLocation::Constant;
    s.number = d.value;
    if (!d.value) {
        if (d.constant.op == vir::Op::Nop)
            return;
        if (d.constant.flags & vir::VIR_DEBUG_VALUE_MEMORY) {
            s.kind = vir::DebugLocation::Frame;
            s.number = d.constant.a;
        }
    }
    s.start = point;
}

/* opens a run in the value's spill slot, if it is there.  (The slot where it holds the value
   comes first: a reload's register may never be loaded, when its reader reads the slot itself) */
bool debug_run_open_slot(Tracker *t, uint32_t v, uint32_t value, uint32_t point,
                         const uint32_t *state)
{
    VariableState &s = t->state[v];
    uint32_t slot = t->out->slot[value];

    if (slot == vir::BLOCK_NONE ||
        state[DEBUG_LOCATION_COUNT_REGISTERS + slot] != value)
        return false;
    s.kind = vir::DebugLocation::Spill;
    s.number = slot;
    s.start = point;
    return true;
}

/* opens a run for variable v at point where its value is, if anywhere */
void debug_run_open(Tracker *t, uint32_t v, uint32_t point,
                    const uint32_t *state)
{
    VariableState &s = t->state[v];

    if (s.record >= DEBUG_CONFLICT)
        return;
    uint32_t value = debug_state_value(t, s);

    if (!value) {
        debug_run_open_fixed(t, v, point);
        return;
    }
    if (debug_run_open_slot(t, v, value, point, state))
        return;
    for (uint32_t r = 0; r < DEBUG_LOCATION_COUNT_REGISTERS; r++)
        if (state[r] == value) {
            s.kind = vir::DebugLocation::Register;
            s.number = r;
            s.start = point;
            return;
        }
}

void debug_block_begin(Tracker *t, uint32_t b, uint32_t point,
                       const uint32_t *state)
{
    const uint32_t *en = t->entry + static_cast<size_t>(b) * t->variable_count;

    for (uint32_t v = 0; v < t->variable_count; v++)
        debug_holder_remove(t, v);
    t->block = b;
    t->next_record =
        debug_record_first(t->function, t->function->blocks[b].first);
    for (uint32_t v = 0; v < t->variable_count; v++) {
        VariableState &s = t->state[v];

        s = VariableState{.record = en[v],
                          .start = DEBUG_NO_RECORD,
                          .number = 0,
                          .kind = vir::DebugLocation::Register,
                          .next = DEBUG_NO_RECORD,
                          .previous = DEBUG_NO_RECORD};
        if (en[v] >= DEBUG_CONFLICT) {
            s.record = DEBUG_NO_RECORD;
            continue;
        }
        uint32_t value = debug_state_value(t, s);

        if (value)
            debug_run_open_slot(t, v, value, point, state);
        else
            debug_run_open_fixed(t, v, point);
        debug_holder_add(t, v);
    }
    /* the variables in no slot, each in the first register with its value */
    for (uint32_t r = 0; r < DEBUG_LOCATION_COUNT_REGISTERS; r++) {
        if (!state[r])
            continue;
        for (uint32_t v = t->holders[state[r]]; v != DEBUG_NO_RECORD;
             v = t->state[v].next) {
            VariableState &s = t->state[v];

            if (s.start != DEBUG_NO_RECORD)
                continue;
            s.kind = vir::DebugLocation::Register;
            s.number = r;
            s.start = point;
        }
    }
}

/* location l, which held value `before`, was written: a variable there moves to another place
   with its value, if any, and one without a place whose value came gets one */
void debug_location_written(Tracker *t, uint32_t l, uint32_t before,
                            uint32_t point, const uint32_t *state)
{
    uint32_t now = state[l], number = l;
    vir::DebugLocation kind = vir::DebugLocation::Register;

    if (now == before)
        return;
    if (l >= DEBUG_LOCATION_COUNT_REGISTERS) {
        kind = vir::DebugLocation::Spill;
        number = l - DEBUG_LOCATION_COUNT_REGISTERS;
    }
    if (before)
        for (uint32_t v = t->holders[before]; v != DEBUG_NO_RECORD;
             v = t->state[v].next) {
            const VariableState &s = t->state[v];

            if (s.start == DEBUG_NO_RECORD || s.kind != kind ||
                s.number != number)
                continue;
            debug_run_close(t, v, point);
            debug_run_open(t, v, point, state);
        }
    if (now)
        for (uint32_t v = t->holders[now]; v != DEBUG_NO_RECORD;
             v = t->state[v].next)
            if (t->state[v].start == DEBUG_NO_RECORD)
                debug_run_open(t, v, point, state);
}

/* the registers that call i saves itself, null: it does not */
const vir::AllocKept *debug_call_kept(const Tracker *t, uint32_t i)
{
    const vir::AllocKept *end = t->out->kept + t->out->kept_count;
    const vir::AllocKept *kept = std::lower_bound(
        static_cast<const vir::AllocKept *>(t->out->kept), end, i,
        [](const vir::AllocKept &k, uint32_t call) { return k.call < call; });

    if (kept == end || kept->call != i)
        return nullptr;
    return kept;
}

/* call i is about to run (Instruction), or has run (After) */
void debug_call_registers(Tracker *t, uint32_t i, vir::ObservePoint k,
                          uint32_t point, const uint32_t *state)
{
    const vir::AllocKept *kept = debug_call_kept(t, i);

    if (!kept)
        return;
    for (uint32_t v = 0; v < t->variable_count; v++) {
        const VariableState &s = t->state[v];

        if (k == vir::ObservePoint::After) {
            if (s.start == DEBUG_NO_RECORD)
                debug_run_open(t, v, point, state);
            continue;
        }
        if (s.start == DEBUG_NO_RECORD ||
            s.kind != vir::DebugLocation::Register)
            continue;
        const auto r = static_cast<uint8_t>(s.number);
        if (kept->live[vir::register_class_of(r)] >> vir::register_number(r) &
            1)
            debug_run_close(t, v, point);
    }
}

void debug_point(void *context, uint32_t b, uint32_t insn, vir::ObservePoint k,
                 const uint32_t *state,
                 common::VspanRange<const vir::AllocWrite> writes)
{
    auto *t = static_cast<Tracker *>(context);
    const vir::Function *f = t->function;
    const vir::Block &blk = f->blocks[b];
    uint32_t point = insn << 2 | std::to_underlying(k);

    if (t->block != b) {
        debug_block_begin(t, b, point, state);
        writes = {};
    }
    if (k == vir::ObservePoint::BeforeEdits)
        for (; t->next_record < f->debug_value_count &&
               f->debug_values[t->next_record].before == insn;
             t->next_record++) {
            uint32_t v = debug_variable_index(
                t, f->debug_values[t->next_record].variable);

            debug_run_close(t, v, point);
            debug_holder_remove(t, v);
            t->state[v].record = t->next_record;
            debug_run_open(t, v, point, state);
            debug_holder_add(t, v);
        }
    for (const vir::AllocWrite &w : writes)
        debug_location_written(t, w.location, w.before, point, state);
    if (t->out->kept_count && k != vir::ObservePoint::BeforeEdits)
        debug_call_registers(t, insn, k, point, state);
    if (k == vir::ObservePoint::After &&
        insn + 1 == blk.first + blk.insn_count) {
        for (uint32_t v = 0; v < t->variable_count; v++)
            debug_run_close(t, v, point);
        t->block = vir::BLOCK_NONE;
    }
}

} // namespace

void debug_locations_build(vir::Function *f, const vir::TargetRegisters *regs,
                           const vir::AllocOut *out, vir::DebugLocations *d)
{
    Tracker t = {.function = f, .out = out, .block = vir::BLOCK_NONE};
    uint32_t n = 0;

    *d = {};
    if (!f->debug_value_count || !f->block_count)
        return;
    t.symbols =
        static_cast<uint32_t *>(debug_allocate(f->debug_value_count * 4ull));
    for (const auto &r : common::vspan(f->debug_values, f->debug_value_count))
        t.symbols[n++] = r.variable;
    std::sort(t.symbols, t.symbols + n,
              [](uint32_t a, uint32_t b) { return a < b; });
    t.variable_count = static_cast<uint32_t>(
        std::unique(t.symbols, t.symbols + n) - t.symbols);
    /* (the entry table is blocks by variables: past 64 MB the function gets no locations) */
    if (static_cast<uint64_t>(t.variable_count) * f->block_count >
        (16u << 20)) {
        free(t.symbols);
        return;
    }
    t.state = static_cast<VariableState *>(
        debug_allocate(t.variable_count * sizeof(VariableState)));
    for (auto &s : common::vspan(t.state, t.variable_count))
        s.record = DEBUG_NO_RECORD;
    t.holders = static_cast<uint32_t *>(debug_allocate(f->insn_count * 4ull));
    std::fill_n(t.holders, f->insn_count, DEBUG_NO_RECORD);
    debug_entries_compute(&t);
    vir::AllocObserver observer = {.point = debug_point, .context = &t};

    vir::alloc_observe(f, regs, out, &observer);
    /* (made as they close: put them by start, which is by block too) */
    std::sort(t.runs.begin(), t.runs.end(),
              [](const vir::DebugRun &x, const vir::DebugRun &y) {
                  if (x.start != y.start)
                      return x.start < y.start;
                  return x.variable < y.variable;
              });
    d->runs = t.runs;
    free(t.symbols);
    free(t.state);
    free(t.entry);
    free(t.holders);
}

void debug_locations_free(vir::DebugLocations *d)
{
    d->runs.release();
}

} // namespace vir
