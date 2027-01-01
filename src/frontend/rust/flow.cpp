/*
 * flow.cpp: the graph of a body (flow.h) from its tree.
 *
 * An expression's operands come in the order they are evaluated.  What follows
 * one that does not end is in no block and has no events.
 */
module;

#include <stdint.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

using Kind = Expression::Kind;
using Event = FlowEvent::Kind;
using Step = FlowPlace::Step;

/* a value, and the temporary that has it until it is used; 0: it has no
   lifetimes in its type, so nothing is asked of it */
struct FlowValue {
    RegionType of;
    uint32_t place = 0;
    uint32_t loan = 0; /* a receiver's, which is not used until the call */
};

struct FlowLoop {
    const Expression *loop = nullptr;
    uint32_t next = 0, end = 0;
    const FlowLoop *outer = nullptr;
    /* how many were scheduled before it, and what a `break` gives */
    uint32_t scheduled = 0;
    FlowValue result;
};

/* what ends with the scope it is in, a variable or a temporary */
struct FlowScheduled {
    uint32_t place = 0;
    bool is_extended = false;
    /* how many blocks around it end before it does: a `super let`'s */
    uint32_t outlives = 0;
};

class FlowBuilder
{
  public:
    FlowBuilder(Program &of, RegionTable &all, Flow &out)
        : program(of), types(of.types), table(all), flow(out)
    {
    }
    void run(const FlowBody &body);
    /* a closure that is written in another body, whose names and regions are
       those of `around`.  whole: it with what it captures */
    void run_closure(const FlowBuilder &around, const Type &t,
                     const RegionType &whole);

  private:
    /* what a closure captures, in its own body */
    struct Captured {
        uint32_t place = 0;
        uint32_t region = 0; /* of the reference to it; 0: it has the value */
        bool is_changed = false;
    };
    void enter_closure(const FlowBuilder &around, const RegionType &whole);
    void closure_body(const ClosureType &c, const ClosureRegions &own);
    /* ---- blocks ---- */
    uint32_t block();
    /* what follows is in it */
    void begin(uint32_t id);
    void edge(uint32_t to);
    /* ... and nothing follows here */
    void jump(uint32_t to);
    void stop()
    {
        current = nowhere;
    }
    /* null: there is nothing to add to */
    FlowEvent *event(Event kind, uint32_t place, Location at,
                     bool is_implicit = false);

    /* ---- places ---- */
    uint32_t add(const FlowPlace &made);
    uint32_t variable(Local *local);
    RegionType type_of(uint32_t place) const
    {
        return {.type = flow.places[place].type,
                .regions = flow.places[place].regions};
    }
    /* a new one with a value, which ends with the statement */
    uint32_t temporary(const FlowValue &v, Location at,
                       bool is_extended = false);
    uint32_t part(uint32_t parent, Step step, uint32_t number,
                  const Variant *variant, Type *type);
    uint32_t dereferenced(uint32_t place);
    uint32_t peeled(uint32_t place, uint32_t count);
    uint32_t captured(const Capture &c);
    static bool is_place(const Expression *e);
    /* e's place; the operands in it are evaluated.  use: how it is used */
    uint32_t place_of(Expression *e, Use use);
    uint32_t place_of(Expression *e, uint32_t count, Use use)
    {
        return peeled(place_of(e, use), count);
    }
    /* what e is matched by: its place, or that of its value */
    uint32_t matched(Expression *e, bool is_changed);

    /* ---- values ---- */
    /* ... which the event that is made next gives */
    FlowValue held(const RegionType &of);
    FlowValue whole_of(uint32_t place);
    void use(FlowEvent *by, const FlowValue &v);
    /* of others */
    FlowValue made(const RegionType &of, const OwnedArray<FlowValue> &from,
                   Location at);
    FlowValue used(Event how, uint32_t place, Location at,
                   bool is_implicit = false);
    /* a reference to it */
    FlowValue borrowed(uint32_t place, bool is_mutable, Location at,
                       bool is_implicit);
    void reborrow(uint32_t place, uint32_t region, Location at);
    bool can_lend(uint32_t place) const;
    /* v as a `to` */
    RegionType object_behind(const RegionType &pointer);
    void cast_pointer(const RegionType &from, const RegionType &to,
                      Location at);
    FlowValue coerced(const FlowValue &v, Type *to, Location at);
    FlowValue adjusted(const Expression *e, const FlowValue &v);
    /* an argument of a call: a `&mut` that is lent on is so from the call on */
    FlowValue argument(Expression *e);
    /* what is left out of a constant's type is 'static, but in a fn pointer */
    RegionType constant_type(const Constant &c, Type *t);
    FlowValue associated_constant(const Expression *e);
    RegionType pointer_to(const Expression *e);
    /* a reference or pointer as a pointer: what it leads to */
    void lead_as(const RegionType &from, const RegionType &to, Location at);
    /* v is what a branch gives, or a `break` */
    /* (what does not run asks for nothing but what it writes) */
    void relate(const RegionType &from, const RegionType &to, Location at,
                Cause cause)
    {
        if (current != nowhere)
            table.relate(from, to, at, cause);
    }
    void outlives(uint32_t longer, uint32_t shorter, Location at, Cause cause)
    {
        if (current != nowhere)
            table.outlives(longer, shorter, at, cause);
    }
    void settle(const FlowValue &v, const FlowValue &into, Location at,
                Cause cause);
    FlowValue joined(Type *t);
    FlowValue called(Type *callee, const OwnedArray<FlowValue> &arguments,
                     Type *result, Location at, const Path *path = nullptr,
                     const PathSegment *method = nullptr);
    bool is_foreign_static(const Expression *e) const;
    bool is_promoted(const Expression *e) const;
    /* whether a value of e's type that is written as e has a destructor or a
       cell (what is not sure has none) */
    bool has_part(const Expression *e, bool is_cell) const;
    /* is_promoted(), and nothing in it is dropped or changed */
    bool is_there(const Expression *e) const
    {
        return is_promoted(e) &&
               (is_constant || (!has_part(e, false) && !has_part(e, true)));
    }
    void lent_later(FlowValue &v);

    /* the types of what is evaluated and not used yet */
    OwnedArray<Type *> waiting;
    void stop_at(const Expression &e);
    void add_arguments(const Expression &call, OwnedArray<FlowValue> &out);

    /* ---- scopes ---- */
    void schedule(uint32_t place, bool is_extended = false);
    /* those from `first` to `last` end here, in some way out of them */
    void end(uint32_t first, uint32_t last, bool all);
    void end_scope(uint32_t first);
    void unwind();
    void leave_block(uint32_t first, uint32_t last, bool all);

    /* ---- expressions ---- */
    FlowValue value(Expression *e);
    FlowValue plain_value(Expression *e);
    FlowValue used_place(Expression *e);
    FlowValue lent_whole(uint32_t place, bool is_mutable, Location at);
    FlowValue operands(Expression *e);
    FlowValue call(Expression *e);
    void through_trait(const Expression *e, RegionType callee,
                       const OwnedArray<FlowValue> &arguments,
                       const RegionType &result);
    FlowValue method_call(Expression *e);
    FlowValue closure(const Expression *e);
    FlowValue structure(Expression *e);
    void assignment(Expression *e);
    void compound(Expression *e);
    void condition(Expression *e, uint32_t yes, uint32_t no);
    FlowValue branches(Expression *e);
    void short_circuit(Expression *e);
    void look_again(uint32_t place, Location at);
    bool is_guarded(Event kind, uint32_t place) const;
    FlowValue match(Expression *e);
    FlowValue loop(Expression *e);
    void for_loop(Expression *e);
    void leave(const Expression *e, bool is_next);
    FlowValue tried(Expression *e);
    void unused(Expression *e);
    FlowValue statements(const Block *b);
    void let(const Statement &s, bool is_extended);
    void annotate(const Statement &s);
    void leave_with(const Expression *e, const FlowValue &v);
    void parameters(const List<Parameter> &all, const List<RegionType> &given);
    void begin_body();
    void end_body(const FlowValue &v, const Expression *tail, Location at);

    /* ---- patterns ---- */
    enum class Phase : uint8_t {
        All,
        Names, /* the variables have values, and nothing has moved: a guard */
        Taken  /* what moves moves */
    };
    void bind(const Pattern *p, uint32_t place, Location at, Phase phase);
    uint32_t field_of(const Pattern &p, const FieldPattern &f, uint32_t place);
    /* what is looked at to know if p matches.  at: what is matched; all_at:
       the `match` */
    void test(const Pattern *p, uint32_t place, Location at, Location all_at);
    void bind_name(const Pattern *p, uint32_t place, Location at, Phase phase);
    void bind_slice(const Pattern *p, uint32_t place, Location at, Phase phase);
    static bool is_refutable(const Pattern *p);

    static constexpr uint32_t nowhere = UINT32_MAX;

    Program &program;
    TypeTable &types;
    RegionTable &table;
    Flow &flow;
    const FlowLoop *loops = nullptr;
    uint32_t current = nowhere;
    uint32_t end_of_body = 0;
    OwnedArray<FlowScheduled> scheduled;
    /* what the names in the body's types are, and what it returns */
    RegionScope names;
    FlowValue returned;
    const Expression *becomes = nullptr; /* the call of a `become` */
    const Type *definition = nullptr;    /* the function's, not a closure's */
    bool is_argument = false;            /* in what a call is given */
    bool is_tail = false;                /* what is called next is one's */
    void note_recursion(Type *callee);
    void end_before(const Expression *call);
    RegionType resumed; /* a coroutine's: what its `yield`s give */
    /* why the values of a joined expression's branches go where they go */
    Cause joins = Cause::Other;
    /* ... and of what a pattern binds */
    Cause binding_cause = Cause::Other;
    bool is_constant = false;
    const Environment *environment = nullptr;
    OwnedArray<Captured> captures;
    /* the guard that is made: the places that decide which arm it is, and
       where in `scheduled` the variables of its pattern are */
    struct Guard {
        List<uint32_t> tested;
        uint32_t first = 0, last = 0;
    } guard;
    /* what test() finds, where only that is asked for */
    OwnedArray<uint32_t> *looked_at = nullptr;
};

/* A | B is p, or a part of it */
bool has_alternatives(const Pattern &p)
{
    bool found = p.kind == Pattern::Kind::Or ||
                 (p.element && has_alternatives(*p.element));
    for (const FieldPattern &f : p.fields)
        found = found || (f.pattern && has_alternatives(*f.pattern));
    return found;
}

/* p has a variable that is a `&mut` to a part of what it matches */
bool borrows_mutably(const Pattern *p)
{
    bool found = p->kind == Pattern::Kind::Binding && p->binds_reference &&
                 TypeTable::known(p->local->type)->is_mutable;
    if (p->element)
        found = found || borrows_mutably(p->element);
    for (const FieldPattern &f : p->fields)
        found = found || borrows_mutably(f.pattern);
    for (const Pattern *alternative : p->alternatives)
        found = found || borrows_mutably(alternative);
    return found;
}

/* ---- blocks ---- */

uint32_t FlowBuilder::block()
{
    const uint32_t id = flow.blocks.size();
    flow.blocks.push_back({});
    return id;
}

void FlowBuilder::begin(uint32_t id)
{
    current = nowhere;
    if (!flow.blocks[id].is_reached)
        return;
    current = id;
    flow.blocks[id].first = flow.events.size();
}

void FlowBuilder::edge(uint32_t to)
{
    if (current == nowhere)
        return;
    flow.blocks[to].is_reached = true;
    flow.edges.push_back({.from = current, .to = to});
}

void FlowBuilder::jump(uint32_t to)
{
    edge(to);
    stop();
}

FlowEvent *FlowBuilder::event(Event kind, uint32_t place, Location at,
                              bool is_implicit)
{
    if (current == nowhere)
        return nullptr;
    const bool is_change =
        kind == Event::Assign || kind == Event::Change || kind == Event::Move;
    flow.events.push_back(
        {.kind = kind,
         .place = place,
         .at = at,
         .is_implicit = is_implicit,
         .is_guarded = guard.last && is_change && is_guarded(kind, place)});
    flow.blocks[current].count++;
    return &flow.events[flow.events.size() - 1];
}

/* ---- places ---- */

uint32_t FlowBuilder::add(const FlowPlace &made)
{
    const uint32_t id = flow.places.size();
    flow.places.push_back(made);
    if (made.type && !made.regions.items)
        flow.places[id].regions = table.fresh(made.type).regions;
    if (made.parent) {
        FlowPlace &parent = flow.places[made.parent];
        flow.places[id].next = parent.first;
        parent.first = id;
    }
    return id;
}

