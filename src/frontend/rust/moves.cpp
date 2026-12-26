/*
 * moves.cpp: whether a place has a value where it is used (E0381, E0382), is
 * given one only once if it is not `mut` (E0384), may be moved out of (E0507 to
 * E0509) and may be changed (E0594, E0596).
 *
 * For each block, forward from the start: the places that may be without a
 * value, one bit each.  What moves takes its parts along; a place has a value
 * if neither it nor what it is a part of has moved.
 */
#include <stdio.h>

#include <array>

#include "flow.h"

namespace rust
{

namespace
{

using Event = FlowEvent::Kind;
using Step = FlowPlace::Step;

/* places, one bit each */
class PlaceSet
{
  public:
    explicit PlaceSet(uint32_t count)
    {
        words.resize((count + bits - 1) / bits);
        for (uint64_t &word : words)
            word = 0;
    }
    bool has(uint32_t place) const
    {
        return ((words[place / bits] >> (place % bits)) & 1) != 0;
    }
    void add(uint32_t place)
    {
        words[place / bits] |= uint64_t{1} << (place % bits);
    }
    void remove(uint32_t place)
    {
        words[place / bits] &= ~(uint64_t{1} << (place % bits));
    }

    OwnedArray<uint64_t> words;

  private:
    static constexpr uint32_t bits = 64;
};

/* what is so of places at one point of the body */
struct FlowState {
    explicit FlowState(uint32_t count) : empty(count), given(count)
    {
    }
    PlaceSet empty; /* it may be without a value */
    PlaceSet given; /* the variable may have been given one */
};

/* one that was reported: the moves that it is about (MoveCheck::moves), and
   the place */
struct ReportedMove {
    uint32_t first = 0, count = 0;
    uint32_t place = 0;
    Location at;
    bool is_partial = false;
    const char *verb = "";
};

class MoveCheck
{
  public:
    MoveCheck(Program &of, const Flow &graph, const Type *body)
        : program(of), unit(of.unit), flow(graph), closure(body),
          count(graph.places.size())
    {
    }
    void run();

  private:
    void find_tracked();
    void set_parts(PlaceSet &set, uint32_t place, bool is_in) const;
    bool is_of_union(uint32_t place) const;
    void apply(const FlowEvent &e, FlowState &state) const;
    void solve();
    void load(uint32_t block, FlowState &state) const;
    bool join(uint32_t block, const FlowState &state);
    bool is_part_of(uint32_t place, uint32_t whole) const;
    uint32_t empty_part(const PlaceSet &empty, uint32_t place) const;
    void report_guarded(const FlowEvent &e);
    void check(uint32_t block, uint32_t at, const FlowState &state);
    void require_value(uint32_t block, uint32_t at, const FlowState &state);
    void check_dropped(const FlowEvent &e, const FlowState &state);
    void check_assignment(uint32_t block, uint32_t at, const FlowState &state);
    void check_owned(const FlowEvent &e);
    /* what the place may not be changed for: a variable that is not `mut`, or
       a reference or pointer; 0: nothing */
    uint32_t shared_part(uint32_t place) const;
    void check_mutable(const FlowEvent &e);
    void report_shared(const FlowEvent &e, uint32_t shared);
    /* it is not one of the closure's own */
    bool is_captured(const Local &local) const;
    bool is_kept(const Local &local) const;
    uint32_t root_of(uint32_t place) const;
    void find_moves(uint32_t block, uint32_t at, uint32_t place,
                    OwnedArray<uint32_t> &found) const;
    void report(uint32_t block, uint32_t at, uint32_t place, bool is_partial);
    bool report_parent(uint32_t block, uint32_t at, uint32_t whole);
    void report_moves();
    void report_borrows();
    bool describe(uint32_t place, OwnedArray<char> &out) const
    {
        return describe_place(unit, flow, place, out);
    }
    void write(OwnedArray<char> &out, const char *text) const
    {
        while (*text)
            out.push_back(*text++);
    }

