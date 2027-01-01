/*
 * flow.cpp: the control-flow graph of a function's body (frontend/flow.h), built
 * as clang builds its CFG, and the questions -Wreturn-type and -Wuninitialized
 * ask of it.
 */
#include <algorithm>
#include <array>
#include <bit>

#include "frontend/flow.h"

namespace frontend
{

namespace
{
constexpr uint32_t none = FlowBlock::none;
} // namespace

/* ---- the graph ---- */

FlowBuilder::FlowBuilder(FlowGraph &graph) : graph(graph)
{
    enter(block());
}

uint32_t FlowBuilder::block()
{
    graph.blocks.push_back(FlowBlock{});
    return graph.blocks.size() - 1;
}

void FlowBuilder::enter(uint32_t block)
{
    current = block;
    graph.order.push_back(block);
}

uint32_t FlowBuilder::edge(uint32_t from, uint32_t to, FlowOrigin label)
{
    uint32_t made = graph.edges.size();
    graph.edges.push_back(
        {.to = to, .next = none, .label = label, .exceptional = false});
    FlowBlock &block = graph.blocks[from];
    if (block.last_edge == none)
        block.first_edge = made;
    else
        graph.edges[block.last_edge].next = made;
    block.last_edge = made;
    block.edges++;
    return made;
}

/* (not counted among its edges: no choice) */
void FlowBuilder::handled_by(uint32_t handler)
{
    uint32_t made = edge(current, handler);
    graph.edges[made].exceptional = true;
    graph.blocks[current].edges--;
}

void FlowBuilder::jump(uint32_t to, FlowBranch how, FlowOrigin at)
{
    FlowBlock &block = graph.blocks[current];
    block.branch = how;
    block.origin = at;
    edge(current, to);
}

void FlowBuilder::branch(FlowBranch kind, FlowOrigin at, FlowKnown known,
                         uint32_t yes, uint32_t no)
{
    FlowBlock &block = graph.blocks[current];
    block.branch = kind;
    block.origin = at;
    block.first_is_true = known != FlowKnown::False;
    if (known != FlowKnown::False)
        edge(current, yes);
    if (known != FlowKnown::True)
        edge(current, no);
}

void FlowBuilder::leave(FlowBlock::End end)
{
    graph.blocks[current].end = end;
    enter(block());
}

void FlowBuilder::finish()
{
    graph.last = current;
}

/* ---- what it does ---- */

void FlowBuilder::event(FlowEvent::Kind kind, uint32_t variable, FlowOrigin at)
{
    /* (a variable keeps its value from there on, unless it is declared
       again, by a loop or a jump back: with no value in the same way) */
    if (kind == FlowEvent::Kind::Declare)
        pending[variable] = current;
    else if (kind == FlowEvent::Kind::InitializeAll ||
             pending[variable] == settled())
        ;
    else if (kind == FlowEvent::Kind::Initialize &&
             pending[variable] == current)
        pending[variable] = settled();
    else if (kind != FlowEvent::Kind::Initialize)
        graph.has_doubt = true;
    uint32_t made = graph.events.size();
    graph.events.push_back(
        {.kind = kind, .variable = variable, .at = at, .next = none});
    FlowBlock &block = graph.blocks[current];
    if (block.last_event == none)
        block.first_event = made;
    else
        graph.events[block.last_event].next = made;
    block.last_event = made;
}

void FlowBuilder::initialize_all()
{
    event(FlowEvent::Kind::InitializeAll, 0, 0);
}

uint32_t FlowBuilder::watched(uint32_t name) const
{
    auto found = places.find(name);
    if (found == places.end())
        return none;
    return found->second;
}

uint32_t FlowBuilder::watch(uint32_t name)
{
    auto [place, added] = places.try_emplace(name, graph.variables.size());
    if (added) {
        graph.variables.push_back(name);
        pending.push_back(none);
    }
    return place->second;
}

/* ---- statements ---- */

FlowBuilder::Loop FlowBuilder::begin_loop(bool has_step)
{
    Loop loop{.condition = block(),
              .body = block(),
              .step = 0,
              .after = block(),
              .is_do = false,
              .outer = targets};
    loop.step = loop.condition;
    if (has_step)
        loop.step = block();
    jump(loop.condition);
    enter(loop.condition);
    targets = {.breaks = loop.after, .continues = loop.step};
    return loop;
}

FlowBuilder::Loop FlowBuilder::begin_do()
{
    Loop loop{.condition = block(),
              .body = block(),
              .step = 0,
              .after = block(),
              .is_do = true,
              .outer = targets};
    loop.step = loop.condition;
    jump(loop.body);
    enter(loop.body);
    targets = {.breaks = loop.after, .continues = loop.condition};
    return loop;
}

void FlowBuilder::begin_body(const Loop &loop)
{
    enter(loop.body);
}

void FlowBuilder::begin_step(const Loop &loop)
{
    jump(loop.step);
    enter(loop.step);
}

void FlowBuilder::end_loop(const Loop &loop)
{
    if (!loop.is_do)
        jump(loop.condition);
    enter(loop.after);
    targets = loop.outer;
}

FlowBuilder::Switch FlowBuilder::begin_switch(FlowOrigin at)
{
    Switch made{.head = current, .after = block(), .outer = targets};
    graph.blocks[current].branch = FlowBranch::Switch;
    graph.blocks[current].origin = at;
    targets.breaks = made.after;
    targets.is_switch = true;
    enter(block());
    return made;
}

/* clang's order of a switch's edges: the later statement's first, the cases
   before one statement as they are written, default or the way past it last */
void FlowBuilder::case_label(Switch &of, FlowOrigin at, bool reached)
{
    jumps++;
    bool stacked =
        of.last_block == current && graph.blocks[current].first_event == none;
    uint32_t to = block();
    jump(to);
    enter(to);
    of.last_block = to;
    if (!reached)
        return;
    FlowBlock &head = graph.blocks[of.head];
    uint32_t made = graph.edges.size();
    FlowEdge edge{.to = to, .next = none, .label = at, .exceptional = false};
    if (stacked && of.last_edge != none) {
        edge.next = graph.edges[of.last_edge].next;
        graph.edges[of.last_edge].next = made;
        if (head.last_edge == of.last_edge)
            head.last_edge = made;
    } else {
        edge.next = head.first_edge;
        head.first_edge = made;
        if (head.last_edge == none)
            head.last_edge = made;
    }
    graph.edges.push_back(edge);
    head.edges++;
    of.last_edge = made;
}

void FlowBuilder::default_label(Switch &of, FlowOrigin at)
{
    jumps++;
    of.default_block = block();
    of.default_label = at;
    jump(of.default_block);
    enter(of.default_block);
    of.last_block = of.default_block;
}

void FlowBuilder::end_switch(const Switch &of, bool covered)
{
    jump(of.after);
    if (!covered && of.default_block != none)
        edge(of.head, of.default_block, of.default_label);
    else if (!covered)
        edge(of.head, of.after);
    enter(of.after);
    targets = of.outer;
}

void FlowBuilder::break_out(FlowOrigin at)
{
    if (targets.breaks != none)
        jump(targets.breaks,
             targets.is_switch ? FlowBranch::BreakSwitch
                               : FlowBranch::BreakLoop,
             at);
    enter(block());
}

void FlowBuilder::continue_loop()
{
    if (targets.continues != none)
        jump(targets.continues);
    enter(block());
}

uint32_t FlowBuilder::label_block(uint32_t label)
{
    auto [place, added] = labels.try_emplace(label, none);
    if (added)
        place->second = block();
    return place->second;
}

void FlowBuilder::go_to(uint32_t label, FlowOrigin at)
{
    jump(label_block(label), FlowBranch::Goto, at);
}

void FlowBuilder::label(uint32_t label)
{
    jumps++;
    uint32_t to = label_block(label);
    jump(to);
    enter(to);
}

/* ---- the body's end ---- */

namespace
{

/* the blocks reached from the first, each with the edge it was reached by */
struct Reached {
    static constexpr uint32_t start = none - 1;
    common::Owned<common::vector<uint32_t>> queue, by, from;

