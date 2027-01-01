/*
 * held-types.cpp: what the body of a coroutine has where it stops, which is
 * kept in the coroutine: whether that may be sent to another thread is asked
 * of the types of all of it (auto-traits.cpp).
 *
 * As rustc has it, a variable or temporary is kept if it has a value there and
 * is dropped, borrowed or used after it.  The operands of what is not
 * evaluated to its end are, and so is the future that is waited for.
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

class HeldTypes
{
  public:
    HeldTypes(Program &of, const Flow &graph, const Type *body)
        : program(of), flow(graph), closure(body),
          behind(graph, FlowIndex::By::From)
    {
    }
    List<Type *> run();

  private:
    /* what is known of a variable or temporary at one point */
    struct State {
        bool has_value = false, is_borrowed = false, is_used = false;
    };
    uint32_t root_of(uint32_t place, bool &is_whole) const;
    bool is_behind(uint32_t place) const;
    bool needs_drop(Type *t) const;
    void go_on(const FlowEvent &e, OwnedArray<State> &at) const;
    void go_back(const FlowEvent &e, OwnedArray<State> &at) const;
    void solve_on();
    void solve_back();
    void take(Type *t);
    void stop(const FlowStop &s);

    Program &program;
    const Flow &flow;
    const Type *closure;
    FlowIndex behind;
    /* has_value and is_borrowed at each block's start, is_used at its end; by
       place */
    OwnedArray<State> known;
    OwnedArray<Type *> found;
};

uint32_t HeldTypes::root_of(uint32_t place, bool &is_whole) const
{
    is_whole = true;
    while (flow.places[place].parent) {
        is_whole = false;
        place = flow.places[place].parent;
    }
    return place;
}

/* whether it is what a reference or pointer leads to */
bool HeldTypes::is_behind(uint32_t place) const
{
    bool is = false;
    for (; flow.places[place].parent; place = flow.places[place].parent)
        is = is || flow.places[place].step == Step::Dereference;
    return is;
}

/* ... at its end, as far as is known here */
bool HeldTypes::needs_drop(Type *t) const
{
    t = program.types.resolve(t, true);
    if (t->is(Type::Kind::Opaque))
        return !program.is_copy(t);
    return program.is_dropped(t);
}

void HeldTypes::go_on(const FlowEvent &e, OwnedArray<State> &at) const
{
    bool is_whole = false;
    State &root = at[root_of(e.place, is_whole)];
    switch (e.kind) {
    case Event::Assign:
    case Event::Set:
        root.has_value = true;
        break;
    case Event::Borrow:
    case Event::Change:
        root.is_borrowed = true;
        break;
    case Event::Move:
        /* (one that was borrowed keeps its room: so does rustc) */
        root.has_value = root.has_value && (!is_whole || root.is_borrowed);
        break;
    case Event::Declare:
    case Event::Dead:
        root = {};
        break;
    default:
        break;
    }
}

void HeldTypes::go_back(const FlowEvent &e, OwnedArray<State> &at) const
{
    bool is_whole = false;
    State &root = at[root_of(e.place, is_whole)];
    switch (e.kind) {
    case Event::Copy:
    case Event::Move:
    case Event::Borrow:
    case Event::Change:
    case Event::Look:
    case Event::Activate:
        root.is_used = true;
        break;
    case Event::Assign:
    case Event::Set:
        /* (*a = b needs a) */
        root.is_used = (root.is_used && !is_whole && e.kind == Event::Assign) ||
                       is_behind(e.place);
        break;
    case Event::Declare:
    case Event::Dead:
        root.is_used = false;
        break;
    default:
        break;
    }
}

