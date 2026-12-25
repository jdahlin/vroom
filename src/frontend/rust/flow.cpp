/*
 * flow.cpp: the graph of a body (flow.h) from its tree.
 *
 * An expression's operands come in the order they are evaluated.  What follows
 * one that does not end is in no block and has no events.
 */
#include "flow.h"

namespace rust
{

namespace
{

using Kind = Expression::Kind;
using Event = FlowEvent::Kind;
using Step = FlowPlace::Step;

struct FlowLoop {
    const Expression *loop = nullptr;
    uint32_t next = 0, end = 0;
    const FlowLoop *outer = nullptr;
};

class FlowBuilder
{
  public:
    FlowBuilder(Program &of, Flow &out)
        : program(of), types(of.types), flow(out)
    {
    }
    void run(const FlowBody &body);

  private:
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
    uint32_t temporary(Type *type);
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

    /* ---- expressions ---- */
    void value(Expression *e);
    void used_place(Expression *e);
    void operands(Expression *e);
    void call(Expression *e);
    void method_call(Expression *e);
    void closure(const Expression *e);
    void structure(Expression *e);
    void assignment(Expression *e);
    void compound(Expression *e);
    void condition(Expression *e, uint32_t yes, uint32_t no);
    void branches(Expression *e);
    void short_circuit(Expression *e);
    void match(Expression *e);
    void loop(Expression *e);
    void for_loop(Expression *e);
    void leave(const Expression *e, bool is_next);
    void tried(Expression *e);
    void statements(const Block *b);
    void let(const Statement &s);

    /* ---- patterns ---- */
    enum class Phase : uint8_t {
        All,
        Names, /* the variables have values, and nothing has moved: a guard */
        Taken  /* what moves moves */
    };
    void bind(const Pattern *p, uint32_t place, Location at, Phase phase);
    void bind_name(const Pattern *p, uint32_t place, Location at, Phase phase);
    void bind_slice(const Pattern *p, uint32_t place, Location at, Phase phase);
    static bool is_refutable(const Pattern *p);

    static constexpr uint32_t nowhere = UINT32_MAX;

