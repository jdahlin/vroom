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
 * writer (D5d) joins runs that continue in the next block of the layout.
 *
 * Cost: per point, a comparison of the state with the last point's (O(locations)); only when
 * a location changed, a look at each variable whose value is a value, and a scan of the registers for
 * one whose value left its location.  Only with -g.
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

inline constexpr uint32_t DEBUG_NO_RECORD = VIR_BLOCK_NONE;
inline constexpr uint32_t DEBUG_CONFLICT = VIR_BLOCK_NONE - 1;
inline constexpr uint32_t DEBUG_LOCATION_COUNT_REGISTERS = 256;

struct VariableState {
    uint32_t record; /* DEBUG_NO_RECORD: no value */
    uint32_t start;  /* the open run's first point; DEBUG_NO_RECORD none open */
    uint32_t number;
    vir::DebugLocation kind;
    bool listed; /* in Tracker::moving */
};

struct Tracker {
    vir::Function *function;
    const vir::AllocOut *out;
    uint32_t *symbols; /* the variables, sorted */
    uint32_t variable_count;
    uint32_t
        *entry; /* per block, per variable: the current record at its entry */
    VariableState *state;
    uint32_t block, next_record;
    uint32_t *
        previous; /* the state at the last point, and the locations that changed since */
    uint32_t *changed;
    uint32_t location_count;
    uint32_t *
        moving; /* the variables whose value is a value (constants and memory never move) */
    uint32_t moving_count;
    vir::DebugRun *runs;
    uint32_t run_count, run_capacity;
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
        vir::OperandIterator it;
        uint32_t *p = nullptr;

        queued[b] = false;
        std::copy_n(t->entry + static_cast<size_t>(b) * nv, nv, exit);
        debug_block_records_apply(t, b, exit);
        if (!k.insn_count)
            continue;
        vir::operand_iterator_init(&it, f,
                                   &f->insns[k.first + k.insn_count - 1], true);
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
        if (t->run_count == t->run_capacity) {
            uint32_t capacity = 64;

            if (t->run_capacity)
                capacity = t->run_capacity * 2;
            void *grown = realloc(t->runs, capacity * sizeof(vir::DebugRun));

            if (!grown)
                common::out_of_memory();
            t->runs = static_cast<vir::DebugRun *>(grown);
            t->run_capacity = capacity;
        }
        t->runs[t->run_count++] = vir::DebugRun{.start = s.start,
                                                .end = point,
                                                .variable = t->symbols[v],
                                                .record = s.record,
                                                .number = s.number,
                                                .kind = s.kind};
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

/* variable v's value can move: list it for debug_point's look at each point */
void debug_moving_note(Tracker *t, uint32_t v)
{
    VariableState &s = t->state[v];

    if (!s.listed && s.record < DEBUG_CONFLICT && debug_state_value(t, s)) {
        s.listed = true;
        t->moving[t->moving_count++] = v;
    }
}

/* opens a run for variable v at point where its value is, if anywhere */
void debug_run_open(Tracker *t, uint32_t v, uint32_t point,
                    const uint32_t *state)
{
    VariableState &s = t->state[v];
    const vir::Function *f = t->function;

    if (s.record >= DEBUG_CONFLICT)
        return;
    const vir::DebugValue &d = f->debug_values[s.record];
    uint32_t value = d.value;

    if (value && value < f->constant_count) {
        s.kind = vir::DebugLocation::Constant;
        s.number = value;
        s.start = point;
        return;
    }
    if (!value) {
        if (d.constant.op == vir::Op::Nop)
            return;
        if (d.constant.flags & vir::VIR_DEBUG_VALUE_MEMORY) {
            s.kind = vir::DebugLocation::Frame;
            s.number = d.constant.a;
        } else {
            s.kind = vir::DebugLocation::Constant;
            s.number = 0;
        }
        s.start = point;
        return;
    }
    /* (the slot where it holds the value: a reload's register may never be loaded, when its
       reader reads the slot itself) */
    uint32_t slot = t->out->slot[value];

    if (slot != VIR_BLOCK_NONE &&
        state[DEBUG_LOCATION_COUNT_REGISTERS + slot] == value) {
        s.kind = vir::DebugLocation::Spill;
        s.number = slot;
        s.start = point;
        return;
    }
    for (uint32_t r = 0; r < DEBUG_LOCATION_COUNT_REGISTERS; r++)
        if (state[r] == value) {
            s.kind = vir::DebugLocation::Register;
            s.number = r;
            s.start = point;
            return;
        }
}

/* variable v's location still holds its value at this point */
bool debug_location_holds(const Tracker *t, const VariableState &s,
                          const uint32_t *state)
{
    uint32_t value = debug_state_value(t, s);

    if (!value || s.kind == vir::DebugLocation::Constant ||
        s.kind == vir::DebugLocation::Frame)
        return true;
    if (s.kind == vir::DebugLocation::Register)
        return state[s.number] == value;
    return state[DEBUG_LOCATION_COUNT_REGISTERS + s.number] == value;
}

void debug_block_begin(Tracker *t, uint32_t b, uint32_t point,
                       const uint32_t *state)
{
    const uint32_t *en = t->entry + static_cast<size_t>(b) * t->variable_count;

    t->block = b;
    t->moving_count = 0;
    std::copy_n(state, t->location_count, t->previous);
    t->next_record =
        debug_record_first(t->function, t->function->blocks[b].first);
    for (uint32_t v = 0; v < t->variable_count; v++) {
        t->state[v] = VariableState{.record = en[v],
                                    .start = DEBUG_NO_RECORD,
                                    .number = 0,
                                    .kind = vir::DebugLocation::Register,
                                    .listed = false};
        if (en[v] == DEBUG_CONFLICT)
            t->state[v].record = DEBUG_NO_RECORD;
        debug_run_open(t, v, point, state);
        debug_moving_note(t, v);
    }
}

void debug_point(void *context, uint32_t b, uint32_t insn, vir::ObservePoint k,
                 const uint32_t *state)
{
    auto *t = static_cast<Tracker *>(context);
    const vir::Function *f = t->function;
    const vir::Block &blk = f->blocks[b];
    uint32_t point = insn << 2 | std::to_underlying(k);

    uint32_t changed = 0;

    if (t->block != b)
        debug_block_begin(t, b, point, state);
    for (uint32_t l = 0; l < t->location_count; l++)
        if (state[l] != t->previous[l]) {
            t->previous[l] = state[l];
            t->changed[changed++] = l;
        }
    if (k == vir::ObservePoint::BeforeEdits)
        for (; t->next_record < f->debug_value_count &&
               f->debug_values[t->next_record].before == insn;
             t->next_record++) {
            uint32_t v = debug_variable_index(
                t, f->debug_values[t->next_record].variable);

            debug_run_close(t, v, point);
            t->state[v].record = t->next_record;
            debug_run_open(t, v, point, state);
            debug_moving_note(t, v);
        }
    /* nothing moved: every location still holds what it held (only a change can end a run,
       or put a value without one somewhere) */
    for (uint32_t m = 0; changed && m < t->moving_count; m++) {
        uint32_t v = t->moving[m];
        VariableState &s = t->state[v];

        if (s.record >= DEBUG_CONFLICT || !debug_state_value(t, s)) {
            s.listed =
                false; /* a later record made it a constant: off the list */
            t->moving[m--] = t->moving[--t->moving_count];
            continue;
        }
        if (s.start != DEBUG_NO_RECORD) {
            if (debug_location_holds(t, s, state))
                continue;
            debug_run_close(t, v, point);
            debug_run_open(t, v, point, state);
            continue;
        }
        uint32_t value = debug_state_value(t, s);

        for (uint32_t j = 0; value && j < changed; j++)
            if (state[t->changed[j]] == value) {
                debug_run_open(t, v, point, state);
                break;
            }
    }
    if (k == vir::ObservePoint::After &&
        insn + 1 == blk.first + blk.insn_count) {
        for (uint32_t v = 0; v < t->variable_count; v++)
            debug_run_close(t, v, point);
        t->block = VIR_BLOCK_NONE;
    }
}

} // namespace