void HeldTypes::solve_on()
{
    const uint32_t count = flow.places.size();
    OwnedArray<State> at;
    at.resize(count);
    OwnedArray<bool> is_reached;
    is_reached.resize(flow.blocks.size());
    for (bool &is : is_reached)
        is = false;
    is_reached[0] = true;
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t block = 0; block < flow.blocks.size(); block++) {
            if (!is_reached[block])
                continue;
            const FlowBlock &b = flow.blocks[block];
            for (uint32_t p = 0; p < count; p++)
                at[p] = known[(block * count) + p];
            for (uint32_t i = b.first; i < b.first + b.count; i++)
                go_on(flow.events[i], at);
            for (uint32_t i = behind.first[block]; i < behind.first[block + 1];
                 i++) {
                const uint32_t to = behind.blocks[i];
                changed = changed || !is_reached[to];
                is_reached[to] = true;
                for (uint32_t p = 0; p < count; p++) {
                    State &there = known[(to * count) + p];
                    changed = changed ||
                              (at[p].has_value && !there.has_value) ||
                              (at[p].is_borrowed && !there.is_borrowed);
                    there.has_value = there.has_value || at[p].has_value;
                    there.is_borrowed = there.is_borrowed || at[p].is_borrowed;
                }
            }
        }
    }
}

void HeldTypes::solve_back()
{
    const uint32_t count = flow.places.size();
    OwnedArray<State> at;
    at.resize(count);
    /* what is used from each block's start on */
    OwnedArray<bool> from;
    from.resize(flow.blocks.size() * count);
    for (bool &is : from)
        is = false;
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t block = flow.blocks.size(); block-- > 0;) {
            const FlowBlock &b = flow.blocks[block];
            for (uint32_t p = 0; p < count; p++) {
                bool is_used = false;
                for (uint32_t i = behind.first[block];
                     i < behind.first[block + 1]; i++)
                    is_used = is_used || from[(behind.blocks[i] * count) + p];
                at[p].is_used = known[(block * count) + p].is_used = is_used;
            }
            for (uint32_t i = b.first + b.count; i-- > b.first;)
                go_back(flow.events[i], at);
            for (uint32_t p = 0; p < count; p++) {
                bool &is = from[(block * count) + p];
                changed = changed || (at[p].is_used && !is);
                is = is || at[p].is_used;
            }
        }
    }
}

void HeldTypes::take(Type *t)
{
    t = program.types.resolve(t, true);
    for (const Type *other : found)
        if (other == t)
            return;
    found.push_back(t);
}

void HeldTypes::stop(const FlowStop &s)
{
    const uint32_t count = flow.places.size();
    const FlowBlock &b = flow.blocks[s.block];
    OwnedArray<State> at, after;
    at.resize(count);
    after.resize(count);
    for (uint32_t p = 0; p < count; p++)
        at[p] = after[p] = known[(s.block * count) + p];
    for (uint32_t i = b.first; i < s.event; i++)
        go_on(flow.events[i], at);
    for (uint32_t i = b.first + b.count; i-- > s.event;)
        go_back(flow.events[i], after);
    for (uint32_t p = 1; p < count; p++) {
        const FlowPlace &place = flow.places[p];
        /* (what is captured is a part of the coroutine already) */
        if (place.parent || !at[p].has_value ||
            (place.step != Step::Variable && place.step != Step::Temporary) ||
            (place.local && place.local->closure != closure))
            continue;
        if (at[p].is_borrowed || after[p].is_used || needs_drop(place.type)) {
            take(place.type);
            Location where = place.at;
            if (place.local)
                where = place.local->at;
            report_held(program, place.type, where);
        }
    }
    for (Type *t : s.types)
        take(t);
}

List<Type *> HeldTypes::run()
{
    for (const FlowEvent &e : flow.events) {
        bool is_whole = false;
        const FlowPlace &root = flow.places[root_of(e.place, is_whole)];
        if ((e.kind == Event::Borrow || e.kind == Event::Change) && root.local)
            root.local->is_lent = true;
    }
    known.resize(flow.blocks.size() * flow.places.size());
    solve_on();
    solve_back();
    for (const FlowStop &s : flow.stops)
        stop(s);
    return program.unit.pool.list(found);
}

} // namespace

void find_held(Program &program, const Flow &flow, const Type *closure,
               const Type *in)
{
    if (!closure || !closure->is_coroutine())
        return;
    ExpressionMore &e =
        closure->closure->expression->add_more(program.unit.pool);
    e.held = {};
    if (!flow.stops.empty())
        e.held = HeldTypes(program, flow, closure).run();
    e.held_in = in;
    e.is_held_known = true;
}

} // namespace rust

} // extern "C++"