    Program &program;
    TypeTable &types;
    Flow &flow;
    const FlowLoop *loops = nullptr;
    uint32_t current = nowhere;
    uint32_t end_of_body = 0;
};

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
    flow.blocks.append({});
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
    flow.edges.append({.from = current, .to = to});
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
    flow.events.append(
        {.kind = kind, .place = place, .at = at, .is_implicit = is_implicit});
    flow.blocks[current].count++;
    return &flow.events[flow.events.size() - 1];
}

/* ---- places ---- */

uint32_t FlowBuilder::add(const FlowPlace &made)
{
    const uint32_t id = flow.places.size();
    flow.places.append(made);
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

/* one with a value */
uint32_t FlowBuilder::temporary(Type *type)
{
    const uint32_t made = add({.step = Step::Temporary, .type = type});
    event(Event::Set, made, {});
    return made;
}

uint32_t FlowBuilder::part(uint32_t parent, Step step, uint32_t number,
                           const Variant *variant, Type *type)
{
    for (uint32_t id = flow.places[parent].first; id;
         id = flow.places[id].next) {
        const FlowPlace &known = flow.places[id];
        if (known.step == step && known.number == number &&
            known.variant == variant)
            return id;
    }
    return add({.step = step,
                .parent = parent,
                .number = number,
                .variant = variant,
                .type = type});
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
        value(e);
        Type *t = e->type;
        if (e->adjusted)
            t = e->adjusted;
        return temporary(TypeTable::known(t));
    }
    Type *t = TypeTable::known(e->type);
    if (e->kind == Kind::Path) {
        if (e->local)
            return variable(e->local);
        return add({.step = Step::Static, .constant = e->constant, .type = t});
    }
    if (e->kind == Kind::Field)
        return part(place_of(e->left, e->peeled, use), Step::Field, e->field,
                    nullptr, t);
    const uint32_t from = place_of(e->left, e->peeled, use);
    if (e->kind == Kind::Index)
        value(e->right);
    if (!e->callee) {
        if (e->kind == Kind::Index)
            return part(from, Step::Index, 0, nullptr, t);
        return part(from, Step::Dereference, 0, nullptr, t);
    }
    /* (index and deref take a reference to it, and give one) */
    Event borrows = Event::Borrow;
    if (use == Use::Write)
        borrows = Event::Change;
    event(borrows, from, e->left->at, true);
    return dereferenced(temporary(types.reference(t, use == Use::Write)));
}

uint32_t FlowBuilder::matched(Expression *e, bool is_changed)
{
    if (e->adjustment != Adjustment::None || !is_place(e)) {
        value(e);
        Type *t = e->type;
        if (e->adjusted)
            t = e->adjusted;
        return temporary(TypeTable::known(t));
    }
    Use use = Use::Read;
    if (is_changed)
        use = Use::Write;
    return place_of(e, use);
}

/* ---- expressions ---- */

/* the value of a place */
void FlowBuilder::used_place(Expression *e)
{
    const Adjustment how = e->adjustment;
    e->adjustment = Adjustment::None;
    Use use = Use::Read;
    if (how != Adjustment::Read && e->is_reborrowed)
        use = Use::Write;
    uint32_t place = place_of(e, use);
    if (use == Use::Write)
        event(Event::Change, dereferenced(place), e->at);
    else if (how == Adjustment::Read || program.is_copy(e->type))
        event(Event::Copy, place, e->at);
    else
        event(Event::Move, place, e->at);
    e->adjustment = how;
}

void FlowBuilder::operands(Expression *e)
{
    for (Expression *operand : {e->left, e->right, e->third})
        if (operand)
            value(operand);
    for (Expression *item : e->items)
        value(item);
}

/* what is called by a Fn trait is used as that trait says */
void FlowBuilder::call(Expression *e)
{
    if (e->variant || e->callee) {
        for (Expression *item : e->items)
            value(item);
        return;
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
    if (!is_place(e->left)) {
        value(e->left);
        for (Expression *item : e->items)
            value(item);
        return;
    }
    const Adjustment how = e->left->adjustment;
    e->left->adjustment = Adjustment::None;
    const uint32_t place = place_of(e->left, count, use);
    e->left->adjustment = how;
    switch (use) {
    case Use::Read:
        event(Event::Borrow, place, e->left->at, true);
        break;
    case Use::Write:
        event(Event::Change, place, e->left->at, true);
        break;
    case Use::Move:
        event(Event::Move, place, e->left->at);
        break;
    }
    for (Expression *item : e->items)
        value(item);
}

void FlowBuilder::method_call(Expression *e)
{
    if (e->borrows || e->borrows_mutable || e->peeled) {
        Use use = Use::Read;
        Event how = Event::Borrow;
        if (e->borrows_mutable) {
            use = Use::Write;
            how = Event::Change;
        }
        const uint32_t place = place_of(e->left, e->peeled, use);
        /* (what is behind a reference, by value: a copy) */
        if (!e->borrows && !e->borrows_mutable) {
            how = Event::Move;
            if (program.is_copy(flow.places[place].type))
                how = Event::Copy;
        }
        event(how, place, e->left->at, true);
    } else {
        value(e->left);
    }
    for (Expression *item : e->items)
        value(item);
}

void FlowBuilder::closure(const Expression *e)
{
    for (const Capture &c : TypeTable::known(e->type)->closure->captures) {
        Event how = Event::Move;
        if (c.is_reference && c.use == Use::Write)
            how = Event::Change;
        else if (c.is_reference)
            how = Event::Borrow;
        else if (program.is_copy(c.type))
            how = Event::Copy;
        if (FlowEvent *made = event(how, captured(c), e->at))
            made->is_captured = true;
    }
}

/* S { a: 1, ..base }: base's other fields are used */
void FlowBuilder::structure(Expression *e)
{
    for (const FieldValue &f : e->fields)
        value(f.value);
    if (!e->left)
        return;
    if (e->left->adjustment != Adjustment::None || !is_place(e->left)) {
        value(e->left);
        return;
    }
    const uint32_t base = place_of(e->left, Use::Read);
    Type *t = TypeTable::known(e->type);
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
        event(how, part(base, Step::Field, i, nullptr, field), e->left->at);
    }
}

void FlowBuilder::assignment(Expression *e)
{
    value(e->right);
    /* (`_ = e`) */
    if (e->field)
        return;
    const uint32_t place = place_of(e->left, Use::Write);
    event(Event::Assign, place, e->left->at);
}

void FlowBuilder::compound(Expression *e)
{
    if (e->callee) {
        const uint32_t place = place_of(e->left, Use::Write);
        event(Event::Change, place, e->left->at, true);
        value(e->right);
        return;
    }
    value(e->right);
    const uint32_t place = place_of(e->left, Use::Write);
    event(Event::Copy, place, e->left->at);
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
            if (is_refutable(e->pattern)) {
                event(Event::Look, place, e->left->at);
                edge(no);
            }
            bind(e->pattern, place, e->left->at, Phase::All);
            jump(yes);
            return;
        }
    }
    value(e);
    edge(yes);
    jump(no);
}

void FlowBuilder::branches(Expression *e)
{
    const uint32_t yes = block(), no = block(), end = block();
    condition(e->left, yes, no);
    begin(yes);
    value(e->third);
    jump(end);
    begin(no);
    if (e->right)
        value(e->right);
    jump(end);
    begin(end);
}