    Reached(const FlowGraph &graph, bool exceptional)
    {
        by.assign(graph.blocks.size(), none);
        from.assign(graph.blocks.size(), none);
        by[0] = start;
        queue.push_back(0);
        uint32_t next = 0;
        while (next < queue.size()) { /* (it grows) */
            uint32_t at = queue[next++];
            for (uint32_t e = graph.blocks[at].first_edge; e != none;
                 e = graph.edges[e].next) {
                const FlowEdge &edge = graph.edges[e];
                if (by[edge.to] != none || (edge.exceptional && !exceptional))
                    continue;
                by[edge.to] = e;
                from[edge.to] = at;
                queue.push_back(edge.to);
            }
        }
    }
};

} // namespace

FlowEnd flow_end(const FlowGraph &graph)
{
    Reached live(graph, true);
    if (live.by[graph.last] == none)
        return FlowEnd::Never;
    for (uint32_t at : live.queue)
        if (graph.blocks[at].end != FlowBlock::End::Open)
            return FlowEnd::Sometimes;
    return FlowEnd::Always;
}

void flow_path_to_end(const FlowGraph &graph, common::vector<FlowStep> &steps)
{
    Reached live(graph, false);
    if (live.by[graph.last] == none)
        return;
    /* which blocks lead to the end: again while one is found */
    common::Owned<common::vector<uint8_t>> leads;
    leads.assign(graph.blocks.size(), 0);
    leads[graph.last] = 1;
    for (bool more = true; more;) {
        more = false;
        for (uint32_t i = live.queue.size(); i-- > 0;) {
            uint32_t at = live.queue[i];
            for (uint32_t e = graph.blocks[at].first_edge;
                 e != none && !leads[at]; e = graph.edges[e].next)
                if (!graph.edges[e].exceptional && leads[graph.edges[e].to])
                    leads[at] = 1, more = true;
        }
    }
    for (uint32_t at = graph.last; at != 0; at = live.from[at]) {
        uint32_t by = live.by[at];
        const FlowBlock &from = graph.blocks[live.from[at]];
        if (from.branch == FlowBranch::Goto) {
            steps.clear();
            return;
        }
        FlowStep step{.branch = from.branch,
                      .origin = from.origin,
                      .label = graph.edges[by].label,
                      .taken = by == from.first_edge && from.first_is_true};
        bool is_loop = from.branch == FlowBranch::While ||
                       from.branch == FlowBranch::For ||
                       from.branch == FlowBranch::RangeFor ||
                       from.branch == FlowBranch::Do;
        /* a choice counts when the others do not lead to the end, and a
           loop's always when it ends there */
        bool counts = from.branch == FlowBranch::BreakLoop ||
                      from.branch == FlowBranch::BreakSwitch;
        if (from.edges > 1) {
            counts = is_loop && !step.taken;
            bool others = false;
            for (uint32_t e = from.first_edge; e != none;
                 e = graph.edges[e].next)
                others = others || (e != by && leads[graph.edges[e].to]);
            counts = counts || !others;
        }
        if (counts && from.branch != FlowBranch::None)
            steps.push_back(step);
    }
}

/* ---- variables without a value ---- */

namespace
{

/* of up to 64 variables each: may be without a value, may have one */
struct Values {
    uint64_t without = 0, with = 0;