void debug_locations_build(vir::Function *f, const vir::TargetRegisters *regs,
                           const vir::AllocOut *out, vir::DebugLocations *d)
{
    Tracker t = {.function = f, .out = out, .block = VIR_BLOCK_NONE};
    uint32_t n = 0;

    *d = vir::DebugLocations{.runs = nullptr, .run_count = 0};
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
    t.location_count = DEBUG_LOCATION_COUNT_REGISTERS + out->spill_count;
    t.previous =
        static_cast<uint32_t *>(debug_allocate(t.location_count * 4ull));
    t.changed =
        static_cast<uint32_t *>(debug_allocate(t.location_count * 4ull));
    t.moving = static_cast<uint32_t *>(debug_allocate(t.variable_count * 4ull));
    debug_entries_compute(&t);
    vir::AllocObserver observer = {.point = debug_point, .context = &t};

    vir::alloc_observe(f, regs, out, &observer);
    /* (made as they close: put them by start, which is by block too) */
    if (t.run_count)
        std::sort(t.runs, t.runs + t.run_count,
                  [](const vir::DebugRun &x, const vir::DebugRun &y) {
                      if (x.start != y.start)
                          return x.start < y.start;
                      return x.variable < y.variable;
                  });
    d->runs = t.runs;
    d->run_count = t.run_count;
    free(t.symbols);
    free(t.state);
    free(t.entry);
    free(t.previous);
    free(t.changed);
    free(t.moving);
}

void debug_locations_free(vir::DebugLocations *d)
{
    free(d->runs);
    *d = vir::DebugLocations{.runs = nullptr, .run_count = 0};
}

} // namespace vir