uint32_t FlowBuilder::variable(Local *local)
{
    if (local->place < flow.places.size() &&
        flow.places[local->place].local == local)
        return local->place;
    local->place =
        add({.step = Step::Variable, .local = local, .type = local->type});
    return local->place;
}

uint32_t FlowBuilder::temporary(const FlowValue &v, Location at,
                                bool is_extended)
{
    const uint32_t made = add({.step = Step::Temporary,
                               .type = TypeTable::known(v.of.type),
                               .regions = v.of.regions,
                               .at = at});
    use(event(Event::Set, made, at), v);
    schedule(made, is_extended);
    return made;
}

uint32_t FlowBuilder::part(uint32_t parent, Step step, uint32_t number,
                           const Variant *variant, Type *type)
{
    /* (as a closure's capture names it) */
    if (variant && variant->adt && variant->adt->variants.count == 1)
        variant = nullptr;
    for (uint32_t id = flow.places[parent].first; id;
         id = flow.places[id].next) {
        const FlowPlace &known = flow.places[id];
        /* (a[1..] is not the a[0] that is there) */
        const bool is_same =
            step != Step::Index ||
            TypeTable::known(known.type)->is(Type::Kind::Slice) ==
                TypeTable::known(type)->is(Type::Kind::Slice);
        if (known.step == step && known.number == number &&
            known.variant == variant && is_same)
            return id;
    }
    /* (what a part of a type is said with is that of the whole) */
    const RegionType whole = type_of(parent);
    const Type *of = TypeTable::known(whole.type);
    RegionType own;
    switch (step) {
    case Step::Field:
        if (of->is(Type::Kind::Adt) && !variant)
            own = table.field(whole, of->adt->variants[0], number, type);
        else if (of->is(Type::Kind::Adt))
            own = table.field(whole, *variant, number, type);
        else if (of->is(Type::Kind::Tuple))
            own = table.argument(whole, number);
        break;
    case Step::Dereference:
        own = table.target(whole, type);
        break;
    case Step::Element:
    case Step::Index:
        if (of->is(Type::Kind::Array) || of->is(Type::Kind::Slice))
            own = {.type = type, .regions = whole.regions};
        break;
    default:
        break;
    }
    if (own.regions.count != table.count_of(type))
        own = table.fresh(type);
    return add({.step = step,
                .parent = parent,
                .number = number,
                .variant = variant,
                .type = type,
                .regions = own.regions});
}

uint32_t FlowBuilder::dereferenced(uint32_t place)
{
    Type *t = TypeTable::known(flow.places[place].type);
    Type *to = t->element;
    if (program.is_box(*t))
        to = t->arguments[0];
    return part(place, Step::Dereference, 0, nullptr, TypeTable::known(to));
}

uint32_t FlowBuilder::peeled(uint32_t place, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
        place = dereferenced(place);
    return place;
}

uint32_t FlowBuilder::captured(const Capture &c)
{
    uint32_t place = variable(c.local);
    for (const PlaceStep &step : c.steps) {
        Step kind = Step::Field;
        if (step.is_dereference)
            kind = Step::Dereference;
        place =
            part(place, kind, step.field, nullptr, TypeTable::known(step.type));
    }
    return place;
}

bool FlowBuilder::is_place(const Expression *e)
{
    switch (e->kind) {
    case Kind::Path:
        return e->local || (e->constant && e->constant->is_static);
    case Kind::Field:
        return e->peeled || is_place(e->left);
    case Kind::Index:
    case Kind::Dereference:
        return true;
    default:
        return false;
    }
}

uint32_t FlowBuilder::place_of(Expression *e, Use use)
{
    if (e->adjustment != Adjustment::None ||
        (e->kind != Kind::Field && !is_place(e))) {
        const FlowValue v = value(e);
        const uint32_t made = temporary(v, e->at, e->is_extended);
        /* (a constant is there for good, and so is `&mut []`) */
        if ((use == Use::Read ||
             (e->kind == Kind::Array && e->items.empty())) &&
            is_there(e)) {
            scheduled.pop_back();
            flow.places[made].is_promoted = true;
        }
        return made;
    }
    Type *t = TypeTable::known(e->type);
    if (e->kind == Kind::Path) {
        if (e->local)
            return variable(e->local);
        return add({.step = Step::Static,
                    .constant = e->constant,
                    .type = t,
                    .regions = constant_type(*e->constant, t).regions});
    }
    if (e->kind == Kind::Field)
        return part(place_of(e->left, e->peeled, use), Step::Field, e->field,
                    nullptr, t);
    const uint32_t from = place_of(e->left, e->peeled, use);
    if (!e->callee) {
        if (e->kind == Kind::Dereference)
            return part(from, Step::Dereference, 0, nullptr, t);
        static_cast<void>(value(e->right));
        return part(from, Step::Index, 0, nullptr, t);
    }
    /* (index and deref take a reference to it, and give one; what the index
       is comes after that) */
    OwnedArray<FlowValue> arguments;
    arguments.push_back(borrowed(from, use == Use::Write, e->left->at, true));
    if (e->kind == Kind::Index)
        arguments.push_back(value(e->right));
    return dereferenced(
        temporary(called(e->callee, arguments,
                         types.reference(t, use == Use::Write), e->at),
                  e->at, e->is_extended));
}

uint32_t FlowBuilder::matched(Expression *e, bool is_changed)
{
    if (e->adjustment != Adjustment::None || e->is_reborrowed || !is_place(e))
        return temporary(value(e), e->at, e->is_extended);
    Use use = Use::Read;
    if (is_changed)
        use = Use::Write;
    const uint32_t place = place_of(e, use);
    /* (even `match x { _ => {} }` uses x) */
    uint32_t root = place;
    while (flow.places[root].parent)
        root = flow.places[root].parent;
    if (flow.places[root].step == Step::Variable &&
        binding_cause != Cause::Other)
        flow.places[root].local->is_read = true;
    return place;
}

/* ---- values ---- */

FlowValue FlowBuilder::held(const RegionType &of)
{
    FlowValue made{.of = of};
    if (!of.regions.empty())
        made.place =
            add({.type = TypeTable::known(of.type), .regions = of.regions});
    return made;
}

/* what the variable that the place is a part of has */
FlowValue FlowBuilder::whole_of(uint32_t place)
{
    while (flow.places[place].parent)
        place = flow.places[place].parent;
    if (flow.places[place].regions.empty())
        return {.of = type_of(place)};
    return {.of = type_of(place), .place = place};
}

void FlowBuilder::use(FlowEvent *by, const FlowValue &v)
{
    if (!by || !v.place)
        return;
    if (!by->use_count)
        by->first_use = flow.uses.size();
    flow.uses.push_back(v.place);
    by->use_count++;
}

FlowValue FlowBuilder::made(const RegionType &of,
                            const OwnedArray<FlowValue> &from, Location at)
{
    const FlowValue result = held(of);
    bool is_needed = result.place != 0;
    for (const FlowValue &v : from)
        is_needed = is_needed || v.place;
    if (!is_needed)
        return result;
    if (FlowEvent *by = event(Event::Make, 0, at)) {
        by->result = result.place;
        for (const FlowValue &v : from)
            use(by, v);
    }
    return result;
}

FlowValue FlowBuilder::used(Event how, uint32_t place, Location at,
                            bool is_implicit)
{
    const FlowValue result = held(type_of(place));
    if (FlowEvent *by = event(how, place, at, is_implicit))
        by->result = result.place;
    if (how == Event::Copy && current != nowhere)
        table.require_copy(result.of, at);
    return result;
}

/* what is behind a shared reference or a pointer may be used whatever is lent
   of it; and a static is always there */
bool FlowBuilder::can_lend(uint32_t place) const
{
    for (uint32_t id = place; id; id = flow.places[id].parent) {
        const FlowPlace &p = flow.places[id];
        if (p.step == Step::Static)
            return false;
        if (p.step != Step::Dereference)
            continue;
        const Type *through = TypeTable::known(flow.places[p.parent].type);
        if (!program.is_box(*through) && !through->is_mutable)
            return false;
        if (through->is(Type::Kind::Pointer))
            return false;
    }
    return true;
}

/* a reference to it lives no longer than those that lead there */
void FlowBuilder::reborrow(uint32_t place, uint32_t region, Location at)
{
    for (uint32_t id = place; id; id = flow.places[id].parent) {
        for (const Captured &c : captures) {
            if (c.place != id)
                continue;
            if (c.region)
                outlives(c.region, region, at, Cause::Other);
            if ((!c.region || c.is_changed) && table.called_with)
                outlives(table.called_with, region, at, Cause::Other);
            return;
        }
        const FlowPlace &p = flow.places[id];
        if (p.step != Step::Dereference)
            continue;
        const FlowPlace &from = flow.places[p.parent];
        const Type *through = TypeTable::known(from.type);
        if (through->is(Type::Kind::Pointer))
            return;
        if (!through->is(Type::Kind::Reference))
            continue;
        outlives(from.regions[0], region, at, Cause::Other);
        if (!through->is_mutable)
            return;
    }
}

FlowValue FlowBuilder::borrowed(uint32_t place, bool is_mutable, Location at,
                                bool is_implicit)
{
    const uint32_t region = table.fresh();
    OwnedArray<uint32_t> own;
    own.push_back(region);
    for (const uint32_t inner : flow.places[place].regions)
        own.push_back(inner);
    const FlowValue result =
        held({.type = types.reference(flow.places[place].type, is_mutable),
              .regions = program.unit.pool.list(own)});
    /* (what a reference leads to lives as long as it) */
    if (current != nowhere)
        table.outlives(type_of(place), region, at, Cause::Other);
    reborrow(place, region, at);
    Event how = Event::Borrow;
    if (is_mutable)
        how = Event::Change;
    FlowEvent *by = event(how, place, at, is_implicit);
    if (!by)
        return result;
    by->result = result.place;
    if (!can_lend(place))
        return result;
    by->loan = flow.loans.size();
    flow.loans.push_back({.place = place,
                          .region = region,
                          .event = flow.events.size() - 1,
                          .is_mutable = is_mutable,
                          .at = at});
    return result;
}

/* reference.type-coercions */
FlowValue FlowBuilder::coerced(const FlowValue &v, Type *to, Location at)
{
    to = TypeTable::known(to);
    const uint32_t wanted = table.count_of(to);
    Type *from = TypeTable::known(v.of.type);
    if (!wanted && !v.place)
        return v;
    Type *leads = to;
    uint32_t first = 0;
    if (to->is(Type::Kind::Reference) || to->is(Type::Kind::Pointer)) {
        leads = TypeTable::known(to->element);
    } else if (to->is(Type::Kind::Adt)) {
        first = to->adt->generics.lifetimes.count;
        if (!to->arguments.empty())
            leads = TypeTable::known(to->arguments[0]);
    }
    if (to->is(Type::Kind::Reference))
        first = 1;
    OwnedArray<FlowValue> one;
    one.push_back(v);
    if (!leads->is(Type::Kind::Object)) {
        /* (&[T; 2] as &[T]: they are the same ones) */
        if (v.of.regions.count == wanted)
            return {.of = {.type = to, .regions = v.of.regions},
                    .place = v.place};
        return made(table.fresh(to), one, at);
    }
    const RegionType result = table.fresh(to);
    uint32_t own = 0;
    Type *led = from->element;
    if (!led && !from->arguments.empty())
        led = from->arguments[0];
    if (led)
        led = TypeTable::known(led);
    const uint32_t of_object = table.count_of(leads);
    const bool is_same = led && led->is(Type::Kind::Object) &&
                         led->trait == TypeTable::known(leads)->trait;
    if (led && !is_same && leads->trait && current != nowhere &&
        first + of_object <= result.regions.count &&
        (from->element || program.is_box(*from)))
        table.coerced.push_back({.of = table.target(v.of, led),
                                 .to = result.part(first, leads, of_object),
                                 .at = at});
    if (is_same && result.regions.count == v.of.regions.count) {
        relate(v.of, result, at, Cause::Usage);
        return made(result, one, at);
    }
    if (from->is(Type::Kind::Reference)) {
        /* (a pointer does not say how long) */
        if (first == 1)
            outlives(v.of.regions[0], result.regions[0], at, Cause::Other);
        own = 1;
    }
    const uint32_t left = v.of.regions.count - own;
    /* (dyn A as dyn B, which is one of A's supertraits) */
    if (led && led->is(Type::Kind::Object) && left) {
        outlives(v.of.regions[own], result.regions[first], at, Cause::Usage);
        return made(result, one, at);
    }
    if (led && left && table.count_of(led) == left) {
        if (current != nowhere)
            table.outlives(v.of.part(own, led, left), result.regions[first], at,
                           Cause::Usage);
        return made(result, one, at);
    }
    for (uint32_t i = own; i < v.of.regions.count; i++)
        outlives(v.of.regions[i], result.regions[first], at, Cause::Usage);
    return made(result, one, at);
}