    friend bool operator==(const Values &, const Values &) = default;
    void add(const Values &other)
    {
        without |= other.without;
        with |= other.with;
    }
    bool never_has(uint64_t bit) const
    {
        return (without & bit) && !(with & bit);
    }
    bool always_has(uint64_t bit) const
    {
        return (with & bit) && !(without & bit);
    }
};

class Uninitialized
{
  public:
    Uninitialized(const FlowGraph &graph, uint32_t first, FlowClient &client)
        : graph(graph), first(first), client(client)
    {
        passed.fill(none);
    }
    void run();

  private:
    /* the variable's bit, 0 of another 64's */
    uint64_t bit(const FlowEvent &event) const
    {
        if (event.variable / 64 != first / 64)
            return 0;
        return uint64_t{1} << (event.variable % 64);
    }
    void apply(const FlowEvent &event, Values &values) const;
    void solve();
    void find_predecessors();
    FlowUse::Kind inevitable(uint32_t block, uint64_t bit,
                             common::vector<FlowStep> *causes);
    void read(uint32_t block, uint32_t event, const Values &values);

    const FlowGraph &graph;
    uint32_t first;
    FlowClient &client;
    /* at each block's beginning and end */
    common::Owned<common::vector<Values>> in, out;
    common::Owned<common::vector<uint8_t>> live;
    /* each block's predecessors: [starts[b], starts[b + 1]) */
    common::Owned<common::vector<uint32_t>> starts, predecessors;
    common::Owned<common::vector<uint32_t>> visited, queue;
    /* the use of each variable that is reported, and clang's order */
    struct Found {
        FlowUse::Kind kind = FlowUse::Kind::Maybe;
        uint32_t event = none, block = 0;
    };
    std::array<Found, 64> found;
    std::array<uint8_t, 64> order{};
    uint32_t count = 0;
    /* T x = x; */
    std::array<FlowOrigin, 64> self{};
    /* the first event that passes each to a function without a value */
    std::array<uint32_t, 64> passed{};
};

void Uninitialized::apply(const FlowEvent &event, Values &values) const
{
    uint64_t b = bit(event);
    switch (event.kind) {
    case FlowEvent::Kind::Use:
    case FlowEvent::Kind::UseInOwnInitializer:
    case FlowEvent::Kind::PassConstReference:
    case FlowEvent::Kind::PassConstPointer:
        return;
    case FlowEvent::Kind::SelfInitialize:
    case FlowEvent::Kind::Declare:
        values.without |= b;
        values.with &= ~b;
        return;
    case FlowEvent::Kind::Initialize:
        values.with |= b;
        values.without &= ~b;
        return;
    case FlowEvent::Kind::InitializeAll:
        values = {.without = 0, .with = ~uint64_t{0}};
        return;
    }
}

void Uninitialized::solve()
{
    in.assign(graph.blocks.size(), {});
    out.assign(graph.blocks.size(), {});
    live.assign(graph.blocks.size(), 0);
    in[0].without = ~uint64_t{0};
    live[0] = 1;
    for (bool changed = true; changed;) {
        changed = false;
        for (uint32_t at : graph.order) {
            if (!live[at])
                continue;
            const FlowBlock &block = graph.blocks[at];
            Values values = in[at];
            for (uint32_t e = block.first_event; e != none;
                 e = graph.events[e].next)
                apply(graph.events[e], values);
            out[at] = values;
            for (uint32_t e = block.first_edge; e != none;
                 e = graph.edges[e].next) {
                const FlowEdge &edge = graph.edges[e];
                if (edge.exceptional)
                    continue;
                Values before = in[edge.to];
                in[edge.to].add(values);
                if (!live[edge.to] || !(in[edge.to] == before))
                    changed = true;
                live[edge.to] = 1;
            }
        }
    }
}

void Uninitialized::find_predecessors()
{
    uint32_t n = graph.blocks.size();
    starts.assign(size_t{n} + 1, 0);
    for (uint32_t at = 0; at < n; at++)
        for (uint32_t e = graph.blocks[at].first_edge; e != none;
             e = graph.edges[e].next)
            if (live[at] && !graph.edges[e].exceptional)
                starts[graph.edges[e].to + 1]++;
    for (uint32_t at = 0; at < n; at++)
        starts[at + 1] += starts[at];
    predecessors.assign(starts[n], 0);
    common::Owned<common::vector<uint32_t>> next;
    next.assign(n, 0);
    for (uint32_t at = 0; at < n; at++)
        for (uint32_t e = graph.blocks[at].first_edge; e != none;
             e = graph.edges[e].next) {
            uint32_t to = graph.edges[e].to;
            if (live[at] && !graph.edges[e].exceptional)
                predecessors[starts[to] + next[to]++] = at;
        }
}

/* clang's getUninitUse: what leads to `block`, whatever else is chosen,
   without giving the variable a value: a block counts when all its edges do.
   The choices at the edge of these are the causes */
FlowUse::Kind Uninitialized::inevitable(uint32_t block, uint64_t bit,
                                        common::vector<FlowStep> *causes)
{
    if (starts.empty())
        find_predecessors();
    constexpr uint32_t leads = UINT32_MAX;
    visited.assign(graph.blocks.size(), 0);
    queue.clear();
    queue.push_back(block);
    visited[block] = leads;
    auto kind = FlowUse::Kind::Maybe;
    uint32_t next = 0;
    while (next < queue.size()) { /* (it grows) */
        uint32_t at = queue[next++];
        if (at == 0)
            kind = FlowUse::Kind::AfterCall;
        for (uint32_t p = starts[at]; p < starts[at + 1]; p++) {
            uint32_t from = predecessors[p];
            if (out[from].always_has(bit))
                continue;
            /* (declared here, and reached with a value: a loop) */
            if (!out[from].never_has(bit) && out[at].never_has(bit)) {
                kind = std::max(kind, FlowUse::Kind::AfterDeclaration);
                continue;
            }
            if (visited[from] == leads)
                continue;
            if (++visited[from] == graph.blocks[from].edges) {
                visited[from] = leads;
                queue.push_back(from);
            }
        }
    }
    for (uint32_t i = graph.order.size(); i-- > 0;) {
        uint32_t at = graph.order[i];
        const FlowBlock &from = graph.blocks[at];
        if (!visited[at] || visited[at] == leads || !out[at].never_has(bit) ||
            from.branch == FlowBranch::None)
            continue;
        for (uint32_t e = from.first_edge; e != none; e = graph.edges[e].next) {
            if (graph.edges[e].exceptional ||
                visited[graph.edges[e].to] != leads)
                continue;
            kind = std::max(kind, FlowUse::Kind::Sometimes);
            if (causes)
                causes->push_back(
                    {.branch = from.branch,
                     .origin = from.origin,
                     .label = graph.edges[e].label,
                     .taken = e == from.first_edge && from.first_is_true});
        }
    }
    return kind;
}

void Uninitialized::read(uint32_t block, uint32_t event, const Values &values)
{
    uint64_t b = bit(graph.events[event]);
    if (!(values.without & b))
        return;
    auto place = static_cast<uint32_t>(std::countr_zero(b));
    Found &best = found[place];
    if (best.event == none)
        order[count++] = static_cast<uint8_t>(place);
    auto kind = FlowUse::Kind::Always;
    if (!values.never_has(b)) {
        if (best.kind == FlowUse::Kind::Always)
            return;
        kind = inevitable(block, b, {});
    }
    if (best.event == none || kind > best.kind ||
        (kind == best.kind && event < best.event))
        best = {.kind = kind, .event = event, .block = block};
}

void Uninitialized::run()
{
    solve();
    for (uint32_t i = graph.order.size(); i-- > 0;) {
        uint32_t at = graph.order[i];
        if (!live[at])
            continue;
        Values values = in[at];
        for (uint32_t e = graph.blocks[at].first_event; e != none;
             e = graph.events[e].next) {
            const FlowEvent &event = graph.events[e];
            if (event.kind == FlowEvent::Kind::SelfInitialize && bit(event))
                self[event.variable % 64] = event.at;
            if ((event.kind == FlowEvent::Kind::Use ||
                 event.kind == FlowEvent::Kind::UseInOwnInitializer) &&
                bit(event))
                read(at, e, values);
            if ((event.kind == FlowEvent::Kind::PassConstReference ||
                 event.kind == FlowEvent::Kind::PassConstPointer) &&
                values.never_has(bit(event)))
                passed[event.variable % 64] =
                    std::min(passed[event.variable % 64], e);
            apply(event, values);
        }
    }
    common::Owned<common::vector<FlowStep>> causes;
    for (uint32_t i = 0; i < count; i++) {
        const Found &best = found[order[i]];
        const FlowEvent &event = graph.events[best.event];
        FlowUse use{.kind = best.kind,
                    .variable = graph.variables[event.variable],
                    .at = event.at,
                    .in_own_initializer =
                        event.kind == FlowEvent::Kind::UseInOwnInitializer};
        causes.clear();
        if (use.kind == FlowUse::Kind::Sometimes)
            inevitable(best.block, uint64_t{1} << order[i], &causes);
        if (use.kind == FlowUse::Kind::Always && self[order[i]]) {
            use.at = self[order[i]];
            use.in_own_initializer = true;
        }
        client.used(use, {causes.data(), causes.size()});
    }
    for (uint32_t e : passed) {
        if (e == none)
            continue;
        const FlowEvent &event = graph.events[e];
        if (found[event.variable % 64].event != none)
            continue;
        auto how = FlowUse::Passed::ConstPointer;
        if (event.kind == FlowEvent::Kind::PassConstReference)
            how = FlowUse::Passed::ConstReference;
        client.used({.kind = FlowUse::Kind::Always,
                     .variable = graph.variables[event.variable],
                     .at = event.at,
                     .passed = how},
                    {});
    }
}

} // namespace

void flow_uninitialized(const FlowGraph &graph, FlowClient &client)
{
    if (!graph.has_doubt)
        return;
    for (uint32_t at = 0; at < graph.variables.size(); at += 64)
        Uninitialized(graph, at, client).run();
}

FlowCauseText flow_cause_text(const FlowStep &cause, bool is_default)
{
    switch (cause.branch) {
    case FlowBranch::If:
        if (cause.taken)
            return {.whenever = "'if' condition is true",
                    .remove = "remove the 'if' if its condition is always "
                              "false"};
        return {.whenever = "'if' condition is false",
                .remove = "remove the 'if' if its condition is always true"};
    case FlowBranch::Conditional:
        if (cause.taken)
            return {.whenever = "'?:' condition is true",
                    .remove = "remove the '?:' if its condition is always "
                              "false"};
        return {.whenever = "'?:' condition is false",
                .remove = "remove the '?:' if its condition is always true"};
    case FlowBranch::And:
        if (cause.taken)
            return {.whenever = "'&&' condition is true",
                    .remove = "remove the '&&' if its condition is always "
                              "false"};
        return {.whenever = "'&&' condition is false",
                .remove = "remove the '&&' if its condition is always true"};
    case FlowBranch::Or:
        if (cause.taken)
            return {.whenever = "'||' condition is true",
                    .remove = "remove the '||' if its condition is always "
                              "false"};
        return {.whenever = "'||' condition is false",
                .remove = "remove the '||' if its condition is always true"};
    case FlowBranch::While:
        if (cause.taken)
            return {.whenever = "'while' loop is entered",
                    .remove = "remove the condition if it is always false"};
        return {.whenever = "'while' loop exits because its condition is false",
                .remove = "remove the condition if it is always true"};
    case FlowBranch::For:
        if (cause.taken)
            return {.whenever = "'for' loop is entered",
                    .remove = "remove the condition if it is always false"};
        return {.whenever = "'for' loop exits because its condition is false",
                .remove = "remove the condition if it is always true"};
    case FlowBranch::RangeFor:
        if (cause.taken)
            return {.whenever = "'for' loop is entered", .remove = {}};
        break;
    case FlowBranch::Do:
        if (cause.taken)
            return {.whenever = "'do' loop condition is true",
                    .remove = "remove the condition if it is always false"};
        return {.whenever = "'do' loop exits because its condition is false",
                .remove = "remove the condition if it is always true"};
    case FlowBranch::Switch:
        if (!cause.label)
            break;
        if (is_default)
            return {.whenever = "switch default is taken", .remove = {}};
        return {.whenever = "switch case is taken", .remove = {}};
    case FlowBranch::None:
    case FlowBranch::BreakLoop:
    case FlowBranch::BreakSwitch:
    case FlowBranch::Goto:
        break;
    }
    return {};
}

} // namespace frontend