void FlowBuilder::short_circuit(Expression *e)
{
    const uint32_t yes = block(), no = block(), end = block();
    condition(e, yes, no);
    begin(yes);
    jump(end);
    begin(no);
    jump(end);
    begin(end);
}

void FlowBuilder::match(Expression *e)
{
    bool is_changed = false, is_looked_at = false;
    for (const Arm &arm : e->arms) {
        is_changed = is_changed || borrows_mutably(arm.pattern);
        is_looked_at = is_looked_at || is_refutable(arm.pattern);
    }
    const uint32_t place = matched(e->left, is_changed);
    if (is_looked_at)
        event(Event::Look, place, e->left->at);
    const uint32_t end = block();
    for (uint32_t i = 0; i < e->arms.count; i++) {
        const Arm &arm = e->arms[i];
        const uint32_t taken = block(), next = block();
        edge(taken);
        if (i + 1 < e->arms.count)
            edge(next);
        begin(taken);
        if (arm.guard) {
            const uint32_t holds = block();
            bind(arm.pattern, place, e->left->at, Phase::Names);
            condition(arm.guard, holds, next);
            begin(holds);
            bind(arm.pattern, place, e->left->at, Phase::Taken);
        } else {
            bind(arm.pattern, place, e->left->at, Phase::All);
        }
        value(arm.body);
        jump(end);
        begin(next);
    }
    begin(end);
}

void FlowBuilder::loop(Expression *e)
{
    const uint32_t head = block();
    const FlowLoop opened{
        .loop = e, .next = head, .end = block(), .outer = loops};
    jump(head);
    begin(head);
    loops = &opened;
    if (e->kind == Kind::While) {
        const uint32_t holds = block();
        condition(e->left, holds, opened.end);
        begin(holds);
    }
    statements(e->block);
    loops = opened.outer;
    jump(head);
    begin(opened.end);
}

void FlowBuilder::for_loop(Expression *e)
{
    value(e->left);
    const uint32_t head = block(), enters = block();
    const FlowLoop opened{
        .loop = e, .next = head, .end = block(), .outer = loops};
    jump(head);
    begin(head);
    edge(enters);
    jump(opened.end);
    begin(enters);
    bind(e->pattern, temporary(e->pattern->whole), e->pattern->at, Phase::All);
    loops = &opened;
    statements(e->block);
    loops = opened.outer;
    jump(head);
    begin(opened.end);
}

void FlowBuilder::leave(const Expression *e, bool is_next)
{
    const FlowLoop *to = loops;
    while (e->loop && to && to->loop != e->loop)
        to = to->outer;
    if (!e->loop || !to)
        jump(end_of_body);
    else if (is_next)
        jump(to->next);
    else
        jump(to->end);
}

void FlowBuilder::tried(Expression *e)
{
    value(e->left);
    const uint32_t good = block(), bad = block();
    edge(good);
    jump(bad);
    begin(bad);
    leave(e, false);
    begin(good);
}

void FlowBuilder::let(const Statement &s)
{
    if (!s.value) {
        bind(s.pattern, 0, s.pattern->at, Phase::All);
        return;
    }
    const uint32_t place = matched(s.value, borrows_mutably(s.pattern));
    if (is_refutable(s.pattern))
        event(Event::Look, place, s.value->at);
    if (s.otherwise) {
        const uint32_t yes = block(), no = block();
        edge(yes);
        jump(no);
        begin(no);
        statements(s.otherwise);
        begin(yes);
    }
    bind(s.pattern, place, s.value->at, Phase::All);
}

void FlowBuilder::statements(const Block *b)
{
    for (const Statement &s : b->statements) {
        if (s.pattern)
            let(s);
        else if (s.value)
            value(s.value);
    }
    if (b->tail)
        value(b->tail);
}