/* a `&mut T`, which is borrowed from again where it goes */
static bool is_mutable_reference(const Expression *e)
{
    const Type *t = TypeTable::known(e->type);
    return t->is(Type::Kind::Reference) && t->is_mutable;
}

/* whose value is the one of a branch, which says itself where it goes */
static bool is_joined(const Expression *e)
{
    while (e->kind == Kind::Block && !e->adjusted && e->block->tail)
        e = e->block->tail;
    return (e->kind == Kind::If || e->kind == Kind::Match) && !e->adjusted &&
           !is_mutable_reference(e);
}

/* where the value of a block, or of what it is, is written */
static Location value_at(const Expression *e)
{
    while (e->kind == Kind::Block && e->block->tail)
        e = e->block->tail;
    return e->at;
}

/* `cause`, unless a branch of e has said so already */
static Cause cause_of(const Expression *e, Cause cause)
{
    if (e && is_joined(e))
        return Cause::Other;
    return cause;
}

/* where it is written, not where its operator is */
static Location start_of(const Expression *e)
{
    while (e->left && e->left->at.at < e->at.at &&
           e->left->at.expansion == e->at.expansion)
        e = e->left;
    return e->at;
}

void FlowBuilder::lead_as(const RegionType &from, const RegionType &to,
                          Location at)
{
    const Type *a = TypeTable::known(from.type);
    if (!a->element || to.regions.empty())
        return;
    RegionType led = table.target(from, TypeTable::known(a->element));
    if (led.regions.count == to.regions.count)
        relate({.type = to.type, .regions = led.regions}, to, at, Cause::Usage);
}

FlowValue FlowBuilder::adjusted(const Expression *e, const FlowValue &v)
{
    if (!e->adjusted)
        return v;
    OwnedArray<FlowValue> one;
    one.push_back(v);
    if (e->adjustment == Adjustment::None) {
        /* (a reference as a pointer lends no longer) */
        if (!TypeTable::known(e->adjusted)->is(Type::Kind::Pointer))
            return v;
        const RegionType pointer = table.fresh(e->adjusted);
        lead_as(v.of, pointer, e->at);
        return made(pointer, one, e->at);
    }
    RegionType to = v.of;
    switch (e->adjustment) {
    case Adjustment::Read:
        for (uint32_t i = 0; i < e->adjusted_count; i++)
            to = table.target(
                to, TypeTable::known(TypeTable::known(to.type)->element));
        if (to.regions.count == v.of.regions.count)
            return v;
        return made(to, one, e->at);
    case Adjustment::Unsize:
        return coerced(v, e->adjusted, e->at);
    case Adjustment::Dereference: {
        to = table.fresh(e->adjusted);
        RegionType from = v.of;
        /* (what is behind a `&&A` may be there longer than the `&A`) */
        while (from.regions.count > to.regions.count) {
            const Type *t = TypeTable::known(from.type);
            if (!t->is(Type::Kind::Reference))
                break;
            Type *inner = TypeTable::known(t->element);
            if (!inner->is(Type::Kind::Reference) || inner->is_mutable)
                break;
            from = table.target(from, inner);
        }
        if (to.regions.empty() || from.regions.empty())
            return made(to, one, e->at);
        if (to.regions.count == from.regions.count)
            relate(from, {.type = from.type, .regions = to.regions}, e->at,
                   Cause::Other);
        else
            outlives(from.regions[0], to.regions[0], e->at, Cause::Other);
        return made(to, one, e->at);
    }
    case Adjustment::Share:
        to = table.fresh(e->adjusted);
        if (!to.regions.empty() && !v.of.regions.empty())
            outlives(v.of.regions[0], to.regions[0], e->at, Cause::Other);
        return made(to, one, e->at);
    case Adjustment::FunctionValue:
        return made(pointer_to(e), one, e->at);
    default:
        return made(table.fresh(e->adjusted), one, e->at);
    }
}

FlowValue FlowBuilder::joined(Type *t)
{
    t = TypeTable::known(t);
    if (t->is(Type::Kind::Never))
        return {.of = {.type = t}};
    return held(table.fresh(t));
}

void FlowBuilder::settle(const FlowValue &v, const FlowValue &into, Location at,
                         Cause cause)
{
    if (current == nowhere || (!v.place && !into.place))
        return;
    relate(v.of, into.of, at, cause);
    if (FlowEvent *by = event(Event::Make, 0, at)) {
        by->result = into.place;
        use(by, v);
    }
}

/* the `&mut` that was just made is one from the call on */
void FlowBuilder::lent_later(FlowValue &v)
{
    if (current == nowhere)
        return;
    FlowEvent &lent = flow.events.back();
    lent.is_kept = lent.kind == Event::Change;
    v.loan = lent.loan;
    if (v.loan)
        flow.loans[v.loan].is_receiver = true;
}

FlowValue FlowBuilder::argument(Expression *e)
{
    /* (a `&mut _` is adjusted to what it was found to be: the same) */
    const bool is_other =
        e->adjusted &&
        (is_adjusted_to_shared(*e) ||
         !TypeTable::known(e->adjusted)->is(Type::Kind::Reference));
    const bool is_lent = e->is_reborrowed && !is_other && is_place(e) &&
                         !TypeTable::known(e->type)->is(Type::Kind::Adt) &&
                         e->adjustment == Adjustment::None;
    FlowValue v = value(e);
    if (is_lent)
        lent_later(v);
    return v;
}

RegionType FlowBuilder::constant_type(const Constant &c, Type *t)
{
    if (!c.annotation || !c.type || TypeTable::known(c.type) != t)
        return table.fixed(t);
    OwnedArray<uint32_t> all;
    for (uint32_t region : table.convert(*c.annotation, t, names).regions) {
        if (!(region & bound_region))
            region = static_region;
        all.push_back(region);
    }
    return {.type = t, .regions = program.unit.pool.list(all)};
}

/* A::<'a>::B, <T as A<'a>>::B */
FlowValue FlowBuilder::associated_constant(const Expression *e)
{
    RegionType gives = table.fresh(e->type);
    if (current != nowhere) {
        const RegionSignature of = table.signature(e->callee, false, e->at);
        table.name_arguments(of, *e->path, names, e->at);
        table.require_bounds(of, e->at);
        if (of.result.regions.count == gives.regions.count)
            gives.regions = of.result.regions;
    }
    return made(gives, {}, e->at);
}

/* a function or closure as a fn pointer: the lifetimes that a call chooses are
   the pointer's own */
RegionType FlowBuilder::pointer_to(const Expression *e)
{
    const Type *t = TypeTable::known(e->type);
    OwnedArray<uint32_t> all;
    if (const ClosureRegions *known = table.known_closure(*t)) {
        for (const RegionType &parameter : known->parameters)
            for (const uint32_t region : parameter.regions)
                all.push_back(region);
        for (const uint32_t region : known->result.regions)
            all.push_back(region);
        all.push_back(known->binder);
    } else if (t->is(Type::Kind::Definition)) {
        const RegionSignature of = table.signature(e->type, false, e->at);
        table.require_bounds(of, e->at);
        table.pointer_to(*t->function, of, all);
    }
    if (all.size() != table.count_of(e->adjusted))
        return table.fresh(e->adjusted);
    return {.type = e->adjusted, .regions = program.unit.pool.list(all)};
}

/* a `for<'a>` or what may have one, as an argument */
static bool has_binder(const Path &bound)
{
    if (!bound.binder.empty() || bound.last().is_parenthesized)
        return true;
    bool found = false;
    for (const TypeSyntax *argument : bound.last().arguments)
        found = found || argument->kind == TypeSyntax::Kind::Function ||
                argument->kind == TypeSyntax::Kind::Object;
    return found;
}

/* T: for<'a> A<&'a u8> */
static bool has_binder(const Generics &all)
{
    for (const Generic &g : all)
        for (const Path *bound : g.bounds)
            if (has_binder(*bound))
                return true;
    for (const Predicate &p : all.predicates) {
        if (p.has_binder)
            return true;
        for (const Path *bound : p.bounds)
            if (has_binder(*bound))
                return true;
    }
    return false;
}

/* what a definition gives for those arguments */
/* a call of the function that the graph is of, for the same type if it is a
   trait's */
void FlowBuilder::note_recursion(Type *callee)
{
    const bool was_tail = std::exchange(is_tail, false);
    if (!definition || !callee || !callee->is(Type::Kind::Definition) ||
        current == nowhere ||
        callee->function->name != definition->function->name)
        return;
    const Function &own = *definition->function;
    if (callee->function != &own)
        callee = program.implementation_of(callee);
    if (!callee || callee->function != &own)
        return;
    if (own.trait)
        for (uint32_t i = 0; i <= own.trait->generics.count; i++)
            if (types.resolve(callee->arguments[i], true) !=
                types.resolve(definition->arguments[i], true))
                return;
    flow.own_calls.push_back({.block = current, .is_tail = was_tail});
}

FlowValue FlowBuilder::called(Type *callee,
                              const OwnedArray<FlowValue> &arguments,
                              Type *result, Location at, const Path *path,
                              const PathSegment *method)
{
    note_recursion(callee);
    bool is_needed = table.count_of(result) != 0;
    for (const FlowValue &v : arguments)
        is_needed = is_needed || v.place;
    if (callee && callee->is(Type::Kind::Definition)) {
        for (Type *argument : callee->arguments)
            is_needed = is_needed || table.count_of(argument);
        is_needed = is_needed || has_binder(callee->function->generics);
    }
    if (!is_needed)
        return {.of = {.type = result}};
    RegionType gives = table.fresh(result);
    if (callee && callee->is(Type::Kind::Definition)) {
        const RegionSignature of = table.signature(callee, false, at);
        if (path)
            table.name_arguments(of, *path, names, at);
        if (method)
            table.name_arguments(of, *method, names, at);
        for (uint32_t i = 0; i < arguments.size() && i < of.parameters.count;
             i++)
            relate(arguments[i].of, of.parameters[i], at, Cause::Argument);
        table.require_bounds(of, at);
        if (of.result.regions.count == gives.regions.count)
            gives.regions = of.result.regions;
    }
    /* (a receiver lent as `&mut` is so from here on) */
    for (const FlowValue &v : arguments) {
        if (!v.loan)
            continue;
        const FlowLoan loan = flow.loans[v.loan];
        FlowEvent *by = event(Event::Activate, loan.place, loan.at);
        if (!by)
            continue;
        by->loan = v.loan;
        flow.loans[v.loan].active_from = flow.events.size() - 1;
    }
    return made(gives, arguments, at);
}

bool FlowBuilder::has_part(const Expression *e, bool is_cell) const
{
    if (!e->type)
        return false;
    const Type *t = TypeTable::known(e->type);
    if (has_no_element(*t))
        return false;
    if (is_cell) {
        if (!program.has_cell(types.erase(e->type)))
            return false;
    } else if (!program.is_dropped(e->type)) {
        return false;
    }
    if (t->is(Type::Kind::Adt)) {
        if (t->adt->is_union ||
            (!is_cell && program.has_destructor(types.erase(e->type))))
            return true;
    }
    bool found = false;
    switch (e->kind) {
    case Kind::Path:
        if (e->constant && !e->constant->is_static && e->constant->value)
            return has_part(e->constant->value, is_cell);
        return false;
    case Kind::Constant:
    case Kind::Repeat:
        return has_part(e->left, is_cell);
    case Kind::Struct:
        for (const FieldValue &field : e->fields)
            found = found || has_part(field.value, is_cell);
        return found;
    case Kind::Block:
        return e->block->tail && has_part(e->block->tail, is_cell);
    case Kind::Call:
        /* (Cell::new) */
        if (!e->variant)
            return true;
        break;
    case Kind::Tuple:
    case Kind::Array:
        break;
    default:
        return false;
    }
    for (const Expression *item : e->items)
        found = found || has_part(item, is_cell);
    return found;
}

/* a static, or a part of one, which only another static may be made of */
bool FlowBuilder::is_foreign_static(const Expression *e) const
{
    while (e->kind == Kind::Field && !e->peeled)
        e = e->left;
    return !is_constant && e->kind == Kind::Path && !e->local && e->constant &&
           e->constant->is_static;
}