    Program &program;
    Unit &unit;
    const Flow &flow;
    const Type *closure;
    uint32_t count = 0, words = 0;
    /* the place that is moved with this one: itself, or what it is behind a
       reference, or an element, of */
    OwnedArray<uint32_t> tracked;
    /* each block's state at its start */
    OwnedArray<uint64_t> empty_at, given_at;
    OwnedArray<bool> is_known;
    OwnedArray<ReportedMove> reported;
    OwnedArray<uint32_t> moves;
    /* the variables whose missing value is reported */
    OwnedArray<uint32_t> without;
    OwnedArray<Location> not_owned, not_mutable, not_dropped;
    /* the variables that are borrowed as mutable and are not: the first
       borrow of each, and how many there are */
    struct Borrowed {
        uint32_t variable = 0, count = 0;
        FlowEvent first;
    };
    OwnedArray<Borrowed> borrowed;
};

void MoveCheck::find_tracked()
{
    tracked.push_back(0);
    for (uint32_t id = 1; id < count; id++) {
        const FlowPlace &p = flow.places[id];
        if (!p.parent) {
            if (p.step == Step::Static)
                tracked.push_back(0);
            else
                tracked.push_back(id);
            continue;
        }
        const Type *whole = TypeTable::known(flow.places[p.parent].type);
        bool goes_along = tracked[p.parent] == p.parent;
        if (p.step == Step::Dereference)
            goes_along = goes_along && program.is_box(*whole);
        else if (p.step == Step::Field)
            goes_along = goes_along &&
                         !(whole->is(Type::Kind::Adt) && whole->adt->is_union);
        else
            goes_along = goes_along && p.step == Step::Element;
        if (goes_along)
            tracked.push_back(id);
        else
            tracked.push_back(tracked[p.parent]);
    }
}

void MoveCheck::set_parts(PlaceSet &set, uint32_t place, bool is_in) const
{
    if (is_in)
        set.add(place);
    else
        set.remove(place);
    for (uint32_t id = flow.places[place].first; id; id = flow.places[id].next)
        set_parts(set, id, is_in);
}

/* a union's field, or a part of one, which moves with all of the union */
bool MoveCheck::is_of_union(uint32_t place) const
{
    const uint32_t whole = tracked[place];
    if (whole == place)
        return false;
    bool is_field = true;
    for (; place != whole; place = flow.places[place].parent)
        is_field = is_field && flow.places[place].step == Step::Field;
    return is_field;
}

void MoveCheck::apply(const FlowEvent &e, FlowState &state) const
{
    const uint32_t place = tracked[e.place];
    if (!place)
        return;
    switch (e.kind) {
    case Event::Move:
        if (place == e.place || is_of_union(e.place))
            set_parts(state.empty, place, true);
        return;
    case Event::Declare:
        set_parts(state.empty, place, true);
        state.given.remove(place);
        return;
    case Event::Assign:
    case Event::Set:
        /* (all of a union's fields have a value with one of them) */
        if (place == e.place || flow.places[e.place].step == Step::Field)
            set_parts(state.empty, place, false);
        state.given.add(place);
        return;
    default:
        return;
    }
}

void MoveCheck::load(uint32_t block, FlowState &state) const
{
    for (uint32_t i = 0; i < words; i++) {
        state.empty.words[i] = empty_at[block * words + i];
        state.given.words[i] = given_at[block * words + i];
    }
}

/* the state is one that the block may start in; false: that was known */
bool MoveCheck::join(uint32_t block, const FlowState &state)
{
    bool changes = !is_known[block];
    is_known[block] = true;
    for (uint32_t i = 0; i < words; i++) {
        uint64_t &empty = empty_at[block * words + i];
        uint64_t &given = given_at[block * words + i];
        changes = changes || (state.empty.words[i] & ~empty) ||
                  (state.given.words[i] & ~given);
        empty |= state.empty.words[i];
        given |= state.given.words[i];
    }
    return changes;
}

void MoveCheck::solve()
{
    const uint32_t blocks = flow.blocks.size();
    FlowState state(count);
    words = state.empty.words.size();
    empty_at.resize(size_t{blocks} * words);
    given_at.resize(size_t{blocks} * words);
    for (uint64_t &word : empty_at)
        word = 0;
    for (uint64_t &word : given_at)
        word = 0;
    is_known.resize(blocks);
    for (bool &known : is_known)
        known = false;
    /* the edges by the block they leave */
    OwnedArray<uint32_t> first, targets;
    first.resize(blocks + 1);
    for (uint32_t &n : first)
        n = 0;
    for (const FlowEdge &edge : flow.edges)
        first[edge.from + 1]++;
    for (uint32_t i = 0; i < blocks; i++)
        first[i + 1] += first[i];
    targets.resize(flow.edges.size());
    OwnedArray<uint32_t> next;
    for (uint32_t i = 0; i < blocks; i++)
        next.push_back(first[i]);
    for (const FlowEdge &edge : flow.edges)
        targets[next[edge.from]++] = edge.to;

    OwnedArray<uint32_t> open;
    is_known[0] = true;
    open.push_back(0);
    while (!open.empty()) {
        const uint32_t block = open[open.size() - 1];
        open.pop_back();
        load(block, state);
        const FlowBlock &b = flow.blocks[block];
        for (uint32_t i = 0; i < b.count; i++)
            apply(flow.events[b.first + i], state);
        for (uint32_t i = first[block]; i < first[block + 1]; i++)
            if (join(targets[i], state))
                open.push_back(targets[i]);
    }
}

/* ---- what is wrong ---- */

bool MoveCheck::is_part_of(uint32_t place, uint32_t whole) const
{
    while (place && place != whole)
        place = flow.places[place].parent;
    return place == whole;
}

/* a part of the place that may be without a value; 0: none */
uint32_t MoveCheck::empty_part(const PlaceSet &empty, uint32_t place) const
{
    for (uint32_t id = flow.places[place].first; id;
         id = flow.places[id].next) {
        if (tracked[id] != id)
            continue;
        if (empty.has(id))
            return id;
        if (const uint32_t inner = empty_part(empty, id))
            return inner;
    }
    return 0;
}

/* the moves behind the state at an event: backward, each way until the place
   is given a value */
void MoveCheck::find_moves(uint32_t block, uint32_t at, uint32_t place,
                           OwnedArray<uint32_t> &found) const
{
    OwnedArray<bool> seen;
    seen.resize(flow.blocks.size());
    for (bool &one : seen)
        one = false;
    struct Open {
        uint32_t block = 0, before = 0;
    };
    OwnedArray<Open> open;
    open.push_back({.block = block, .before = at});
    while (!open.empty()) {
        const Open here = open[open.size() - 1];
        open.pop_back();
        bool ends = false;
        for (uint32_t i = here.before;
             i-- > flow.blocks[here.block].first && !ends;) {
            const FlowEvent &e = flow.events[i];
            const uint32_t whole = tracked[e.place];
            if (!whole || (whole != e.place && !is_of_union(e.place)))
                continue;
            if (e.kind == Event::Move && is_part_of(place, whole)) {
                bool is_new = true;
                for (const uint32_t other : found)
                    is_new = is_new && other != i;
                if (is_new)
                    found.push_back(i);
                ends = true;
            }
            if ((e.kind == Event::Assign || e.kind == Event::Set ||
                 e.kind == Event::Declare) &&
                is_part_of(place, whole))
                ends = true;
        }
        if (ends)
            continue;
        for (const FlowEdge &edge : flow.edges)
            if (edge.to == here.block && !seen[edge.from]) {
                seen[edge.from] = true;
                const FlowBlock &from = flow.blocks[edge.from];
                open.push_back(
                    {.block = edge.from, .before = from.first + from.count});
            }
    }
}

/* place: what is without a value, of which the event uses a part, or which is
   a part of what it uses */
void MoveCheck::report(uint32_t block, uint32_t at, uint32_t place,
                       bool is_partial)
{
    const FlowEvent &e = flow.events[at];
    OwnedArray<uint32_t> found;
    find_moves(block, at, place, found);
    if (found.empty()) {
        const uint32_t root = root_of(place);
        bool is_new = true;
        for (const uint32_t other : without)
            is_new = is_new && other != root;
        if (!is_new)
            return;
        without.push_back(root);
        OwnedArray<char> name;
        if (!describe(root, name))
            write(name, "_");
        name.push_back('\0');
        const char *text = "used binding `%s` isn't initialized";
        if (e.kind == Event::Assign)
            text = "partially assigned binding `%s` isn't fully initialized";
        unit.error(e.at, "E0381", text, name.data());
        return;
    }
    ReportedMove made{.first = moves.size(),
                      .count = found.size(),
                      .place = tracked[e.place],
                      .at = e.at,
                      .is_partial = is_partial,
                      .verb = "use"};
    if (e.kind == Event::Borrow || e.kind == Event::Change)
        made.verb = "borrow";
    if (e.kind == Event::Assign) {
        made.verb = "assign to part";
        made.place = place;
    }
    /* (one for each move, of what is used last) */
    for (ReportedMove &other : reported) {
        bool is_same = other.count == made.count;
        for (uint32_t i = 0; is_same && i < made.count; i++)
            is_same = moves[other.first + i] == found[i];
        if (!is_same)
            continue;
        made.first = other.first;
        if (!is_part_of(other.place, made.place))
            other = made;
        return;
    }
    for (const uint32_t one : found)
        moves.push_back(one);
    reported.push_back(made);
}

/* a part is given a value of what has none.  (a union that has moved has one
   again.)  true: the whole never had one */
bool MoveCheck::report_parent(uint32_t block, uint32_t at, uint32_t whole)
{
    const Type *t = TypeTable::known(flow.places[whole].type);
    OwnedArray<uint32_t> moved;
    find_moves(block, at, whole, moved);
    if (moved.empty() || !t->is(Type::Kind::Adt) || !t->adt->is_union)
        report(block, at, whole, false);
    return moved.empty();
}

void MoveCheck::report_moves()
{
    for (const ReportedMove &one : reported) {
        OwnedArray<char> name;
        const char *partially = "";
        if (one.is_partial)
            partially = "partially ";
        if (describe(one.place, name)) {
            name.push_back('\0');
            unit.error(one.at, "E0382", "%s of %smoved value: `%s`", one.verb,
                       partially, name.data());
        } else {
            unit.error(one.at, "E0382", "%s of %smoved value", one.verb,
                       partially);
        }
    }
}

void MoveCheck::require_value(uint32_t block, uint32_t at,
                              const FlowState &state)
{
    const uint32_t place = tracked[flow.events[at].place];
    if (!place)
        return;
    if (state.empty.has(place)) {
        report(block, at, place, false);
        return;
    }
    if (const uint32_t part = empty_part(state.empty, place))
        report(block, at, part, true);
}

/* E0493: a constant's value is found without the destructors that are not
   `const`.  (Of an enum's variable, that is of what variant is not known) */
void MoveCheck::check_dropped(const FlowEvent &e, const FlowState &state)
{
    const FlowPlace &p = flow.places[e.place];
    Type *t = program.types.resolve(p.type, false);
    const bool may_be_none =
        (e.place > flow.parameters || flow.has_precise_drops) &&
        t->is(Type::Kind::Adt) && t->adt->is_enum;
    Location where = e.at;
    if (p.step == Step::Variable && e.kind == Event::Dead)
        where = p.local->at;
    const bool is_given = p.step != Step::Variable || state.given.has(e.place);
    if (may_be_none || state.empty.has(e.place) || !is_given ||
        (flow.has_precise_drops && empty_part(state.empty, e.place)))
        return;
    for (const Location before : not_dropped)
        if (before.at == where.at)
            return;
    Unmet missing;
    if (program.is_constant_drop(t, flow.called_from, missing))
        return;
    not_dropped.push_back(where);
    unit.error(where, "E0493",
               "destructor of `%s` cannot be evaluated at compile-time",
               Spelled(program.types, t).c_str());
}

void MoveCheck::check_assignment(uint32_t block, uint32_t at,
                                 const FlowState &state)
{
    const FlowEvent &e = flow.events[at];
    const FlowPlace &p = flow.places[e.place];
    if (p.step == Step::Variable) {
        if (is_captured(*p.local))
            check_mutable(e);
        p.local->is_changed = p.local->is_changed || state.given.has(e.place);
        if (p.local->is_mutable || !state.given.has(e.place))
            return;
        unit.error(e.at, "E0384",
                   "cannot assign twice to immutable variable `%.*s`",
                   unit.length_of(p.local->name), unit.text_of(p.local->name));
        return;
    }
    const uint32_t whole = tracked[p.parent];
    if (whole && state.empty.has(whole) && report_parent(block, at, whole))
        return;
    check_mutable(e);
}

uint32_t MoveCheck::root_of(uint32_t place) const
{
    while (flow.places[place].parent)
        place = flow.places[place].parent;
    return place;
}

/* a variable captured by a closure that may be called again */
bool MoveCheck::is_kept(const Local &local) const
{
    return closure && !closure->is_coroutine() &&
           closure->closure->use != Use::Move && is_captured(local);
}

bool MoveCheck::is_captured(const Local &local) const
{
    if (!closure)
        return false;
    for (const Type *t = local.closure; t; t = t->closure->outer)
        if (t == closure)
            return false;
    return true;
}

uint32_t MoveCheck::shared_part(uint32_t place) const
{
    /* (what a `&mut` leads to may be changed, whatever has that) */
    bool is_behind = false;
    for (uint32_t id = place; id; id = flow.places[id].parent) {
        const FlowPlace &p = flow.places[id];
        if (p.step == Step::Variable && !is_behind && !p.local->is_mutable)
            return id;
        if (p.step == Step::Variable && !is_behind)
            p.local->is_changed = true;
        /* (Fn: what it captures is shared, a `&mut` too) */
        if (p.step == Step::Variable && is_kept(*p.local) &&
            closure->closure->use == Use::Read)
            return id;
        if (p.step == Step::Static && !p.constant->is_mutable)
            return id;
        if (p.step != Step::Dereference)
            continue;
        const Type *through = TypeTable::known(flow.places[p.parent].type);
        if (program.is_box(*through))
            continue;
        if (!through->is_mutable)
            return id;
        if (through->is(Type::Kind::Pointer))
            return 0;
        is_behind = true;
    }
    return 0;
}

void MoveCheck::report_shared(const FlowEvent &e, uint32_t shared)
{
    const FlowPlace &p = flow.places[shared];
    OwnedArray<char> name, of;
    const bool has_name = describe(e.place, name);
    name.push_back('\0');
    if (p.step == Step::Dereference)
        static_cast<void>(describe(p.parent, of));
    else
        static_cast<void>(describe(shared, of));
    of.push_back('\0');
    const char *code = "E0596";
    const char *text = "cannot borrow `%s` as mutable, as %s";
    if (!has_name)
        text = "cannot borrow this as mutable, as %s%s";
    if (e.kind == Event::Assign) {
        code = "E0594";
        text = "cannot assign to `%s`, as %s";
        if (!has_name)
            text = "cannot assign to this, as %s%s";
    }
    const char *why = "it is behind a `&` reference";
    if (p.step == Step::Static)
        why = "it is an immutable static item";
    else if (p.step == Step::Variable && p.local->is_mutable)
        why = "it is captured by a `Fn` closure";
    else if (p.step == Step::Variable && shared == e.place)
        why = "it is not declared as mutable";
    else if (p.step == Step::Variable)
        why = "its variable is not declared as mutable";
    else if (TypeTable::known(flow.places[p.parent].type)
                 ->is(Type::Kind::Pointer))
        why = "it is behind a `*const` pointer";
    unit.error(e.at, code, text, name.data(), why);
}

/* one for each variable: where it is declared if it is borrowed again */
void MoveCheck::report_borrows()
{
    for (const Borrowed &one : borrowed) {
        FlowEvent e = one.first;
        if (one.count > 1)
            e.at = flow.places[one.variable].local->at;
        report_shared(e, one.variable);
    }
}

void MoveCheck::check_mutable(const FlowEvent &e)
{
    const uint32_t shared = shared_part(e.place);
    if (!shared)
        return;
    const FlowPlace &p = flow.places[shared];
    /* (the closure's body says how, unless the variable is one of a closure
       around it) */
    if (e.is_captured && !(p.step == Step::Variable && is_kept(*p.local) &&
                           closure->closure->use == Use::Read))
        return;
    if (p.step == Step::Variable && e.kind != Event::Assign &&
        !is_captured(*p.local)) {
        for (Borrowed &other : borrowed)
            if (other.variable == shared) {
                other.count++;
                return;
            }
        borrowed.push_back({.variable = shared, .count = 1, .first = e});
        return;
    }
    for (const Location &other : not_mutable)
        if (other.at == e.at.at && other.expansion == e.at.expansion)
            return;
    not_mutable.push_back(e.at);
    report_shared(e, shared);
}

/* what moves has to be the variable's own */
void MoveCheck::check_owned(const FlowEvent &e)
{
    Location at = e.at;
    if (e.matched.at)
        at = e.matched;
    const char *code = nullptr;
    const Type *of = nullptr;
    for (uint32_t id = e.place; id; id = flow.places[id].parent) {
        const FlowPlace &p = flow.places[id];
        if (p.step == Step::Static) {
            code = "E0507";
            of = nullptr;
        }
        if (p.step == Step::Variable && is_kept(*p.local)) {
            code = "E0507";
            of = nullptr;
        }
        if (!p.parent)
            break;
        Type *whole = TypeTable::known(flow.places[p.parent].type);
        if (p.step == Step::Dereference && !program.is_box(*whole)) {
            code = "E0507";
            of = whole;
            Type *to = TypeTable::known(p.type);
            if (to->is(Type::Kind::Array) || to->is(Type::Kind::Slice)) {
                code = "E0508";
                of = to;
            }
        } else if (p.step == Step::Index) {
            code = "E0508";
            of = whole;
        } else if (p.step == Step::Field && whole->is(Type::Kind::Adt) &&
                   program.has_destructor(whole)) {
            code = "E0509";
            of = whole;
        }
    }
    if (!code)
        return;
    for (const Location &other : not_owned)
        if (other.at == at.at && other.expansion == at.expansion)
            return;
    not_owned.push_back(at);
    OwnedArray<char> name;
    if (!describe(e.place, name))
        write(name, "_");
    name.push_back('\0');
    if (!of) {
        const char *text = "cannot move out of static item `%s`";
        if (flow.places[root_of(e.place)].step == Step::Variable)
            text = "cannot move out of `%s`, a captured variable in an `Fn` "
                   "or `FnMut` closure";
        unit.error(at, code, text, name.data());
        return;
    }
    if (of->is(Type::Kind::Reference) || of->is(Type::Kind::Pointer)) {
        const char *kind = "a shared reference";
        if (of->is(Type::Kind::Pointer))
            kind = "a raw pointer";
        else if (of->is_mutable)
            kind = "a mutable reference";
        unit.error(at, code, "cannot move out of `%s` which is behind %s",
                   name.data(), kind);
        return;
    }
    Spelled spelled(program.types, const_cast<Type *>(of));
    const char *text = "cannot move out of type `%s`, a non-copy slice";
    if (of->is(Type::Kind::Array))
        text = "cannot move out of type `%s`, a non-copy array";
    else if (of->is(Type::Kind::Adt))
        text = "cannot move out of type `%s`, which implements the `Drop` "
               "trait";
    unit.error(at, code, text, spelled.c_str());
}

/* reference.expressions.match.guard */
void MoveCheck::report_guarded(const FlowEvent &e)
{
    OwnedArray<char> name;
    const bool has_name = describe_place(unit, flow, e.place, name);
    name.push_back('`');
    name.push_back('\0');
    const char *of = "value", *quote = "";
    if (has_name) {
        of = name.data();
        quote = "`";
    }
    if (e.kind == Event::Move)
        unit.error(e.at, "E0507", "cannot move out of %s%s in pattern guard",
                   quote, of);
    else if (e.kind == Event::Assign)
        unit.error(e.at, "E0510", "cannot assign %s%s in match guard", quote,
                   of);
    else
        unit.error(e.at, "E0510", "cannot mutably borrow %s%s in match guard",
                   quote, of);
}

void MoveCheck::check(uint32_t block, uint32_t at, const FlowState &state)
{
    const FlowEvent &e = flow.events[at];
    if (e.is_test)
        return;
    if (e.is_guarded) {
        report_guarded(e);
        return;
    }
    switch (e.kind) {
    case Event::Declare:
    case Event::Set:
    case Event::Make:
    case Event::Activate:
        return;
    case Event::Dead:
        if (flow.called_from != Constness::Never && !e.is_unwinding)
            check_dropped(e, state);
        return;
    case Event::Assign:
        if (flow.called_from != Constness::Never)
            check_dropped(e, state);
        check_assignment(block, at, state);
        return;
    case Event::Move:
        check_owned(e);
        break;
    default:
        break;
    }
    const uint32_t errors = unit.errors + reported.size();
    require_value(block, at, state);
    if (e.kind == Event::Change && errors == unit.errors + reported.size())
        check_mutable(e);
}

void MoveCheck::run()
{
    find_tracked();
    solve();
    FlowState state(count);
    for (uint32_t block = 0; block < flow.blocks.size(); block++) {
        if (!is_known[block])
            continue;
        load(block, state);
        const FlowBlock &b = flow.blocks[block];
        for (uint32_t i = 0; i < b.count; i++) {
            check(block, b.first + i, state);
            apply(flow.events[b.first + i], state);
        }
    }
    report_moves();
    report_borrows();
}

} // namespace

static void write_text(const char *text, OwnedArray<char> &out)
{
    while (*text)
        out.push_back(*text++);
}

static void write_name(const Unit &unit, Name name, OwnedArray<char> &out)
{
    const char *text = unit.text_of(name);
    for (int i = 0; i < unit.length_of(name); i++)
        out.push_back(text[i]);
}

/* how the program writes it, about; false: it has no name */
bool describe_place(const Unit &unit, const Flow &flow, uint32_t place,
                    OwnedArray<char> &out)
{
    const FlowPlace &p = flow.places[place];
    switch (p.step) {
    case Step::Variable:
        write_name(unit, p.local->name, out);
        return true;
    case Step::Static:
        write_name(unit, p.constant->name, out);
        return true;
    case Step::Temporary:
        return false;
    case Step::Dereference:
        out.push_back('*');
        return describe_place(unit, flow, p.parent, out);
    case Step::Index:
    case Step::Element:
        if (!describe_place(unit, flow, p.parent, out))
            return false;
        write_text("[..]", out);
        return true;
    case Step::Field:
        break;
    }
    uint32_t whole = p.parent;
    if (flow.places[whole].step == Step::Dereference)
        whole = flow.places[whole].parent;
    if (!describe_place(unit, flow, whole, out))
        return false;
    out.push_back('.');
    const Type *t = TypeTable::known(flow.places[p.parent].type);
    if (t->is(Type::Kind::Adt)) {
        const Variant *variant = p.variant;
        if (!variant)
            variant = &t->adt->variants[0];
        if (variant->shape == Variant::Shape::Named) {
            write_name(unit, variant->fields[p.number].name, out);
            return true;
        }
    }
    std::array<char, 16> number{};
    snprintf(number.data(), number.size(), "%u", p.number);
    write_text(number.data(), out);
    return true;
}

void check_moves(Program &program, const Flow &flow, const Type *closure)
{
    if (flow.events.empty())
        return;
    MoveCheck(program, flow, closure).run();
}

} // namespace rust