void FlowBuilder::value(Expression *e)
{
    switch (e->kind) {
    case Kind::Path:
    case Kind::Field:
    case Kind::Index:
    case Kind::Dereference:
        if (is_place(e)) {
            used_place(e);
        } else if (e->kind == Kind::Field) {
            const uint32_t place =
                part(place_of(e->left, Use::Read), Step::Field, e->field,
                     nullptr, TypeTable::known(e->type));
            Event how = Event::Move;
            if (program.is_copy(e->type))
                how = Event::Copy;
            event(how, place, e->at);
        }
        break;
    case Kind::Integer:
    case Kind::Float:
    case Kind::Bool:
    case Kind::Character:
    case Kind::String:
    case Kind::ByteString:
    case Kind::CString:
    case Kind::Constant:
        return;
    case Kind::Borrow: {
        Use use = Use::Read;
        Event how = Event::Borrow;
        if (e->is_mutable) {
            use = Use::Write;
            how = Event::Change;
        }
        if (is_place(e->left) && e->left->adjustment == Adjustment::None)
            event(how, place_of(e->left, use), e->at);
        else
            value(e->left);
        break;
    }
    case Kind::Binary:
        for (Expression *operand : {e->left, e->right}) {
            if (!operator_compares(e->op) || !is_place(operand) ||
                operand->adjustment != Adjustment::None) {
                value(operand);
                continue;
            }
            event(Event::Borrow, place_of(operand, Use::Read), operand->at,
                  true);
        }
        break;
    case Kind::LogicalAnd:
    case Kind::LogicalOr:
    case Kind::Let:
        short_circuit(e);
        break;
    case Kind::Assign:
        assignment(e);
        break;
    case Kind::CompoundAssign:
        compound(e);
        break;
    case Kind::Call:
        call(e);
        break;
    case Kind::MethodCall:
        method_call(e);
        break;
    case Kind::Struct:
        structure(e);
        break;
    case Kind::Block:
        statements(e->block);
        break;
    case Kind::If:
        branches(e);
        break;
    case Kind::While:
    case Kind::Loop:
        loop(e);
        break;
    case Kind::For:
        for_loop(e);
        break;
    case Kind::Match:
        match(e);
        break;
    case Kind::Return:
    case Kind::Break:
        if (e->left)
            value(e->left);
        leave(e, false);
        break;
    case Kind::Continue:
        leave(e, true);
        break;
    case Kind::Try:
        tried(e);
        break;
    case Kind::Closure:
        closure(e);
        break;
    case Kind::Repeat:
        value(e->left);
        break;
    case Kind::Negate:
    case Kind::Not:
    case Kind::Box:
    case Kind::Cast:
    case Kind::Range:
    case Kind::Tuple:
    case Kind::Array:
    case Kind::Await:
    case Kind::Yield:
        operands(e);
        break;
    }
    if (TypeTable::known(e->type)->is(Type::Kind::Never))
        stop();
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
    if (phase != Phase::Taken || how == Event::Move) {
        FlowEvent *given = event(how, place, p->at, true);
        if (given && how == Event::Move)
            given->matched = at;
    }
    if (phase == Phase::Taken)
        return;
    event(Event::Declare, made, p->at);
    event(Event::Set, made, p->at);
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
                 part(place, Step::Index, static_cast<uint32_t>(f.is_rest),
                      nullptr, of),
                 at, phase);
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
            bind_name(f.pattern, temporary(f.pattern->local->type), at, phase);
    }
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
            event(Event::Borrow, place, at, true);
            bind(p->element, dereferenced(temporary(TypeTable::known(to))), at,
                 phase);
        }
        return;
    case Pattern::Kind::Or: {
        const uint32_t end = block();
        for (uint32_t i = 0; i < p->alternatives.count; i++) {
            const uint32_t taken = block(), next = block();
            edge(taken);
            if (i + 1 < p->alternatives.count)
                edge(next);
            begin(taken);
            bind(p->alternatives[i], place, at, phase);
            jump(end);
            begin(next);
        }
        begin(end);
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
        break;
    }
    for (const FieldPattern &f : p->fields) {
        uint32_t field = 0;
        if (place) {
            Type *t = TypeTable::known(flow.places[place].type);
            /* (what an opaque type stands for: the pattern says it) */
            if (!t->is(Type::Kind::Tuple) && !t->is(Type::Kind::Adt))
                t = TypeTable::known(p->type);
            const Variant *variant = nullptr;
            Type *of = nullptr;
            if (t->is(Type::Kind::Tuple)) {
                of = t->arguments[f.position];
            } else {
                of = program.field_type(t, *p->variant, f.position);
                if (t->adt->is_enum)
                    variant = p->variant;
            }
            field = part(place, Step::Field, f.position, variant,
                         TypeTable::known(of));
        }
        bind(f.pattern, field, at, phase);
    }
}

void FlowBuilder::run(const FlowBody &body)
{
    flow.places.append({});
    const uint32_t start = block();
    flow.blocks[start].is_reached = true;
    end_of_body = block();
    begin(start);
    if (body.function) {
        for (const Parameter &p : body.function->parameters)
            bind(p.pattern, temporary(p.pattern->whole), p.pattern->at,
                 Phase::All);
        if (body.function->body)
            statements(body.function->body);
    } else if (body.closure) {
        for (const Parameter &p : body.closure->expression->parameters)
            bind(p.pattern, temporary(p.pattern->whole), p.pattern->at,
                 Phase::All);
        value(body.closure->expression->left);
    } else {
        value(body.value);
    }
    jump(end_of_body);
}

} // namespace

void build_flow(Program &program, const FlowBody &body, Flow &out)
{
    FlowBuilder(program, out).run(body);
}

} // namespace rust