/* reference.destructors.scope.const-promotion: it is there as long as the
   program is.  (what is not sure is one) */
bool FlowBuilder::is_promoted(const Expression *e) const
{
    if (e->adjustment == Adjustment::Read ||
        e->adjustment == Adjustment::Dereference)
        return false;
    /* ([a; 0]: a is dropped where it is) */
    if (e->kind == Kind::Repeat && has_no_element(*TypeTable::known(e->type)))
        return true;
    bool found = true;
    switch (e->kind) {
    case Kind::Integer:
    case Kind::Float:
    case Kind::Bool:
    case Kind::Character:
    case Kind::String:
    case Kind::ByteString:
    case Kind::CString:
    case Kind::Constant:
        return true;
    case Kind::Path:
        return !e->local && !is_foreign_static(e);
    case Kind::Closure:
        return TypeTable::known(e->type)->closure->captures.empty();
    case Kind::Borrow:
        return (!e->is_mutable ||
                (e->left->kind == Kind::Array && e->left->items.empty())) &&
               !is_foreign_static(e->left) && is_there(e->left);
    case Kind::Block:
        return e->block->statements.empty() && e->block->tail &&
               is_promoted(e->block->tail);
    case Kind::Call:
        /* (all that a constant's own value calls is) */
        if (!e->variant &&
            !(e->callee && (e->callee->function->is_promotable ||
                            (is_constant && e->callee->function->is_constant))))
            return false;
        break;
    case Kind::MethodCall:
        if (!is_constant || !e->callee || !e->callee->function->is_constant ||
            e->borrows_mutable)
            return false;
        break;
    case Kind::Binary:
    case Kind::Negate:
    case Kind::Not:
    case Kind::LogicalAnd:
    case Kind::LogicalOr:
        if (e->callee ||
            ((e->op == Operator::Divide || e->op == Operator::Remainder) &&
             e->right->kind == Kind::Integer && !e->right->value))
            return false;
        break;
    case Kind::Field:
        if (!e->peeled && e->left->type) {
            const Type *t = TypeTable::known(e->left->type);
            if (t->is(Type::Kind::Adt) && t->adt->is_union)
                return false;
        }
        break;
    case Kind::Tuple:
    case Kind::Array:
    case Kind::Struct:
    case Kind::Range:
    case Kind::Index:
    case Kind::Cast:
    case Kind::Repeat:
        break;
    default:
        return false;
    }
    for (const Expression *operand : {e->left, e->right})
        if (operand && e->kind != Kind::Call)
            found = found && is_promoted(operand);
    for (const Expression *item : e->items)
        found = found && is_promoted(item);
    for (const FieldValue &field : e->fields)
        found = found && is_promoted(field.value);
    return found;
}

/* ---- scopes ---- */

void FlowBuilder::schedule(uint32_t place, bool is_extended)
{
    /* (what a constant's value refers to is there for good) */
    scheduled.push_back({.place = place, .is_extended = is_extended});
}

void FlowBuilder::end(uint32_t first, uint32_t last, bool all)
{
    for (uint32_t i = last; i-- > first;) {
        if (scheduled[i].is_extended && (!all || is_constant))
            continue;
        const uint32_t place = scheduled[i].place;
        const FlowPlace &p = flow.places[place];
        if (FlowEvent *by = event(Event::Dead, place, p.at))
            by->drops = program.is_dropped(p.type);
    }
}

void FlowBuilder::unwind()
{
    const uint32_t before = flow.events.size();
    end(0, scheduled.size(), true);
    for (uint32_t i = before; i < flow.events.size(); i++)
        flow.events[i].is_unwinding = true;
}

void FlowBuilder::end_scope(uint32_t first)
{
    end(first, scheduled.size(), false);
    uint32_t kept = first;
    for (uint32_t i = first; i < scheduled.size(); i++)
        if (scheduled[i].is_extended)
            scheduled[kept++] = scheduled[i];
    scheduled.resize(kept);
}

/* ---- expressions ---- */

/* a copy of the place, of a Reborrow type, which is lent as long as it is
   there */
FlowValue FlowBuilder::lent_whole(uint32_t place, bool is_mutable, Location at)
{
    const RegionType of = type_of(place);
    const FlowValue lent = borrowed(place, is_mutable, at, false);
    if (current != nowhere)
        flow.events.back().is_copied = true;
    const RegionType whole = table.fresh(of.type);
    if (whole.regions.empty())
        return held(whole);
    outlives(lent.of.regions[0], whole.regions[0], at, Cause::Other);
    relate(of, whole, at, Cause::Other);
    OwnedArray<FlowValue> one;
    one.push_back(lent);
    return made(whole, one, at);
}

/* the value of a place */
FlowValue FlowBuilder::used_place(Expression *e)
{
    const Adjustment how = e->adjustment;
    e->adjustment = Adjustment::None;
    Use use = Use::Read;
    if (how != Adjustment::Read && e->is_reborrowed)
        use = Use::Write;
    const uint32_t place = place_of(e, use);
    FlowValue found;
    if (use == Use::Write && TypeTable::known(e->type)->is(Type::Kind::Adt)) {
        found = lent_whole(place, how != Adjustment::Share, e->at);
    } else if (use == Use::Write) {
        /* (a `&mut T` as a `&T` or a `*const T`) */
        const bool is_shared = is_adjusted_to_shared(*e);
        found = borrowed(dereferenced(place), !is_shared, e->at, false);
    } else if (how == Adjustment::Read || program.is_copy(e->type)) {
        found = used(Event::Copy, place, e->at);
    } else {
        found = used(Event::Move, place, e->at);
        e->moves_away = true;
    }
    e->adjustment = how;
    return found;
}

/* all that they borrow, in one */
/* the `dyn A` at the end of what a pointer leads to */
RegionType FlowBuilder::object_behind(const RegionType &pointer)
{
    constexpr uint32_t deepest = 20;
    RegionType of = table.target(
        pointer, TypeTable::known(TypeTable::known(pointer.type)->element));
    for (uint32_t i = 0; i < deepest; i++) {
        Type *t = TypeTable::known(of.type);
        if (t->is(Type::Kind::Object))
            return of;
        if (t->is(Type::Kind::Tuple) && !t->arguments.empty()) {
            of = table.argument(of, t->arguments.count - 1);
            continue;
        }
        if (!t->is(Type::Kind::Adt) || t->adt->variants.count != 1 ||
            t->adt->variants[0].fields.empty())
            return {};
        const Variant &v = t->adt->variants[0];
        const uint32_t last = v.fields.count - 1;
        of = table.field(of, v, last,
                         TypeTable::known(program.field_type(t, v, last)));
    }
    return {};
}

/* *mut A as *mut B: what they lead to says nothing, but for a `dyn A` */
void FlowBuilder::cast_pointer(const RegionType &from, const RegionType &to,
                               Location at)
{
    const RegionType a = object_behind(from), b = object_behind(to);
    if (!a.type || !b.type)
        return;
    if (a.regions.count == b.regions.count &&
        TypeTable::known(a.type)->trait == TypeTable::known(b.type)->trait) {
        /* (what a `_` is there is known later) */
        if (current != nowhere)
            table.coerced.push_back({.of = a, .to = b, .at = at});
    } else
        outlives(a.regions[0], b.regions[0], at, Cause::Usage);
}

/* e, an `await` or a `yield` whose operand is evaluated */
void FlowBuilder::stop_at(const Expression &e)
{
    if (current == nowhere)
        return;
    OwnedArray<Type *> all;
    /* (what `format_args!` makes of its operands is made after all of them) */
    for (Type *t : waiting)
        if (!program.is_lang(*TypeTable::known(t), "format_argument"))
            all.push_back(t);
    if (e.kind == Kind::Await && e.more().helpers[0])
        all.push_back(program.signature_of(e.more().helpers[0]).result);
    else if (e.kind == Kind::Await)
        all.push_back(e.left->type);
    flow.stops.push_back({.block = current,
                          .event = flow.events.size(),
                          .types = program.unit.pool.list(all)});
}

FlowValue FlowBuilder::operands(Expression *e)
{
    OwnedArray<FlowValue> all;
    const uint32_t before = waiting.size();
    for (Expression *operand : {e->left, e->right, e->third})
        if (operand) {
            all.push_back(value(operand));
            waiting.push_back(operand->type);
        }
    for (Expression *item : e->items) {
        all.push_back(value(item));
        waiting.push_back(item->type);
    }
    waiting.resize(before);
    if (e->kind == Kind::Await || e->kind == Kind::Yield)
        stop_at(*e);
    RegionType whole = table.fresh(e->type);
    if (e->kind == Kind::Yield && resumed.regions.count == whole.regions.count)
        relate(resumed, whole, e->at, Cause::Usage);
    if (e->kind == Kind::Cast && e->annotation) {
        whole = table.convert(*e->annotation, TypeTable::known(e->type), names);
        table.require_formed(whole, e->annotation->at);
    }
    Type *t = TypeTable::known(e->type);
    if (e->kind == Kind::Tuple) {
        for (uint32_t i = 0; i < all.size(); i++)
            relate(all[i].of, table.argument(whole, i), e->items[i]->at,
                   Cause::Usage);
    } else if (e->kind == Kind::Array) {
        for (uint32_t i = 0; i < all.size(); i++)
            relate(all[i].of, table.element(whole), e->items[i]->at,
                   Cause::Usage);
    } else if (e->kind == Kind::Range && !t->arguments.empty()) {
        for (const FlowValue &end : all)
            relate(end.of, table.argument(whole, 0), e->at, Cause::Usage);
    } else if (all.size() == 1 && e->kind != Kind::Yield &&
               e->kind != Kind::Await && t->is(Type::Kind::Pointer) &&
               all[0].of.type &&
               TypeTable::known(all[0].of.type)->is(Type::Kind::Pointer)) {
        cast_pointer(all[0].of, whole, start_of(e));
    } else if (e->kind == Kind::Cast && t->is(Type::Kind::Pointer) &&
               all[0].of.type &&
               TypeTable::known(all[0].of.type)->is(Type::Kind::Reference)) {
        lead_as(all[0].of, whole, start_of(e));
    } else if (all.size() == 1 && e->kind != Kind::Yield &&
               e->kind != Kind::Await &&
               all[0].of.regions.count == whole.regions.count) {
        /* (a cast, a Box) */
        relate({.type = t, .regions = all[0].of.regions}, whole, start_of(e),
               Cause::Usage);
    }
    return made(whole, all, e->at);
}

void FlowBuilder::add_arguments(const Expression &call,
                                OwnedArray<FlowValue> &out)
{
    const uint32_t before = waiting.size();
    const bool outer = std::exchange(is_argument, true);
    for (Expression *item : call.items) {
        out.push_back(argument(item));
        waiting.push_back(item->type);
    }
    is_argument = outer;
    waiting.resize(before);
}

/* what is called by a Fn trait is used as that trait says */
/* the arguments of the call are made.  That of a `become`: all that is here
   ends */
void FlowBuilder::end_before(const Expression *call)
{
    if (call != becomes)
        return;
    becomes = nullptr;
    is_tail = true;
    end(0, scheduled.size(), true);
}

