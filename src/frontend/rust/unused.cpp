/*
 * unused.cpp: the lints of a body's variables (lints.h): one that nothing
 * reads, a value that nothing reads, a `mut` that nothing needs.
 *
 * The uses are those of the graph (flow.h), a closure's of what it captures
 * among them; what is said of a variable waits until its function and all that
 * is in it has been looked at.
 */
module;

#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

using Event = FlowEvent::Kind;
using Step = FlowPlace::Step;

class UnusedCheck
{
  public:
    UnusedCheck(Program &of, const Flow &graph, const Type *body)
        : unit(of.unit), flow(graph), closure(body),
          behind(graph, FlowIndex::By::From)
    {
    }
    void run();

  private:
    /* the variable that the place is a part of, and not only behind; null:
       none */
    Local *owner_of(uint32_t place) const;
    void mark(const FlowEvent &e) const;
    void solve();
    void load(uint32_t block, OwnedArray<bool> &live) const;
    void walk(uint32_t block, OwnedArray<bool> &live, bool reports) const;

    Unit &unit;
    const Flow &flow;
    const Type *closure; /* whose body it is, or null */
    FlowIndex behind;
    /* the variables that are read after each block's start, by place */
    OwnedArray<bool> live_at;
};

Local *UnusedCheck::owner_of(uint32_t place) const
{
    for (uint32_t id = place; id; id = flow.places[id].parent) {
        const FlowPlace &p = flow.places[id];
        if (p.step == Step::Dereference)
            return nullptr;
        if (p.step == Step::Variable)
            return p.local;
    }
    return nullptr;
}

bool is_use(const FlowEvent &e)
{
    switch (e.kind) {
    case Event::Copy:
        return !e.is_update;
    case Event::Move:
    case Event::Borrow:
    case Event::Change:
    case Event::Look:
    case Event::Activate:
        return true;
    default:
        return false;
    }
}

uint32_t root_of(const Flow &flow, uint32_t place)
{
    while (flow.places[place].parent)
        place = flow.places[place].parent;
    return place;
}

void UnusedCheck::mark(const FlowEvent &e) const
{
    const FlowPlace &root = flow.places[root_of(flow, e.place)];
    if (root.step != Step::Variable)
        return;
    root.local->is_reached = true;
    if (is_use(e)) {
        root.local->is_read = true;
    } else if (e.kind == Event::Assign) {
        if (owner_of(e.place))
            root.local->is_assigned = true;
        else
            root.local->is_read = true;
    }
}

/* backward through a block */
void UnusedCheck::walk(uint32_t block, OwnedArray<bool> &live,
                       bool reports) const
{
    const FlowBlock &b = flow.blocks[block];
    for (uint32_t n = b.count; n-- > 0;) {
        const FlowEvent &e = flow.events[b.first + n];
        const uint32_t root = root_of(flow, e.place);
        const FlowPlace &variable = flow.places[root];
        if (variable.step != Step::Variable)
            continue;
        if (is_use(e) || (e.kind == Event::Assign && !owner_of(e.place))) {
            live[root] = true;
            continue;
        }
        if (e.kind != Event::Assign && e.kind != Event::Set)
            continue;
        const Local &local = *variable.local;
        /* (a parameter or a pattern's: only that it is not used; one that a
           closure captures may be read after it) */
        const bool is_other =
            local.closure != closure ||
            (e.kind == Event::Set && (!local.is_assigned || !local.is_read));
        if (reports && !live[root] && !is_other && !is_ignored(unit, local))
            unit.lint(Lint::UnusedAssignments, e.at,
                      "value assigned to `%.*s` is never read",
                      unit.length_of(local.name), unit.text_of(local.name));
        live[root] = live[root] && e.place != root;
    }
}

/* what is read after the block's end */
void UnusedCheck::load(uint32_t block, OwnedArray<bool> &live) const
{
    const uint32_t count = live.size();
    for (bool &is_live : live)
        is_live = false;
    for (uint32_t i = behind.first[block]; i < behind.first[block + 1]; i++)
        for (uint32_t p = 0; p < count; p++)
            live[p] = live[p] || live_at[(behind.blocks[i] * count) + p];
}

void UnusedCheck::solve()
{
    const uint32_t count = flow.places.size();
    live_at.resize(flow.blocks.size() * count);
    for (bool &is_live : live_at)
        is_live = false;
    OwnedArray<bool> live;
    live.resize(count);
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t block = flow.blocks.size(); block-- > 0;) {
            load(block, live);
            walk(block, live, false);
            for (uint32_t p = 0; p < count; p++) {
                bool &known = live_at[(block * count) + p];
                changed = changed || (live[p] && !known);
                known = known || live[p];
            }
        }
    }
    for (uint32_t block = 0; block < flow.blocks.size(); block++) {
        load(block, live);
        walk(block, live, true);
    }
}

void UnusedCheck::run()
{
    bool assigns = false;
    for (const FlowEvent &e : flow.events) {
        mark(e);
        assigns = assigns || e.kind == Event::Assign;
    }
    if (assigns)
        solve();
}

} // namespace

bool is_ignored(const Unit &unit, const Local &local)
{
    return !local.name || *unit.text_of(local.name) == '_' ||
           unit.is_named(local.name, "self");
}

void check_unused(Program &program, const Flow &flow, const Type *closure)
{
    if (!program.unit.lint_ranges.empty())
        UnusedCheck(program, flow, closure).run();
}

void report_unused(Unit &unit, const Local &local)
{
    if (is_ignored(unit, local))
        return;
    const int length = unit.length_of(local.name);
    const char *text = unit.text_of(local.name);
    if (!local.is_read && local.is_assigned)
        unit.lint(Lint::UnusedVariables, local.at,
                  "variable `%.*s` is assigned to, but never used", length,
                  text);
    else if (!local.is_read)
        unit.lint(Lint::UnusedVariables, local.at, "unused variable: `%.*s`",
                  length, text);
    /* (what is behind a `return` is not looked at) */
    if (local.is_mutable && !local.is_changed && local.is_reached)
        unit.lint(Lint::UnusedMut, local.at,
                  "variable does not need to be mutable");
}

void report_name(Unit &unit, const Local &local)
{
    if (!local.name || unit.is_named(local.name, "self"))
        return;
    if (!local.is_of_field)
        report_not_snake(unit, "variable", local.name, local.at);
    if (!local.is_plain || !local.type)
        return;
    const Type *t = TypeTable::known(local.type);
    while (t->is(Type::Kind::Reference))
        t = TypeTable::known(t->element);
    if (!t->is(Type::Kind::Adt) || !t->adt->is_enum)
        return;
    for (const Variant &v : t->adt->variants)
        if (v.name == local.name && v.shape == Variant::Shape::Unit)
            unit.lint(Lint::VariantBindings, local.at,
                      "pattern binding `%.*s` is named the same as one of the "
                      "variants of the type `%.*s`",
                      unit.length_of(local.name), unit.text_of(local.name),
                      unit.length_of(t->adt->name), unit.text_of(t->adt->name));
}

} // namespace rust

} // extern "C++"