FlowValue FlowBuilder::call(Expression *e)
{
    OwnedArray<FlowValue> arguments;
    if (e->variant || e->callee) {
        add_arguments(*e, arguments);
        end_before(e);
        if (e->callee)
            return called(e->callee, arguments, e->type, start_of(e),
                          e->left->path);
        RegionType whole = table.fresh(e->type);
        if (e->left->path)
            whole = table.written(*e->left->path, e->type, names);
        table.require_formed(whole, e->left->at);
        Type *t = TypeTable::known(e->type);
        for (uint32_t i = 0; i < arguments.size(); i++)
            relate(arguments[i].of,
                   table.field(
                       whole, *e->variant, i,
                       TypeTable::known(program.field_type(t, *e->variant, i))),
                   e->items[i]->at, Cause::Usage);
        return made(whole, arguments, e->at);
    }
    uint32_t count = 0;
    Type *t = TypeTable::known(e->left->type);
    while (t->is(Type::Kind::Reference)) {
        t = TypeTable::known(t->element);
        count++;
    }
    Use use = e->calls_by;
    if (use == Use::Move && program.is_copy(t))
        use = Use::Read;
    FlowValue of;
    if (!is_place(e->left)) {
        of = value(e->left);
    } else {
        const Adjustment how = e->left->adjustment;
        e->left->adjustment = Adjustment::None;
        const uint32_t place = place_of(e->left, count, use);
        e->left->adjustment = how;
        if (use == Use::Move)
            of = used(Event::Move, place, e->left->at);
        else if (e == becomes)
            of = used(Event::Copy, place, e->left->at);
        else
            of = borrowed(place, use == Use::Write, e->left->at, true);
    }
    arguments.push_back(of);
    const bool outer = std::exchange(is_argument, true);
    for (Expression *item : e->items)
        arguments.push_back(value(item));
    is_argument = outer;
    end_before(e);
    const RegionType result = table.fresh(e->type);
    if (t->is(Type::Kind::Definition)) {
        const RegionSignature own = table.signature(t, false);
        for (uint32_t i = 1; i < arguments.size() && i <= own.parameters.count;
             i++)
            relate(arguments[i].of, own.parameters[i - 1], e->at,
                   Cause::Argument);
        table.require_bounds(own, e->at);
        relate(own.result, result, e->at, Cause::Other);
    }
    if (const ClosureRegions *known = table.known_closure(*t)) {
        const ClosureRegions own = table.instance(*known, Region::Kind::Found);
        for (uint32_t i = 1; i < arguments.size() && i <= own.parameters.count;
             i++)
            relate(arguments[i].of, own.parameters[i - 1], e->at,
                   Cause::Argument);
        relate(own.result, result, e->at, Cause::Other);
    }
    if (t->is(Type::Kind::Parameter) || t->is(Type::Kind::Object) ||
        program.is_box(*t))
        through_trait(e, of.of, arguments, result);
    if (t->is(Type::Kind::Function)) {
        while (TypeTable::known(of.of.type)->is(Type::Kind::Reference))
            of.of = table.target(
                of.of, TypeTable::known(TypeTable::known(of.of.type)->element));
        const RegionType own = table.instance(of.of);
        uint32_t first = 0;
        for (uint32_t i = 0; i < t->arguments.count; i++) {
            const uint32_t own_count = table.count_of(t->arguments[i]);
            if (i + 1 < arguments.size())
                relate(arguments[i + 1].of,
                       own.part(first, t->arguments[i], own_count), e->at,
                       Cause::Argument);
            first += own_count;
        }
        relate(own.part(first, t->element, table.count_of(t->element)), result,
               e->at, Cause::Other);
    }
    return made(result, arguments, e->at);
}

/* a call of a `F: Fn(A) -> B` or a `dyn Fn(A) -> B`, what `callee` leads to */
void FlowBuilder::through_trait(const Expression *e, RegionType callee,
                                const OwnedArray<FlowValue> &arguments,
                                const RegionType &result)
{
    if (current == nowhere)
        return;
    const Type *t = TypeTable::known(callee.type);
    while (t->is(Type::Kind::Reference) || program.is_box(*t)) {
        Type *leads = t->element;
        if (!leads)
            leads = t->arguments[0];
        callee = table.target(callee, TypeTable::known(leads));
        t = TypeTable::known(callee.type);
    }
    const CalledTypes own = table.called(callee);
    /* (the first of the arguments is what is called) */
    if (!own.result || own.parameters.count + 1 != arguments.size())
        return;
    const RegionType all{.regions = own.regions};
    uint32_t first = 0;
    for (uint32_t i = 0; i < own.parameters.count; i++) {
        Type *takes = own.parameters[i];
        const uint32_t count = table.count_of(takes);
        relate(arguments[i + 1].of, all.part(first, takes, count), start_of(e),
               Cause::Argument);
        first += count;
    }
    relate(all.part(first, own.result, table.count_of(own.result)), result,
           e->at, Cause::Other);
}

FlowValue FlowBuilder::method_call(Expression *e)
{
    OwnedArray<FlowValue> arguments;
    if (!is_argument && e->callee && e->callee->is(Type::Kind::Definition))
        flow.lent.push_back(e);
    if (e->borrows || e->borrows_mutable || e->peeled) {
        Use use = Use::Read;
        if (e->borrows_mutable)
            use = Use::Write;
        const uint32_t place = place_of(e->left, e->peeled, use);
        if (e->borrows || e->borrows_mutable) {
            arguments.push_back(
                borrowed(place, e->borrows_mutable, e->left->at, true));
            if (e->borrows_mutable)
                lent_later(arguments.back());
        } else if (program.is_copy(flow.places[place].type)) {
            /* (what is behind a reference, by value: a copy) */
            arguments.push_back(used(Event::Copy, place, e->left->at, true));
        } else {
            arguments.push_back(used(Event::Move, place, e->left->at, true));
        }
    } else {
        arguments.push_back(value(e->left));
    }
    waiting.push_back(e->left->type);
    add_arguments(*e, arguments);
    waiting.resize(waiting.size() - 1);
    end_before(e);
    return called(e->callee, arguments, e->type, start_of(e), nullptr,
                  e->method);
}

FlowValue FlowBuilder::closure(const Expression *e)
{
    Type *t = TypeTable::known(e->type);
    OwnedArray<FlowValue> all;
    OwnedArray<uint32_t> own;
    for (const Capture &c : t->closure->captures) {
        const uint32_t place = captured(c);
        FlowValue v;
        if (c.is_reference)
            v = borrowed(place, c.use == Use::Write, e->at, false);
        else if (program.is_copy(c.type))
            v = used(Event::Copy, place, e->at);
        else
            v = used(Event::Move, place, e->at);
        if (current != nowhere) {
            FlowEvent &by = flow.events.back();
            by.is_captured = true;
            if (by.loan) {
                flow.loans[by.loan].is_captured = true;
                flow.loans[by.loan].used_at = c.at;
                flow.loans[by.loan].is_unique = c.is_unique;
            }
        }
        for (const uint32_t region : v.of.regions)
            own.push_back(region);
        all.push_back(v);
    }
    RegionType whole{.type = t, .regions = program.unit.pool.list(own)};
    if (whole.regions.count != table.count_of(t))
        whole = table.fresh(t);
    Flow inner;
    FlowBuilder(program, table, inner).run_closure(*this, *t, whole);
    /* (its body has places for the same variables) */
    for (uint32_t id = 1; id < flow.places.size(); id++)
        if (Local *local = flow.places[id].local)
            local->place = id;
    return made(whole, all, e->at);
}

/* S { a: 1, ..base }: base's other fields are used */
FlowValue FlowBuilder::structure(Expression *e)
{
    RegionType whole = table.fresh(e->type);
    if (e->path)
        whole = table.written(*e->path, e->type, names);
    table.require_formed(whole, e->at);
    Type *t = TypeTable::known(e->type);
    OwnedArray<FlowValue> all;
    for (const FieldValue &f : e->fields) {
        all.push_back(value(f.value));
        for (uint32_t i = 0; i < e->variant->fields.count; i++)
            if (e->variant->fields[i].name == f.name)
                relate(all.back().of,
                       table.field(whole, *e->variant, i,
                                   TypeTable::known(
                                       program.field_type(t, *e->variant, i))),
                       f.value->at, Cause::Usage);
    }
    if (!e->left)
        return made(whole, all, e->at);
    uint32_t base = 0;
    if (e->left->adjustment == Adjustment::None && is_place(e->left))
        base = place_of(e->left, Use::Read);
    else
        base = temporary(value(e->left), e->left->at);
    for (uint32_t i = 0; i < e->variant->fields.count; i++) {
        bool is_given = false;
        for (const FieldValue &f : e->fields)
            is_given = is_given || f.name == e->variant->fields[i].name;
        if (is_given)
            continue;
        Type *field = program.field_type(t, *e->variant, i);
        Event how = Event::Move;
        if (program.is_copy(field))
            how = Event::Copy;
        const FlowValue v =
            used(how, part(base, Step::Field, i, nullptr, field), e->left->at);
        relate(v.of,
               table.field(whole, *e->variant, i, TypeTable::known(field)),
               e->left->at, Cause::Other);
        all.push_back(v);
    }
    return made(whole, all, e->at);
}

void FlowBuilder::assignment(Expression *e)
{
    const FlowValue v = value(e->right);
    /* (`_ = e`) */
    if (e->field)
        return;
    const uint32_t place = place_of(e->left, Use::Write);
    relate(v.of, type_of(place), start_of(e), Cause::Assignment);
    if (FlowEvent *by = event(Event::Assign, place, e->left->at)) {
        by->drops = program.is_dropped(flow.places[place].type);
        use(by, v);
    }
}

void FlowBuilder::compound(Expression *e)
{
    if (e->callee) {
        const uint32_t place = place_of(e->left, Use::Write);
        OwnedArray<FlowValue> arguments;
        arguments.push_back(borrowed(place, true, e->left->at, true));
        lent_later(arguments.back());
        arguments.push_back(value(e->right));
        static_cast<void>(called(e->callee, arguments, types.unit_type, e->at));
        return;
    }
    static_cast<void>(value(e->right));
    const uint32_t place = place_of(e->left, Use::Write);
    if (FlowEvent *before = event(Event::Copy, place, e->left->at))
        before->is_update = true;
    event(Event::Assign, place, e->left->at);
}

void FlowBuilder::condition(Expression *e, uint32_t yes, uint32_t no)
{
    if (e->adjustment == Adjustment::None) {
        if (e->kind == Kind::LogicalAnd || e->kind == Kind::LogicalOr) {
            const uint32_t next = block();
            if (e->kind == Kind::LogicalAnd)
                condition(e->left, next, no);
            else
                condition(e->left, yes, next);
            begin(next);
            condition(e->right, yes, no);
            return;
        }
        if (e->kind == Kind::Not && !e->callee) {
            condition(e->left, no, yes);
            return;
        }
        if (e->kind == Kind::Let) {
            const uint32_t place =
                matched(e->left, borrows_mutably(e->pattern));
            test(e->pattern, place, e->left->at, e->at);
            if (is_refutable(e->pattern)) {
                event(Event::Look, place, e->left->at);
                /* (what it binds is bound only where it matches) */
                const uint32_t taken = block();
                edge(no);
                jump(taken);
                begin(taken);
            }
            bind(e->pattern, place, e->left->at, Phase::All);
            jump(yes);
            return;
        }
    }
    /* (`!a.b()`: what the call is made of ends before the branches) */
    const uint32_t first = scheduled.size();
    static_cast<void>(value(e));
    end_scope(first);
    edge(yes);
    jump(no);
}

FlowValue FlowBuilder::branches(Expression *e)
{
    Cause cause = std::exchange(joins, Cause::Other);
    if (is_mutable_reference(e))
        cause = Cause::Other;
    const uint32_t yes = block(), no = block(), after = block();
    const uint32_t first = scheduled.size();
    const FlowValue result = joined(e->type);
    condition(e->left, yes, no);
    /* (until 2024 the condition's temporaries are there in `else`) */
    const uint32_t matched = scheduled.size();
    const bool ends_first =
        program.unit.edition_at(e->at, *names.in.module) >= 2024;
    begin(yes);
    joins = cause;
    settle(value(e->third), result, value_at(e->third),
           cause_of(e->third, cause));
    end(first, scheduled.size(), false);
    jump(after);
    begin(no);
    if (ends_first)
        end(first, matched, false);
    joins = cause;
    if (e->right)
        settle(value(e->right), result, value_at(e->right),
               cause_of(e->right, cause));
    joins = Cause::Other;
    if (!ends_first)
        end(first, matched, false);
    jump(after);
    begin(after);
    uint32_t kept = first;
    for (uint32_t i = first; i < scheduled.size(); i++)
        if (scheduled[i].is_extended)
            scheduled[kept++] = scheduled[i];
    scheduled.resize(kept);
    return result;
}

void FlowBuilder::short_circuit(Expression *e)
{
    const uint32_t yes = block(), no = block(), after = block();
    condition(e, yes, no);
    begin(yes);
    jump(after);
    begin(no);
    jump(after);
    begin(after);
}

/* the arm's guard has not changed what is matched */
void FlowBuilder::look_again(uint32_t place, Location at)
{
    while (flow.places[place].parent)
        place = flow.places[place].parent;
    const FlowPlace &root = flow.places[place];
    const Type *t = TypeTable::known(root.type);
    if (root.step == Step::Temporary && t->is(Type::Kind::Reference) &&
        !t->is_mutable)
        event(Event::Copy, place, at);
}

/* reference.expressions.match.guard: what the patterns ask of is not changed
   by a guard, and what they bind is not moved out of there */
bool FlowBuilder::is_guarded(Event kind, uint32_t place) const
{
    bool is_wrong = false;
    if (kind == Event::Move) {
        uint32_t root = place;
        while (flow.places[root].parent)
            root = flow.places[root].parent;
        for (uint32_t i = guard.first; i < guard.last; i++)
            is_wrong = is_wrong || scheduled[i].place == root;
    } else {
        for (uint32_t tested : guard.tested)
            for (; tested; tested = flow.places[tested].parent)
                is_wrong = is_wrong || tested == place;
    }
    return is_wrong;
}

FlowValue FlowBuilder::match(Expression *e)
{
    Cause cause = std::exchange(joins, Cause::Other);
    if (is_mutable_reference(e))
        cause = Cause::Other;
    const FlowValue result = joined(e->type);
    bool is_changed = false, is_looked_at = false, has_guard = false;
    for (const Arm &arm : e->arms) {
        is_changed = is_changed || borrows_mutably(arm.pattern);
        is_looked_at = is_looked_at || is_refutable(arm.pattern);
        has_guard = has_guard || arm.guard;
    }
    const uint32_t place = matched(e->left, is_changed);
    if (is_looked_at)
        event(Event::Look, place, e->left->at);
    OwnedArray<uint32_t> found;
    looked_at = &found;
    for (const Arm &arm : e->arms)
        if (has_guard)
            test(arm.pattern, place, e->left->at, e->at);
    looked_at = nullptr;
    const List<uint32_t> tested = program.unit.pool.list(found);
    const uint32_t after = block();
    for (uint32_t i = 0; i < e->arms.count; i++) {
        const Arm &arm = e->arms[i];
        const uint32_t taken = block(), next = block();
        test(arm.pattern, place, e->left->at, e->at);
        edge(taken);
        if (i + 1 < e->arms.count)
            edge(next);
        begin(taken);
        const uint32_t first = scheduled.size();
        if (arm.guard) {
            const uint32_t holds = block(), fails = block();
            bind(arm.pattern, place, e->left->at, Phase::Names);
            const Guard outer = std::exchange(
                guard,
                {.tested = tested, .first = first, .last = scheduled.size()});
            condition(arm.guard, holds, fails);
            guard = outer;
            /* (reference.expressions.match.guard: it is asked again for
               another alternative that matches) */
            begin(fails);
            if (has_alternatives(*arm.pattern))
                edge(taken);
            jump(next);
            begin(holds);
            look_again(place, e->left->at);
            bind(arm.pattern, place, e->left->at, Phase::Taken);
        } else {
            bind(arm.pattern, place, e->left->at, Phase::All);
        }
        joins = cause;
        settle(value(arm.body), result, value_at(arm.body),
               cause_of(arm.body, cause));
        joins = Cause::Other;
        if (!arm.keeps_temporaries)
            end_scope(first);
        jump(after);
        begin(next);
    }
    begin(after);
    return result;
}

FlowValue FlowBuilder::loop(Expression *e)
{
    const uint32_t head = block();
    const FlowLoop opened{.loop = e,
                          .next = head,
                          .end = block(),
                          .outer = loops,
                          .scheduled = scheduled.size(),
                          .result = joined(e->type)};
    jump(head);
    begin(head);
    loops = &opened;
    if (e->kind == Kind::Loop && !e->is_labeled_block) {
        /* (it may unwind, even if nothing in it does) */
        const uint32_t unwinds = block(), first = block();
        edge(unwinds);
        jump(first);
        begin(unwinds);
        flow.blocks[unwinds].is_panic = true;
        unwind();
        begin(first);
    }
    if (e->kind == Kind::While) {
        const uint32_t holds = block(), fails = block();
        condition(e->left, holds, fails);
        const uint32_t matched = scheduled.size();
        begin(fails);
        end(opened.scheduled, matched, false);
        jump(opened.end);
        begin(holds);
    }
    static_cast<void>(statements(e->block));
    leave_block(opened.scheduled, scheduled.size(), false);
    loops = opened.outer;
    jump(head);
    begin(opened.end);
    return opened.result;
}

void FlowBuilder::for_loop(Expression *e)
{
    OwnedArray<FlowValue> all;
    all.push_back(value(e->left));
    const uint32_t first = scheduled.size();
    /* what is iterated over, which into_iter gives */
    RegionType own = all[0].of;
    RegionType item = table.fresh(e->pattern->whole);
    if (!own.regions.empty()) {
        if (e->more().helpers[0] &&
            e->more().helpers[0]->is(Type::Kind::Definition)) {
            const RegionSignature of =
                table.signature(e->more().helpers[0], false);
            if (!of.parameters.empty())
                relate(own, of.parameters[0], e->left->at, Cause::Argument);
            table.require_bounds(of, e->left->at);
            own = of.result;
        }
        table.items(own, item, e->left->at);
    }
    const uint32_t from = temporary(made(own, all, e->left->at), e->left->at);
    const uint32_t head = block(), enters = block();
    const FlowLoop opened{.loop = e,
                          .next = head,
                          .end = block(),
                          .outer = loops,
                          .scheduled = scheduled.size()};
    jump(head);
    begin(head);
    const FlowValue next = held(item);
    if (FlowEvent *by = event(Event::Copy, from, e->left->at, true))
        by->result = next.place;
    edge(enters);
    jump(opened.end);
    begin(enters);
    bind(e->pattern, temporary(next, e->pattern->at), e->pattern->at,
         Phase::All);
    loops = &opened;
    static_cast<void>(statements(e->block));
    loops = opened.outer;
    end_scope(opened.scheduled);
    jump(head);
    begin(opened.end);
    end_scope(first);
}

void FlowBuilder::leave(const Expression *e, bool is_next)
{
    const FlowLoop *to = loops;
    while (e->loop && to && to->loop != e->loop)
        to = to->outer;
    if (!e->loop || !to) {
        end(0, scheduled.size(), true);
        jump(end_of_body);
        return;
    }
    /* (a labeled block's `super let`s are of what is around it) */
    uint32_t least = 2;
    if (e->is_labeled_block)
        least = 1;
    for (uint32_t i = scheduled.size(); i-- > to->scheduled;)
        if (!to->loop->is_labeled_block || scheduled[i].outlives < least)
            end(i, i + 1, true);
    if (is_next)
        jump(to->next);
    else
        jump(to->end);
}

/* a `break` or `return` with the value v */
void FlowBuilder::leave_with(const Expression *e, const FlowValue &v)
{
    const FlowLoop *to = loops;
    while (e->loop && to && to->loop != e->loop)
        to = to->outer;
    Location at = e->at;
    if (e->left)
        at = value_at(e->left);
    if (e->is_tail) {
        settle(v, returned, at, Cause::Return);
        jump(end_of_body);
        return;
    }
    if (!e->loop || !to)
        settle(v, returned, at, cause_of(e->left, Cause::Return));
    else
        settle(v, to->result, at, Cause::Other);
    leave(e, false);
}

FlowValue FlowBuilder::tried(Expression *e)
{
    OwnedArray<FlowValue> all;
    all.push_back(value(e->left));
    const uint32_t good = block(), bad = block();
    edge(good);
    jump(bad);
    begin(bad);
    leave(e, false);
    begin(good);
    /* (the first argument of an Option or a Result) */
    RegionType whole = table.fresh(e->type);
    const Type *t = TypeTable::known(e->left->type);
    if (e->left->adjusted)
        t = TypeTable::known(e->left->adjusted);
    if (t->is(Type::Kind::Adt) && t->adt->generics.lifetimes.empty() &&
        !t->arguments.empty() && !all[0].of.regions.empty()) {
        const RegionType first = table.argument(all[0].of, 0);
        if (first.regions.count == whole.regions.count)
            whole.regions = first.regions;
    }
    return made(whole, all, e->at);
}

static bool has_inferred(const TypeSyntax &t)
{
    bool found = t.kind == TypeSyntax::Kind::Inferred;
    if (t.element)
        found = found || has_inferred(*t.element);
    for (const TypeSyntax *element : t.elements)
        found = found || has_inferred(*element);
    if (t.kind == TypeSyntax::Kind::Path)
        for (const PathSegment &s : t.path->segments)
            for (const TypeSyntax *argument : s.arguments)
                found = found || has_inferred(*argument);
    return found;
}

void FlowBuilder::let(const Statement &s, bool is_extended)
{
    if (!s.value) {
        bind(s.pattern, 0, s.pattern->at, Phase::All);
        annotate(s);
        return;
    }
    const uint32_t before = scheduled.size();
    if (!s.is_super || is_extended)
        extend_temporaries(s.value);
    if (binds_by_reference(s.pattern))
        s.value->is_extended = true;
    if (s.pattern->kind == Pattern::Kind::Binding && is_joined(s.value)) {
        joins = Cause::Usage;
        binding_cause = Cause::Other;
    }
    /* (Parser::coroutine_body wrote it) */
    if (s.value->kind == Kind::Path && s.value->at.at == s.pattern->at.at &&
        s.value->at.expansion == s.pattern->at.expansion)
        binding_cause = Cause::Other;
    const uint32_t place = matched(s.value, borrows_mutably(s.pattern));
    joins = Cause::Other;
    if (is_refutable(s.pattern))
        event(Event::Look, place, s.value->at);
    /* (`let _ = *x`: x is used, though it may have moved) */
    else if (s.pattern->kind == Pattern::Kind::Wildcard)
        use(event(Event::Make, 0, s.value->at), whole_of(place));
    if (s.otherwise) {
        const uint32_t yes = block(), no = block();
        edge(yes);
        jump(no);
        begin(no);
        /* (the value's temporaries, the extended ones too, go before what is
           behind the else) */
        end(before, scheduled.size(), true);
        OwnedArray<FlowScheduled> temporaries;
        for (uint32_t i = before; i < scheduled.size(); i++)
            temporaries.push_back(scheduled[i]);
        scheduled.resize(before);
        static_cast<void>(statements(s.otherwise));
        end_scope(before);
        scheduled.resize(before);
        for (const FlowScheduled &one : temporaries)
            scheduled.push_back(one);
        begin(yes);
    }
    annotate(s);
    if (s.annotation) {
        const RegionType whole = type_of(place),
                         written =
                             table.convert(*s.annotation, whole.type, names);
        /* (what is implied of the value may have been needed for a `_`) */
        if (s.pattern->kind != Pattern::Kind::Binding &&
            !has_inferred(*s.annotation))
            table.require_formed(written, s.annotation->at);
        relate(whole, written, s.annotation->at, Cause::Usage);
        /* (the variables in the pattern are parts of that type) */
        if (flow.places[place].step == Step::Temporary)
            flow.places[place].regions = written.regions;
    }
    bind(s.pattern, place, s.value->at, Phase::All);
    if (s.pattern->kind == Pattern::Kind::Binding && !s.pattern->element &&
        !s.pattern->binds_reference &&
        flow.places[place].step == Step::Variable &&
        !program.is_copy(s.value->type))
        s.value->moves_away = true;
    binding_cause = Cause::Usage;
}

/* let x: T: the lifetimes that T names are x's */
void FlowBuilder::annotate(const Statement &s)
{
    if (!s.annotation || s.pattern->kind != Pattern::Kind::Binding ||
        !s.pattern->local)
        return;
    table.require_written(*s.annotation, names, s.annotation->at);
    const uint32_t place = variable(s.pattern->local);
    if (flow.places[place].regions.empty())
        return;
    flow.places[place].regions =
        table.convert(*s.annotation, flow.places[place].type, names).regions;
    table.require_formed(type_of(place), s.annotation->at);
}

/* those from `first` to `last` end, but for what a `super let` has bound */
void FlowBuilder::leave_block(uint32_t first, uint32_t last, bool all)
{
    OwnedArray<FlowScheduled> kept;
    for (uint32_t i = last; i-- > first;)
        if (!scheduled[i].outlives && (all || !scheduled[i].is_extended))
            end(i, i + 1, all);
    for (uint32_t i = first; i < scheduled.size(); i++) {
        FlowScheduled one = scheduled[i];
        if (i < last && !one.outlives && (all || !one.is_extended))
            continue;
        if (one.outlives && i < last)
            one.outlives--;
        kept.push_back(one);
    }
    scheduled.resize(first);
    for (const FlowScheduled &one : kept)
        scheduled.push_back(one);
}

/* a statement's value: dropped with its temporaries */
void FlowBuilder::unused(Expression *e)
{
    const FlowValue v = value(e);
    if (v.place && !is_place(e) && program.is_dropped(e->type))
        static_cast<void>(temporary(v, e->at, false));
}

FlowValue FlowBuilder::statements(const Block *b)
{
    const Cause cause = std::exchange(joins, Cause::Other);
    const uint32_t outer = scheduled.size();
    const bool was_argument = std::exchange(is_argument, false);
    for (const Statement &s : b->statements) {
        const uint32_t first = scheduled.size();
        if (s.pattern)
            let(s, b->is_extended);
        else if (s.value)
            unused(s.value);
        /* (the variables are the block's, and are bound before the others
           end) */
        if (s.is_super) {
            for (uint32_t i = first; i < scheduled.size(); i++) {
                /* (its own block, and the loop that is one with a label) */
                scheduled[i].outlives =
                    1 + static_cast<uint32_t>(b->is_labeled);
                const bool is_variable =
                    flow.places[scheduled[i].place].step == Step::Variable;
                scheduled[i].is_extended =
                    (is_variable || scheduled[i].is_extended) && b->is_extended;
            }
            continue;
        }
        for (uint32_t i = first; i < scheduled.size(); i++)
            if (flow.places[scheduled[i].place].step == Step::Variable)
                scheduled[i].is_extended = true;
        end_scope(first);
        for (uint32_t i = first; i < scheduled.size(); i++)
            scheduled[i].is_extended = false;
    }
    FlowValue result{.of = {.type = types.unit_type}};
    uint32_t last = scheduled.size();
    joins = cause;
    is_argument = was_argument;
    if (b->tail)
        result = value(b->tail);
    joins = Cause::Other;
    if (b->ends_tail)
        last = scheduled.size();
    leave_block(outer, last, !b->ends_tail);
    return result;
}

FlowValue FlowBuilder::value(Expression *e)
{
    const uint32_t first = scheduled.size();
    if (e->adjusted || (e->kind != Kind::Block && e->kind != Kind::If &&
                        e->kind != Kind::Match))
        joins = Cause::Other;
    FlowValue v = plain_value(e);
    if (TypeTable::known(e->type)->is(Type::Kind::Never)) {
        /* (it panics: all there is ends) */
        if (e->kind == Kind::Call || e->kind == Kind::MethodCall)
            unwind();
        stop();
    }
    v = adjusted(e, v);
    if (e->ends_temporaries || e->kind == Kind::For)
        end_scope(first);
    return v;
}

FlowValue FlowBuilder::plain_value(Expression *e)
{
    const FlowValue nothing{.of = {.type = types.unit_type}};
    OwnedArray<FlowValue> none;
    switch (e->kind) {
    case Kind::Path:
    case Kind::Field:
    case Kind::Index:
    case Kind::Dereference:
    case Kind::Constant:
        if (is_place(e))
            return used_place(e);
        if (e->kind == Kind::Field) {
            const uint32_t place =
                part(place_of(e->left, Use::Read), Step::Field, e->field,
                     nullptr, TypeTable::known(e->type));
            Event how = Event::Move;
            if (program.is_copy(e->type))
                how = Event::Copy;
            return used(how, place, e->at);
        }
        if (e->constant && e->callee && e->kind == Kind::Path)
            return associated_constant(e);
        if (e->variant && e->path && !e->callee && current != nowhere &&
            TypeTable::known(e->type)->is(Type::Kind::Adt)) {
            const RegionType whole = table.written(*e->path, e->type, names);
            table.require_formed(whole, e->at);
            for (const PathSegment &segment : e->path->segments)
                for (const TypeSyntax *argument : segment.arguments)
                    table.require_written(*argument, names, e->at);
            return made(whole, none, e->at);
        }
        /* (a constant parameter's value is there for good) */
        if (e->kind == Kind::Path && !e->constant && !e->variant &&
            !e->callee &&
            !TypeTable::known(e->type)->is(Type::Kind::Definition))
            return made(table.fixed(e->type), none, e->at);
        if (!e->constant || e->constant->function || e->kind == Kind::Constant)
            return made(table.fresh(e->type), none, e->at);
        return made(constant_type(*e->constant, TypeTable::known(e->type)),
                    none, e->at);
    case Kind::String:
    case Kind::ByteString:
    case Kind::CString:
        return made(table.fixed(e->type), none, e->at);
    case Kind::Integer:
    case Kind::Float:
    case Kind::Bool:
    case Kind::Character:
        return {.of = {.type = e->type}};
    case Kind::Borrow: {
        Use use = Use::Read;
        if (e->is_mutable)
            use = Use::Write;
        FlowValue v;
        const bool is_own_place =
            is_place(e->left) && e->left->adjustment == Adjustment::None;
        const bool is_empty =
            e->left->kind == Kind::Array && e->left->items.empty();
        if (!is_own_place && is_there(e->left) &&
            (!e->is_mutable || is_empty)) {
            v = value(e->left);
            OwnedArray<uint32_t> own;
            own.push_back(static_region);
            for (const uint32_t region : v.of.regions)
                own.push_back(region);
            none.push_back(v);
            v = made({.type = e->type, .regions = program.unit.pool.list(own)},
                     none, e->at);
        } else {
            v = borrowed(place_of(e->left, use), e->is_mutable, e->at, false);
        }
        v.of.type = e->type;
        /* (&raw: a pointer lends nothing) */
        if (!TypeTable::known(e->type)->is(Type::Kind::Reference)) {
            none.push_back(v);
            return made(table.fresh(e->type), none, e->at);
        }
        return v;
    }
    case Kind::Binary: {
        OwnedArray<FlowValue> both;
        OwnedArray<RegionType> sides;
        for (Expression *operand : {e->left, e->right}) {
            if (!operator_compares(e->op) || !is_place(operand) ||
                operand->adjustment != Adjustment::None) {
                both.push_back(value(operand));
                sides.push_back(both.back().of);
                continue;
            }
            const uint32_t place = place_of(operand, Use::Read);
            event(Event::Borrow, place, operand->at, true);
            sides.push_back(type_of(place));
        }
        if (operator_compares(e->op) && !e->callee &&
            !sides[0].regions.empty()) {
            const RegionType common = table.fresh(sides[0].type);
            for (const RegionType &side : sides)
                relate(side, common, start_of(e), Cause::Other);
        }
        if (both.size() < 2)
            return made(table.fresh(e->type), both, e->at);
        return called(e->callee, both, e->type, e->at);
    }
    case Kind::LogicalAnd:
    case Kind::LogicalOr:
    case Kind::Let:
        short_circuit(e);
        return {.of = {.type = e->type}};
    case Kind::Assign:
        assignment(e);
        return nothing;
    case Kind::CompoundAssign:
        compound(e);
        return nothing;
    case Kind::Call:
        return call(e);
    case Kind::MethodCall:
        return method_call(e);
    case Kind::Struct:
        return structure(e);
    case Kind::Block:
        return statements(e->block);
    case Kind::If:
        return branches(e);
    case Kind::While:
    case Kind::Loop:
        return loop(e);
    case Kind::For:
        for_loop(e);
        return nothing;
    case Kind::Match:
        return match(e);
    case Kind::Return:
    case Kind::Break: {
        FlowValue v = nothing;
        if (!e->loop)
            joins = Cause::Return;
        if (e->is_tail)
            becomes = e->left;
        if (e->left)
            v = value(e->left);
        joins = Cause::Other;
        leave_with(e, v);
        return nothing;
    }
    case Kind::Continue:
        leave(e, true);
        return nothing;
    case Kind::Try:
        return tried(e);
    case Kind::Closure:
        return closure(e);
    case Kind::Repeat: {
        const FlowValue v = value(e->left);
        none.push_back(v);
        const RegionType whole = table.fresh(e->type);
        if (TypeTable::known(e->type)->length > 1 && !e->left->constant &&
            e->left->kind != Kind::Constant && current != nowhere)
            table.require_copy(v.of, e->at);
        relate(v.of, table.element(whole), e->at, Cause::Other);
        return made(whole, none, e->at);
    }
    case Kind::Negate:
    case Kind::Not:
        none.push_back(value(e->left));
        return called(e->callee, none, e->type, e->at);
    case Kind::Box:
    case Kind::Cast:
    case Kind::Range:
    case Kind::Tuple:
    case Kind::Array:
    case Kind::Await:
    case Kind::Yield:
        return operands(e);
    }
    return nothing;
}

/* ---- patterns ---- */

/* (a value may be another than it matches; how it is found out does not
   matter, so that what is not looked at in full counts as one) */
bool FlowBuilder::is_refutable(const Pattern *p)
{
    bool found = false;
    switch (p->kind) {
    case Pattern::Kind::Wildcard:
        return p->is_never;
    case Pattern::Kind::Literal:
    case Pattern::Kind::Range:
    case Pattern::Kind::Or:
        return true;
    case Pattern::Kind::Slice:
        found = p->type && !TypeTable::known(p->type)->is(Type::Kind::Array);
        break;
    case Pattern::Kind::Path:
        if (p->constant)
            return true;
        break;
    default:
        break;
    }
    if (p->variant && p->variant->adt && p->variant->adt->variants.count > 1)
        return true;
    if (p->element)
        found = found || is_refutable(p->element);
    for (const FieldPattern &f : p->fields)
        found = found || is_refutable(f.pattern);
    return found;
}

/* place 0: it has no value yet */
void FlowBuilder::bind_name(const Pattern *p, uint32_t place, Location at,
                            Phase phase)
{
    const uint32_t made = variable(p->local);
    if (!place) {
        event(Event::Declare, made, p->at);
        schedule(made);
        return;
    }
    const bool is_mutable =
        p->binds_reference && TypeTable::known(p->local->type)->is_mutable;
    Event how = Event::Move;
    if (is_mutable)
        how = Event::Change;
    else if (p->binds_reference || phase == Phase::Names)
        how = Event::Borrow;
    else if (program.is_copy(p->local->type))
        how = Event::Copy;
    FlowValue v;
    if (p->binds_reference) {
        if (phase == Phase::Taken)
            return;
        v = borrowed(place, is_mutable, p->at, true);
        relate(v.of, type_of(made), p->at, binding_cause);
    } else if (phase != Phase::Taken || how == Event::Move) {
        v = used(how, place, p->at, true);
        if (current != nowhere && how == Event::Move)
            flow.events.back().matched = at;
        relate(type_of(place), type_of(made), p->at, binding_cause);
    }
    if (phase == Phase::Taken)
        return;
    event(Event::Declare, made, p->at);
    use(event(Event::Set, made, p->at), v);
    schedule(made);
}

/* which elements of a slice it is, for Step::Index */
static uint32_t slice_part(const Pattern &p, const FieldPattern &f)
{
    uint32_t count = 0;
    for (const FieldPattern &one : p.fields)
        count += static_cast<uint32_t>(!one.is_rest);
    if (count > SlicePart::most)
        return 0;
    SlicePart made{.kind = SlicePart::Kind::FromStart,
                   .first = f.position,
                   .last = 0,
                   .least = count};
    if (f.is_rest) {
        made.kind = SlicePart::Kind::Rest;
        made.last = count - f.position;
    } else if (f.from_end) {
        made.kind = SlicePart::Kind::FromEnd;
        made.first = 0;
        made.last = f.from_end;
    }
    return made.number();
}

void FlowBuilder::bind_slice(const Pattern *p, uint32_t place, Location at,
                             Phase phase)
{
    const Type *t = TypeTable::known(flow.places[place].type);
    /* (one place for so many, or if how many is not known) */
    constexpr uint64_t most = 1024;
    uint64_t length = 0;
    if (t->is(Type::Kind::Array))
        length = TypeTable::known(t->arguments[0])->length;
    const bool is_array =
        t->is(Type::Kind::Array) &&
        TypeTable::known(t->arguments[0])->is(Type::Kind::Constant) &&
        length <= most;
    for (const FieldPattern &f : p->fields) {
        if (!is_array) {
            Type *of = TypeTable::known(t->element);
            if (f.is_rest)
                of = TypeTable::known(flow.places[place].type);
            bind(f.pattern,
                 part(place, Step::Index, slice_part(*p, f), nullptr, of), at,
                 phase);
            continue;
        }
        if (!f.is_rest) {
            bind(f.pattern,
                 part(place, Step::Element, f.position, nullptr,
                      TypeTable::known(t->element)),
                 at, phase);
            continue;
        }
        if (f.pattern->kind != Pattern::Kind::Binding)
            continue;
        const uint64_t taken = length - (p->fields.count - 1);
        for (uint64_t i = 0; i < taken; i++)
            bind_name(f.pattern,
                      part(place, Step::Element,
                           f.position + static_cast<uint32_t>(i), nullptr,
                           TypeTable::known(t->element)),
                      at, phase);
        if (!taken)
            bind_name(f.pattern, temporary(joined(f.pattern->local->type), at),
                      at, phase);
    }
}

uint32_t FlowBuilder::field_of(const Pattern &p, const FieldPattern &f,
                               uint32_t place)
{
    Type *t = TypeTable::known(flow.places[place].type);
    /* (what an opaque type stands for: the pattern says it) */
    if (!t->is(Type::Kind::Tuple) && !t->is(Type::Kind::Adt))
        t = TypeTable::known(p.type);
    const Variant *variant = nullptr;
    Type *of = nullptr;
    if (t->is(Type::Kind::Tuple)) {
        of = t->arguments[f.position];
    } else {
        of = program.field_type(t, *p.variant, f.position);
        if (t->adt->is_enum)
            variant = p.variant;
    }
    return part(place, Step::Field, f.position, variant, TypeTable::known(of));
}

void FlowBuilder::test(const Pattern *p, uint32_t place, Location at,
                       Location all_at)
{
    place = peeled(place, p->peeled);
    bool is_looked_at = false;
    switch (p->kind) {
    case Pattern::Kind::Binding:
        if (p->element)
            test(p->element, place, at, all_at);
        return;
    case Pattern::Kind::Reference:
        test(p->element,
             part(place, Step::Dereference, 0, nullptr,
                  TypeTable::known(p->element->whole)),
             at, all_at);
        return;
    case Pattern::Kind::Dereferenced:
        if (!p->callee)
            test(p->element, dereferenced(place), at, all_at);
        return;
    case Pattern::Kind::Or:
        for (const Pattern *one : p->alternatives)
            test(one, place, at, all_at);
        return;
    case Pattern::Kind::Wildcard:
        return;
    case Pattern::Kind::Literal:
    case Pattern::Kind::Range:
        for (const Expression *bound : {p->first, p->last})
            if (bound && bound->kind == Kind::Path && bound->constant &&
                bound->callee)
                relate(associated_constant(bound).of, type_of(place), bound->at,
                       Cause::Other);
        at = all_at;
        is_looked_at = true;
        break;
    case Pattern::Kind::Path:
        if (p->constant)
            at = all_at;
        is_looked_at = p->constant != nullptr;
        break;
    case Pattern::Kind::Slice:
        if (!TypeTable::known(flow.places[place].type)->is(Type::Kind::Array))
            is_looked_at = true;
        break;
    default:
        break;
    }
    if (p->variant && p->variant->adt && p->variant->adt->variants.count > 1)
        is_looked_at = true;
    if (is_looked_at && looked_at)
        looked_at->push_back(place);
    else if (is_looked_at)
        if (FlowEvent *by = event(Event::Look, place, at))
            by->is_test = true;
    if (p->kind == Pattern::Kind::Slice)
        return;
    for (const FieldPattern &f : p->fields)
        test(f.pattern, field_of(*p, f, place), at, all_at);
}

void FlowBuilder::bind(const Pattern *p, uint32_t place, Location at,
                       Phase phase)
{
    if (place)
        place = peeled(place, p->peeled);
    switch (p->kind) {
    case Pattern::Kind::Binding:
        if (place && p->element)
            bind(p->element, place, at, phase);
        bind_name(p, place, at, phase);
        return;
    case Pattern::Kind::Reference:
        if (place)
            place = part(place, Step::Dereference, 0, nullptr,
                         TypeTable::known(p->element->whole));
        bind(p->element, place, at, phase);
        return;
    case Pattern::Kind::Dereferenced:
        if (!place) {
            bind(p->element, 0, at, phase);
        } else if (!p->callee) {
            bind(p->element, dereferenced(place), at, phase);
        } else {
            Type *to = program.signature_of(p->callee).result;
            OwnedArray<FlowValue> one;
            one.push_back(borrowed(place, false, at, true));
            bind(p->element,
                 dereferenced(temporary(called(p->callee, one, to, at), at)),
                 at, phase);
        }
        return;
    case Pattern::Kind::Or: {
        const uint32_t after = block();
        for (uint32_t i = 0; i < p->alternatives.count; i++) {
            const uint32_t taken = block(), next = block();
            edge(taken);
            if (i + 1 < p->alternatives.count)
                edge(next);
            begin(taken);
            bind(p->alternatives[i], place, at, phase);
            jump(after);
            begin(next);
        }
        begin(after);
        return;
    }
    case Pattern::Kind::Slice:
        if (place) {
            bind_slice(p, place, at, phase);
            return;
        }
        break;
    case Pattern::Kind::Wildcard:
    case Pattern::Kind::Literal:
    case Pattern::Kind::Range:
    case Pattern::Kind::Path:
        return;
    case Pattern::Kind::Tuple:
    case Pattern::Kind::TupleStruct:
    case Pattern::Kind::Struct:
        /* (S::<&'a u8>(x)) */
        if (place && p->path)
            relate(type_of(place),
                   table.written(*p->path, flow.places[place].type, names),
                   p->at, Cause::Usage);
        break;
    }
    for (const FieldPattern &f : p->fields) {
        uint32_t field = 0;
        if (place)
            field = field_of(*p, f, place);
        bind(f.pattern, field, at, phase);
    }
}

/* a closure's own parameters, whose lifetimes are found */
void FlowBuilder::parameters(const List<Parameter> &all,
                             const List<RegionType> &given)
{
    for (uint32_t i = 0; i < all.count; i++) {
        const Pattern *p = all[i].pattern;
        FlowValue v = joined(p->whole);
        if (all[i].type && !v.of.regions.empty())
            v.of.regions =
                table.convert(*all[i].type, v.of.type, names).regions;
        if (i < given.count && v.of.regions.count == given[i].regions.count)
            v = held({.type = p->whole, .regions = given[i].regions});
        /* (one with a name is the parameter itself) */
        if (p->kind == Pattern::Kind::Binding && p->local &&
            !p->binds_reference && !v.of.regions.empty())
            flow.places[variable(p->local)].regions = v.of.regions;
        OwnedArray<FlowValue> none;
        if (FlowEvent *by = event(Event::Make, 0, p->at))
            by->result = v.place;
        bind(p, temporary(v, p->at), p->at, Phase::All);
    }
    binding_cause = Cause::Usage;
}

void FlowBuilder::begin_body()
{
    flow.places.push_back({});
    flow.loans.push_back({});
    const uint32_t start = block();
    flow.blocks[start].is_reached = true;
    end_of_body = block();
    begin(start);
    joins = Cause::Return;
}

void FlowBuilder::end_body(const FlowValue &v, const Expression *tail,
                           Location at)
{
    Cause cause = Cause::Return;
    if (is_constant)
        cause = Cause::Usage;
    settle(v, returned, at, cause_of(tail, cause));
    end(0, scheduled.size(), true);
    jump(end_of_body);
    begin(end_of_body);
    use(event(Event::Make, 0, {}), returned);
}

void FlowBuilder::closure_body(const ClosureType &c, const ClosureRegions &own)
{
    returned = held(own.result);
    const Expression &e = *c.expression;
    if (c.coroutine != Coroutine::Async && !own.parameters.empty())
        resumed = own.parameters[0];
    parameters(e.more().parameters, own.parameters);
    const FlowValue v = value(e.left);
    end_body(v, e.left, value_at(e.left));
}

/* the captured places are parts of the same variables as in the other body */
void FlowBuilder::enter_closure(const FlowBuilder &around,
                                const RegionType &whole)
{
    uint32_t first = 0;
    for (const Capture &c : TypeTable::known(whole.type)->closure->captures) {
        for (const FlowPlace &p : around.flow.places)
            if (p.local == c.local)
                flow.places[variable(c.local)].regions = p.regions;
        Captured made{.place = captured(c)};
        if (c.is_reference) {
            made.region = whole.regions[first];
            made.is_changed = c.use == Use::Write;
        }
        captures.push_back(made);
        first += table.count_of(c.type);
    }
}

void FlowBuilder::run_closure(const FlowBuilder &around, const Type &t,
                              const RegionType &whole)
{
    ClosureType &c = *t.closure;
    c.is_flow_checked = true;
    environment = around.environment;
    names = around.names;
    const uint32_t first_coerced = table.coerced.size();
    const uint32_t first_region = table.first_region,
                   first_constraint = table.first_constraint,
                   called_with = table.called_with;
    const uint32_t constraints = table.constraints.size(),
                   known = table.known.size();
    const List<uint32_t> captured_there = table.captured_regions;
    const ClosureRegions of = table.closure(c, names);
    table.first_region = table.regions.size();
    table.first_constraint = constraints;
    table.captured_regions = whole.regions;
    table.called_with = 0;
    if (c.use != Use::Move && !t.is_coroutine())
        table.called_with = table.fresh(Region::Kind::Named);
    ClosureRegions own = table.instance(of, Region::Kind::Named);
    for (const RegionType &parameter : own.parameters)
        table.imply(parameter);
    table.imply(own.result);
    /* (the future that an async closure gives is one for each call, which may
       lend from the closure) */
    if (c.expression->left->has_parameters_of)
        own.result = table.fresh(c.result);
    begin_body();
    enter_closure(around, whole);
    closure_body(c, own);

    table.prove_coerced(first_coerced);
    const FlowBody body{.closure = &c, .in = environment};
    program.unit.quiet--;
    check_moves(program, flow, &t);
    find_held(program, flow, &t, environment->function);
    check_unused(program, flow, &t);
    check_placeholders(program.unit, table);
    check_loans(program, flow, table, &t);
    check_outlives(program, table, body);
    program.unit.quiet++;
    /* (what is said of the parameters is so everywhere) */
    uint32_t kept = known;
    for (uint32_t i = known; i < table.known.size(); i++)
        if (table.regions[table.known[i].longer].type)
            table.known[kept++] = table.known[i];
    table.known.resize(kept);
    if (around.current == nowhere)
        table.constraints.resize(constraints);
    table.first_region = first_region;
    table.first_constraint = first_constraint;
    table.captured_regions = captured_there;
    table.called_with = called_with;
}

void FlowBuilder::run(const FlowBody &body)
{
    begin_body();
    environment = body.in;
    names = {.in = *body.in, .object = 0, .is_body = true};
    RegionSignature own;
    if (body.definition) {
        own = table.signature(body.definition, true);
        names.names = own.scope.names;
        names.arguments = own.scope.arguments;
        names.self = own.scope.self;
        /* (the table is there longer than this) */
        auto *kept = program.unit.pool.make<RegionScope>();
        *kept = names;
        table.body = kept;
    }
    FlowValue v;
    Location at;
    const Expression *tail = nullptr;
    if (body.function) {
        definition = body.definition;
        returned = held(own.result);
        parameters(body.function->parameters, own.parameters);
        flow.parameters = flow.places.size();
        is_constant = body.function->constant != nullptr;
        if (body.function->body) {
            if (is_constant && body.function->body->tail)
                extend_temporaries(body.function->body->tail);
            v = statements(body.function->body);
            at = body.function->body->at;
            tail = body.function->body->tail;
            if (tail)
                at = value_at(tail);
        }
    } else if (body.closure) {
        /* (one that is where nothing else is looked at) */
        const ClosureRegions made = table.instance(
            table.closure(*body.closure, names), Region::Kind::Named);
        for (const uint32_t region : made.result.regions)
            if (region && !(region & bound_region))
                table.regions[region].kind = Region::Kind::Result;
        closure_body(*body.closure, made);
        table.prove_coerced(0);
        return;
    } else {
        is_constant = true;
        returned = held(constant_type(*body.constant,
                                      TypeTable::known(body.constant->type)));
        extend_temporaries(body.value);
        v = value(body.value);
        tail = body.value;
        at = value_at(tail);
    }
    end_body(v, tail, at);
    table.prove_coerced(0);
}

} // namespace

FlowIndex::FlowIndex(const Flow &flow, By by)
{
    const uint32_t count = flow.blocks.size();
    first.resize(count + 1, 0);
    blocks.resize(flow.edges.size());
    /* (first[b + 1] is where b's next one goes, and so their end) */
    for (const FlowEdge &edge : flow.edges) {
        uint32_t of = edge.from;
        if (by == By::To)
            of = edge.to;
        if (of + 2 <= count)
            first[of + 2]++;
    }
    for (uint32_t i = 1; i <= count; i++)
        first[i] += first[i - 1];
    for (const FlowEdge &edge : flow.edges) {
        if (by == By::To)
            blocks[first[edge.to + 1]++] = edge.from;
        else
            blocks[first[edge.from + 1]++] = edge.to;
    }
}

void build_flow(Program &program, const FlowBody &body, RegionTable &regions,
                Flow &out)
{
    FlowBuilder(program, regions, out).run(body);
}

} // namespace rust

} // extern "C++"
