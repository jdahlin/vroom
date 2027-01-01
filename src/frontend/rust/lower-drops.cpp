/*
 * lower-drops.cpp: which values a function owns, and their destructors
 * (reference.destructors).
 *
 * `scheduled` has what the code being made would drop if it left the function
 * now, the last one first: variables, temporaries, and operands of an
 * expression that is not finished.  A scope ends by dropping what was
 * scheduled in it (end_scope); a jump drops the same without forgetting it.
 *
 * What moves out of a variable or a temporary, or out of a part of one, is
 * known before it is scheduled (plan_moves).  Each such place has a flag in
 * memory, set while the value is there; a place without one is always whole.
 */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <utility>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* ---- places that own a value ---- */

Owned *find_part(const Owned &whole, Owned::Kind kind, uint32_t variant,
                 uint32_t index)
{
    for (Owned *part = whole.first; part; part = part->next)
        if (part->kind == kind && part->variant == variant &&
            part->index == index)
            return part;
    return nullptr;
}

/* the part of whole, which something moves out of */
Owned *FunctionLowering::make_part(Owned &whole, Owned::Kind kind,
                                   uint32_t variant, uint32_t index)
{
    if (Owned *known = find_part(whole, kind, variant, index))
        return known;
    Type *t = whole.type->element;
    if (kind == Owned::Kind::Content)
        t = whole.type->arguments[0];
    else if (!whole.type->is(Type::Kind::Array))
        t = program.layout_of(whole.type).variants[variant][index].type;
    auto *part = unit.pool.make<Owned>();
    *part = {.kind = kind,
             .type = t,
             .variant = variant,
             .index = index,
             .parent = &whole,
             .next = whole.first};
    whole.first = part;
    return part;
}

/* the variable's own value; make: it is one of the function made now */
Owned *FunctionLowering::owned_local(Local *local, bool make)
{
    if (local->owned_of == self)
        return local->owned;
    if (!make || !program.needs_drop(local->type))
        return nullptr;
    local->owned_of = self;
    local->owned = unit.pool.make<Owned>();
    local->owned->type = local->type;
    local->owned->local = local;
    local->owned->at = local->at;
    return local->owned;
}

bool is_temporary(const Owned &place)
{
    const Owned *whole = &place;
    while (whole->parent)
        whole = whole->parent;
    return !whole->local;
}

/* the place e names, if it is a variable's or a part of one that can be moved
   out of; make: it is, now.  A temporary's parts are made as they are asked
   for */
Owned *FunctionLowering::owned_place(const Expression *e, bool make)
{
    if (!e->is_whole())
        return nullptr;
    if (e->kind == Expression::Kind::Path && e->local)
        return owned_local(e->local, make);
    if (Local *held = held_place(*e, 0))
        return owned_local(held, make);
    const bool is_content = e->kind == Expression::Kind::Dereference &&
                            !e->callee && !e->peeled &&
                            program.is_box(*e->left->type);
    if (!CrateLowering::is_place(*e)) {
        for (size_t i = scheduled.size(); i-- > 0;)
            if (scheduled[i].value && scheduled[i].value->temporary == e)
                return scheduled[i].value;
        return nullptr;
    }
    if (!is_content && (e->kind != Expression::Kind::Field || e->peeled))
        return nullptr;
    Owned *whole = owned_place(e->left, make);
    /* (nothing moves out of what has a destructor, as plan_move() says: one
       with parts of its own would not run it) */
    if (!whole || (!make && !is_content && program.has_destructor(whole->type)))
        return nullptr;
    Owned::Kind kind = Owned::Kind::Field;
    uint32_t index = e->field;
    if (is_content) {
        kind = Owned::Kind::Content;
        index = 0;
    }
    if (make || is_temporary(*whole))
        return make_part(*whole, kind, 0, index);
    return find_part(*whole, kind, 0, index);
}

/* the function owns what e names, so that it can move from there */
bool FunctionLowering::can_move(const Expression &e) const
{
    if (!e.is_whole() || !CrateLowering::is_place(e))
        return true;
    if (e.kind == Expression::Kind::Path)
        return e.local != nullptr;
    if (e.kind == Expression::Kind::Dereference)
        return !e.callee && !e.peeled && program.is_box(*e.left->type) &&
               can_move(*e.left);
    return e.kind == Expression::Kind::Field && !e.peeled && can_move(*e.left);
}

Value FunctionLowering::address_of(const Owned &place)
{
    if (place.local)
        return local_slot(place.local);
    if (!place.parent)
        return place.address;
    const Owned &whole = *place.parent;
    const Value at = address_of(whole);
    if (place.kind == Owned::Kind::Content)
        return box_pointer(whole.type, at);
    return b.offset(at, offset_in(whole.type, place.variant, place.index));
}

int64_t FunctionLowering::offset_in(Type *t, uint32_t variant, uint32_t index)
{
    if (t->is(Type::Kind::Array))
        return static_cast<int64_t>(index * program.layout_of(t->element).size);
    return static_cast<int64_t>(
        program.layout_of(t).variants[variant][index].offset);
}

/* ---- what moves ---- */

/* something moves out of the place.  A type's own destructor needs the whole
   value (reference.destructors) */
void FunctionLowering::plan_move(Owned *place, Location at)
{
    place->is_moved = true;
    for (const Owned *whole = place->parent; whole; whole = whole->parent)
        if (program.has_destructor(whole->type) &&
            !program.is_box(*whole->type)) {
            Spelled spelled(types, whole->type);
            unit.error(at, "E0509",
                       "cannot move out of type `%s`, which implements the "
                       "`Drop` trait",
                       spelled.c_str());
            return;
        }
}

/* p's variables by value move out of the place it is matched against */
void FunctionLowering::plan_pattern(Owned *place, const Pattern *p)
{
    if (!place || p->peeled || !program.needs_drop(place->type))
        return;
    if (p->kind == Pattern::Kind::Binding) {
        if (!p->binds_reference)
            plan_move(place, p->at);
        return;
    }
    for (const Pattern *alternative : p->alternatives)
        plan_pattern(place, alternative);
    if (p->kind == Pattern::Kind::Reference || p->callee)
        return;
    if (p->kind == Pattern::Kind::Dereferenced && moves(p->element))
        plan_pattern(make_part(*place, Owned::Kind::Content, 0, 0), p->element);
    uint32_t variant = 0;
    if (p->variant)
        variant = p->variant->index;
    for (const FieldPattern &f : p->fields) {
        if (!moves(f.pattern))
            continue;
        const uint32_t count = elements_of(*place->type, *p, f);
        for (uint32_t i = 0; i < count; i++) {
            Owned *part =
                make_part(*place, Owned::Kind::Field, variant, f.position + i);
            if (f.is_rest)
                plan_move(part, p->at);
            else
                plan_pattern(part, f.pattern);
        }
    }
}

void FunctionLowering::plan_value(const Expression &e, Owned *place,
                                  const Pattern *p)
{
    if (!can_move(e) && moves(p))
        refuse_move(e.at);
    if (!place || !is_temporary(*place) || b.is_terminated())
        return;
    plan_pattern(place, p);
    set_flags(*place, true);
}

/* how many fields f stands for: a slice pattern's `rest @ ..` takes several */
uint32_t FunctionLowering::elements_of(const Type &t, const Pattern &p,
                                       const FieldPattern &f)
{
    if (!f.is_rest)
        return 1;
    /* (a flag each) */
    constexpr uint64_t most = 1024;
    if (t.length > most) {
        unit.unsupported(f.at, "moving this many elements out of an array");
        return 0;
    }
    return static_cast<uint32_t>(t.length) - (p.fields.count - 1);
}

/* whether p has a variable that takes a value with a destructor */
bool FunctionLowering::moves(const Pattern *p)
{
    if (p->kind == Pattern::Kind::Binding && !p->binds_reference &&
        program.needs_drop(p->local->type))
        return true;
    bool found = p->element && moves(p->element);
    for (const FieldPattern &f : p->fields)
        found = found || moves(f.pattern);
    for (const Pattern *alternative : p->alternatives)
        found = found || moves(alternative);
    return found;
}

/* before the function is made: the variables, and parts of them, that
   something in it moves out of */
void FunctionLowering::plan_moves(Expression *e, const Block *block)
{
    MovedPlaces found;
    find_moves(program, e, block, found);
    for (const Expression *moved : found.moved) {
        if (Owned *place = owned_place(moved, true))
            plan_move(place, moved->at);
    }
    for (const MovedPlaces::Captured &c : found.captured)
        if (Owned *place = owned_capture(*c.capture, true))
            plan_move(place, c.at);
    for (const Expression *base : found.bases)
        for (uint32_t i = 0; i < base->variant->fields.count; i++) {
            Type *t = program.layout_of(base->type).variants[0][i].type;
            if (is_given(*base, i) || !program.needs_drop(t))
                continue;
            if (Local *held = held_field(*base->left, i))
                plan_move(owned_local(held, true), base->left->at);
            else if (Owned *whole = owned_place(base->left, true))
                plan_move(make_part(*whole, Owned::Kind::Field, 0, i),
                          base->left->at);
        }
    for (const MovedPlaces::Matched &m : found.matched) {
        if (!moves(m.pattern))
            continue;
        if (!is_parted(*m.value)) {
            plan_pattern(owned_place(m.value, true), m.pattern);
            continue;
        }
        OwnedArray<HeldPart> parts;
        find_parts(*m.value, m.pattern, parts);
        for (const HeldPart &one : parts)
            plan_pattern(owned_local(one.held, true), one.pattern);
    }
}

/* the field of a struct expression is not its base's */
bool FunctionLowering::is_given(const Expression &e, uint32_t field)
{
    bool found = false;
    for (const FieldValue &f : e.fields)
        found = found || f.name == e.variant->fields[field].name;
    return found;
}

void FunctionLowering::refuse_move(Location at)
{
    if (!b.is_terminated())
        unit.error(at, "E0507",
                   "cannot move out of a place that does not own its value");
}

/* the place's value is gone: the code that is run after this does not drop
   it.  Null: nothing would (it is in a ManuallyDrop) */
void FunctionLowering::moved_from(const Owned *place)
{
    if (!place || b.is_terminated())
        return;
    if (!place->is_moved)
        VBUG("a value moves that was not planned to");
    if (place->flag.id)
        set_flag(place->flag, false);
}

void FunctionLowering::set_flag(Value flag, bool is_there)
{
    store_scalar(Scalar::Bool, flag,
                 b.integer(vir::Type::I32, static_cast<int64_t>(is_there)));
    flag_changes.push_back(
        {.block = b.open_number(), .flag = flag.id, .is_there = is_there});
}

/* the place has a value, or, with is_there false, has none yet */
void FunctionLowering::set_flags(Owned &place, bool is_there)
{
    if (place.is_moved) {
        if (!place.flag.id)
            place.flag = make_slot(1, 1);
        set_flag(place.flag, is_there);
    }
    for (Owned *part = place.first; part; part = part->next)
        set_flags(*part, is_there);
}

/* what p's variables take is gone from the place, which p matched */
void FunctionLowering::take(Pattern *p, Type *t, Value address,
                            const Owned *place)
{
    if (b.is_terminated() || !moves(p))
        return;
    if (p->peeled || p->kind == Pattern::Kind::Reference || p->callee) {
        refuse_move(p->at);
        return;
    }
    if (!place)
        return;
    if (p->kind == Pattern::Kind::Binding) {
        moved_from(place);
        return;
    }
    if (p->kind == Pattern::Kind::Dereferenced) {
        if (const Owned *part = find_part(*place, Owned::Kind::Content, 0, 0))
            take(p->element, part->type, box_pointer(t, address), part);
        return;
    }
    if (p->kind == Pattern::Kind::Or && p->tried != Pattern::every) {
        take(p->alternatives[p->tried], t, address, place);
        return;
    }
    if (p->kind == Pattern::Kind::Or) {
        /* (which one it was is asked again) */
        Label done = b.label();
        for (uint32_t i = 0; i < p->alternatives.count; i++) {
            Label next = b.label();
            if (i + 1 < p->alternatives.count)
                match_pattern(p->alternatives[i], t, address, next);
            take(p->alternatives[i], t, address, place);
            b.branch(done);
            b.place(next);
        }
        b.trap();
        b.place(done);
        return;
    }
    uint32_t variant = 0;
    if (p->variant)
        variant = p->variant->index;
    for (const FieldPattern &f : p->fields) {
        if (!moves(f.pattern))
            continue;
        const uint32_t count = elements_of(*t, *p, f);
        for (uint32_t i = 0; i < count; i++) {
            const Owned *part =
                find_part(*place, Owned::Kind::Field, variant, f.position + i);
            if (f.is_rest)
                moved_from(part);
            else if (part)
                take(f.pattern, part->type,
                     b.offset(address, offset_in(t, variant, f.position + i)),
                     part);
        }
    }
}

/* ---- what is scheduled ---- */

/* the t at address is the code's own from here on */
Owned *FunctionLowering::own(Type *t, Value address)
{
    if (!program.needs_drop(t))
        return nullptr;
    auto *made = unit.pool.make<Owned>();
    made->type = t;
    made->address = address;
    schedule(made);
    return made;
}

/* an operand, until the expression it is of has all of them */
void FunctionLowering::hold(const Expression &of, Type *t, Value v)
{
    if (b.is_terminated() || !program.needs_drop(t) || program.unsized_tail(t))
        return;
    own(t, spill(t, v))->at = of.at;
    Scheduled &operand = scheduled[scheduled.size() - 1];
    operand.is_operand = true;
    /* (one goes before the temporaries around `of`, among those that are
       its own) */
    if (!of.ends_temporaries)
        operand.scope = ++scope_count;
}

/* ... which it has now: those since `first` are its own */
void FunctionLowering::consume(size_t first)
{
    for (size_t i = first; i < scheduled.size(); i++)
        if (scheduled[i].is_operand)
            scheduled[i] = {};
}

void FunctionLowering::own_local(Local *local, bool is_there)
{
    Owned *place = owned_local(local, true);
    if (!place)
        return;
    if (!is_there)
        place->is_moved = true;
    set_flags(*place, is_there);
    schedule(place);
}

/* p's variables, once it has matched; is_there: they have their values */
void FunctionLowering::own_bindings(const Pattern *p, bool is_there)
{
    if (!moves(p))
        return;
    if (p->kind == Pattern::Kind::Binding) {
        own_local(p->local, is_there);
        return;
    }
    /* (each alternative has the same ones) */
    if (p->kind == Pattern::Kind::Or)
        own_bindings(p->alternatives[0], is_there);
    if (p->kind == Pattern::Kind::Dereferenced)
        own_bindings(p->element, is_there);
    for (const FieldPattern &f : p->fields)
        own_bindings(f.pattern, is_there);
}

/* p, which matches every t, is given the one at address */
void FunctionLowering::bind_owned(Pattern *p, Type *t, Value address)
{
    Owned *from = nullptr;
    if (p->kind != Pattern::Kind::Binding || p->binds_reference)
        from = own(t, address);
    if (from) {
        from->at = p->at;
        plan_pattern(from, p);
        set_flags(*from, true);
    }
    match_all(p, t, address);
    if (from)
        take(p, t, address, from);
    own_bindings(p);
}

bool FunctionLowering::has_scheduled(size_t first) const
{
    for (size_t i = first; i < scheduled.size(); i++)
        if (scheduled[i].value)
            return true;
    return false;
}

/* those from first to last are dropped, the innermost scope's first, and in
   it the last one.  (The temporaries of a block's tail may be of a scope around
   the block's) */
void FunctionLowering::drop_scheduled(size_t first, size_t last)
{
    /* (a coroutine may end while it waits for one of them) */
    OwnedArray<bool> was_gone;
    for (size_t i = first; i < last; i++)
        was_gone.push_back(scheduled[i].is_gone);
    /* (UINT32_MAX is the scope of what is half dropped: leave()) */
    uint64_t dropped = uint64_t{UINT32_MAX} + 1;
    bool is_left = first < last, is_in_order = true;
    for (size_t i = first + 1; i < last; i++)
        is_in_order =
            is_in_order && scheduled[i - 1].scope <= scheduled[i].scope;
    for (size_t i = last; is_in_order && i-- > first && !b.is_terminated();) {
        scheduled[i].is_gone = true;
        if (scheduled[i].value && !was_gone[i - first])
            drop_owned(*scheduled[i].value);
    }
    is_left = is_left && !is_in_order;
    while (is_left) {
        uint32_t innermost = 0;
        for (size_t i = first; i < last; i++)
            if (scheduled[i].scope < dropped)
                innermost = std::max(innermost, scheduled[i].scope);
        is_left = false;
        for (size_t i = last; i-- > first && !b.is_terminated();) {
            is_left = is_left || scheduled[i].scope < innermost;
            if (scheduled[i].scope != innermost)
                continue;
            scheduled[i].is_gone = true;
            if (scheduled[i].value && !was_gone[i - first])
                drop_owned(*scheduled[i].value);
        }
        dropped = innermost;
    }
    for (size_t i = first; i < last; i++)
        scheduled[i].is_gone = was_gone[i - first];
}

void FunctionLowering::drop_leaving(size_t first, Leaves by, Label to)
{
    const Leaves outer = std::exchange(leaves_by, by);
    const Label outer_to = std::exchange(leaves_to, to);
    drop_scheduled(first, scheduled.size());
    leaves_by = outer;
    leaves_to = outer_to;
}

void FunctionLowering::drop_failed(size_t first, size_t last)
{
    for (size_t i = last; i < scheduled.size(); i++)
        scheduled[i].is_gone = true;
    drop_scheduled(first, last);
    for (size_t i = last; i < scheduled.size(); i++)
        scheduled[i].is_gone = false;
}

/* ... and forgotten, but for the temporaries that live as long as the variable
   of the `let` around them */
void FunctionLowering::end_scope(size_t first)
{
    size_t kept = first;
    for (size_t i = scheduled.size(); i-- > first;)
        if (scheduled[i].value && !scheduled[i].is_extended) {
            drop_scheduled(i, i + 1);
            scheduled[i].value = nullptr;
        }
    for (size_t i = first; i < scheduled.size(); i++)
        if (scheduled[i].value && scheduled[i].is_extended)
            scheduled[kept++] = scheduled[i];
    scheduled.resize(kept);
}

/* what the `super let`s of a block, whose are first to last, have bound goes
   before the others, of the scope around it: it is not the block's */
void FunctionLowering::leave_block(size_t &first, size_t &last)
{
    OwnedArray<Scheduled> own;
    size_t to = first;
    for (size_t i = first; i < last; i++) {
        if (!scheduled[i].outlives) {
            own.push_back(scheduled[i]);
            continue;
        }
        scheduled[to] = scheduled[i];
        scheduled[to].outlives--;
        scheduled[to++].scope = scope;
    }
    first = to;
    for (const Scheduled &one : own)
        scheduled[to++] = one;
}

/* a branch's: what is made in it does not outlive it, but for the temporaries
   of a `let`'s value, whose flags say whether this branch was taken */
void FunctionLowering::end_branch(size_t first)
{
    end_scope(first);
    for (size_t i = first; i < scheduled.size(); i++) {
        Owned &kept = *scheduled[i].value;
        if (kept.flag.id)
            continue;
        kept.flag = make_slot(1, 1);
        if (!b.is_terminated())
            set_flag(kept.flag, true);
    }
}

FunctionLowering::Branches FunctionLowering::begin_branches(const Expression &e)
{
    Branches made{.first = scheduled.size()};
    if (!e.may_keep || b.is_terminated())
        return made;
    made.unset = b.label();
    made.start = b.label();
    b.branch(made.unset);
    b.place(made.start);
    return made;
}

/* (which there are is known only now, but none is there before the branches
   are) */
void FunctionLowering::end_branches(const Branches &of)
{
    if (!of.unset.id)
        return;
    const Label end = b.label();
    b.branch(end);
    b.place(of.unset);
    for (size_t i = of.first; i < scheduled.size(); i++)
        set_flag(scheduled[i].value->flag, false);
    b.branch(of.start);
    b.place(end);
}

/* the temporaries in a `let`'s value that live as long as its variables
   (reference.destructors.scope.lifetime-extension); whether there may be some */
bool extend_temporaries(Expression *e)
{
    using Kind = Expression::Kind;
    bool found = false;
    switch (e->kind) {
    case Kind::Borrow: {
        Expression *base = e->left;
        base->is_extended = true;
        while (base->kind == Kind::Field || base->kind == Kind::Index ||
               base->kind == Kind::Dereference || base->kind == Kind::Borrow) {
            base = base->left;
            base->is_extended = true;
        }
        extend_temporaries(e->left);
        return true;
    }
    case Kind::Call:
        if (!e->variant)
            return false;
        [[fallthrough]];
    case Kind::Tuple:
    case Kind::Array:
    case Kind::Struct:
        for (Expression *item : e->items)
            found = extend_temporaries(item) || found;
        for (const FieldValue &f : e->fields)
            found = extend_temporaries(f.value) || found;
        return found;
    case Kind::Cast:
        return extend_temporaries(e->left);
    case Kind::Block:
        e->block->is_extended = true;
        if (e->block->tail)
            found = extend_temporaries(e->block->tail);
        for (const Statement &s : e->block->statements)
            found = found || s.is_super;
        return found;
    case Kind::Loop:
        /* 'a: { v } */
        if (e->is_labeled_block && e->block->tail->left)
            return extend_temporaries(e->block->tail->left);
        return false;
    case Kind::If:
        e->may_keep = true;
        found = extend_temporaries(e->third);
        if (e->right)
            found = extend_temporaries(e->right) || found;
        return found;
    case Kind::Match:
        e->may_keep = true;
        for (const Arm &arm : e->arms)
            found = extend_temporaries(arm.body) || found;
        return found;
    default:
        return false;
    }
}

/* p refers to what it is matched against: let ref x = f() */
bool binds_by_reference(const Pattern *p)
{
    bool found = p->kind == Pattern::Kind::Binding && p->by_reference;
    if (p->element)
        found = found || binds_by_reference(p->element);
    for (const FieldPattern &f : p->fields)
        found = found || binds_by_reference(f.pattern);
    for (const Pattern *alternative : p->alternatives)
        found = found || binds_by_reference(alternative);
    return found;
}

/* ---- destructors ---- */

/* a t is dropped.  (That of an enum, and of what may have been moved, may be
   none: it is not looked for) */
void FunctionLowering::refuse_drop(Type *t, Location at)
{
    Unmet missing;
    /* (while it unwinds nothing is refused: no constant's value is found so) */
    if (!is_in_constant || is_cleaning || b.is_terminated() ||
        !program.always_drops(t) ||
        program.is_constant_drop(t, Constness::Always, missing))
        return;
    crate.refuse_destructor(t, at);
}

void CrateLowering::refuse_destructor(Type *t, Location at)
{
    for (const uint32_t refused : refused_drops)
        if (refused == at.at)
            return;
    refused_drops.push_back(at.at);
    const Spelled spelled(program.types, t);
    program.unit.error(at, "E0493",
                       "destructor of `%s` cannot be evaluated at compile-time",
                       spelled.c_str());
}

void FunctionLowering::drop_owned(Owned &place)
{
    if (b.is_terminated())
        return;
    if (!place.flag.id && !place.gone.id && !place.first)
        refuse_drop(place.type, place.at);
    Label gone = b.label();
    if (place.flag.id)
        test(load_scalar(Scalar::Bool, place.flag), gone);
    Value address = address_of(place);
    /* (what is dropped in parts is looked at where it is) */
    if (place.gone.id || !place.first)
        address = aligned(place.type, address, packed_around(place));
    if (place.gone.id)
        drop_elements(place.type->element, address,
                      load_scalar(Scalar::U64, place.gone),
                      size_constant(place.type->length));
    else if (place.first)
        drop_partly(address, place);
    else
        drop_at(place.type, address);
    b.branch(gone);
    b.place(gone);
}

/* the destructor of the t at address runs, and those of its parts.  Of a type
   without a size, address is where a reference to it is */
void FunctionLowering::drop_at(Type *t, Value address)
{
    if (b.is_terminated() || !program.needs_drop(t))
        return;
    if (awaits_drops && program.awaits_drop(t)) {
        drop_awaiting(t, address);
        return;
    }
    if (t->is(Type::Kind::Object)) {
        Label none = b.label();
        const Value drop = table_part(Scalar::Ptr, address, 0);
        test(b.compare(Compare::Ne, drop, b.integer(vir::Type::Ptr, 0), false),
             none);
        call_drop(drop, types.unit_type, open_fat(address).address);
        b.branch(none);
        b.place(none);
    } else if (t->is(Type::Kind::Slice)) {
        const Reached all = open_fat(address);
        drop_elements(t->element, all.address, size_constant(0), all.length);
    } else if (t->is(Type::Kind::Array)) {
        drop_elements(t->element, address, size_constant(0),
                      size_constant(t->length));
    } else {
        call_drop(b.symbol_address(crate.drop_symbol(t)), t, address);
    }
}

void FunctionLowering::call_drop(Value function, Type *of, Value address)
{
    Type *parameter = types.pointer(of, true);
    call(function, {.items = &parameter, .count = 1}, types.unit_type, &address,
         {}, nullptr);
}

/* the elements from `at` to `end` of those at address */
void FunctionLowering::drop_elements(Type *element, Value address, Value at,
                                     Value end)
{
    const Value counter = make_slot(8, 8);
    store_scalar(Scalar::U64, counter, at);
    Label again = b.label(), done = b.label();
    b.place(again);
    at = load_scalar(Scalar::U64, counter);
    test(b.compare(Compare::Lt, at, end, false), done);
    store_scalar(Scalar::U64, counter,
                 combine(Binary::Add, at, size_constant(1)));
    const size_t rest = leave({.kind = Rest::Kind::Elements,
                               .type = element,
                               .address = address,
                               .counter = counter,
                               .end = end});
    drop_at(element,
            b.offset(address,
                     combine(Binary::Mul, at,
                             size_constant(program.layout_of(element).size))));
    scheduled.resize(rest);
    b.branch(again);
    b.place(done);
}

void FunctionLowering::ask_flags(const Owned &place)
{
    if (place.flag.id)
        flags_asked.push_back(place.flag.id);
    for (const Owned *part = place.first; part; part = part->next)
        ask_flags(*part);
}

/* what is dropped in parts goes in another order than all of it does: an
   array's elements that nothing is moved out of are not beside the others */
static bool is_reordered(const Owned &place)
{
    if (place.type->is(Type::Kind::Array) && place.type->length > 1)
        return true;
    for (const Owned *part = place.first; part; part = part->next)
        if (part->first && is_reordered(*part))
            return true;
    return false;
}

/* The place at address, which has parts something is moved out of.  In rustc its
   parts are dropped one by one only where some way to here moves one; else it
   is dropped as any value of its type.  Which it is settle_drops() knows */
void FunctionLowering::drop_partly(Value address, Owned &place)
{
    PartialDrop asked{
        .first = flags_asked.size(), .by = leaves_by, .to = leaves_to.id};
    if (is_reordered(place)) {
        ask_flags(place);
        for (const Owned *whole = place.parent; whole; whole = whole->parent)
            if (whole->flag.id)
                flags_asked.push_back(whole->flag.id);
    }
    asked.count = flags_asked.size() - asked.first;
    if (!asked.count) {
        drop_parts(place.type, address, &place);
        return;
    }
    const Label whole = b.label(), partly = b.label(), end = b.label();
    asked.block = b.open_number();
    asked.branch = b.branch_later(whole, partly);
    partial_drops.push_back(asked);
    b.place(partly);
    drop_parts(place.type, address, &place);
    b.branch(end);
    b.place(whole);
    drop_at(place.type, aligned(place.type, address, packed_around(place)));
    b.branch(end);
    b.place(end);
}

/* the elements of an array that something is moved out of, as in rustc: the last
   of those that are moved alone and of the runs between them is first, and a
   run's first element */
void FunctionLowering::drop_array(Type *t, Value address, Owned &place)
{
    struct Run {
        uint32_t from = 0, end = 0;
    };
    /* (longer ones are a loop) */
    constexpr uint32_t most_alone = 64;
    OwnedArray<Run> order;
    for (auto end = static_cast<uint32_t>(t->length); end;) {
        /* the last part before end, and behind it what is beside none */
        uint32_t behind = 0;
        for (const Owned *part = place.first; part; part = part->next)
            if (part->index < end)
                behind = std::max(behind, part->index + 1);
        uint32_t from = std::min(behind, end - 1);
        if (end - from > most_alone) {
            order.push_back({.from = from, .end = end});
        } else {
            for (uint32_t i = from; i < end; i++)
                order.push_back({.from = i, .end = i + 1});
        }
        end = from;
    }
    const size_t rest = scheduled.size();
    for (size_t i = order.size(); i-- > 0;) {
        const Run run = order[i];
        if (run.end - run.from > 1) {
            const Value counter = make_slot(8, 8);
            store_scalar(Scalar::U64, counter, size_constant(run.from));
            leave({.kind = Rest::Kind::Elements,
                   .type = t->element,
                   .address = address,
                   .counter = counter,
                   .end = size_constant(run.end)});
            continue;
        }
        leave({.kind = Rest::Kind::Part,
               .type = t,
               .address = address,
               .part = t->element,
               .index = run.from,
               .place = &place});
    }
    for (const Run &run : order) {
        if (scheduled.size() > rest)
            scheduled.pop_back();
        if (run.end - run.from > 1)
            drop_elements(t->element, address, size_constant(run.from),
                          size_constant(run.end));
        else
            drop_part(t, t->element, address, &place, 0, run.from);
    }
}

/* The blocks of a function that is made but for finish(): where a flag may be
   clear */
class ClearFlags
{
  public:
    using Edge = codegen::gen::FunctionBuilder::Edge;
    ClearFlags(FunctionBuilder &b, const OwnedArray<FlagChange> &all)
        : changes(all)
    {
        b.edges(edges);
        const uint32_t count = b.open_number() + 1;
        first.resize(count + 1);
        last.resize(count);
        is_reached.resize(count);
        for (const Edge &e : edges)
            first[e.from + 1]++;
        for (uint32_t i = 1; i <= count; i++)
            first[i] += first[i - 1];
        /* (the entry has the number 1) */
        is_reached[1] = true;
        waiting.push_back(1);
        spread(is_reached);
    }
    /* flag may be clear at the end of block: some way there clears it, and does
       not set it after that */
    bool may_be_clear(uint32_t flag, uint32_t block);

  private:
    enum class Last : uint8_t { None, Set, Clear };
    /* what the waiting blocks lead to is `is` too, but for a block that says
       something of the flag itself */
    void spread(OwnedArray<bool> &is);

    const OwnedArray<FlagChange> &changes;
    common::Owned<common::vector<Edge>> edges; /* by their `from` */
    OwnedArray<uint32_t> first, waiting;
    OwnedArray<Last> last; /* what each block says last of the flag */
    OwnedArray<bool> is_reached;
    /* the answers for the flag asked for last */
    uint32_t asked = 0;
    OwnedArray<bool> is_clear;
};

void ClearFlags::spread(OwnedArray<bool> &is)
{
    while (!waiting.empty()) {
        const uint32_t block = waiting[waiting.size() - 1];
        waiting.pop_back();
        for (uint32_t i = first[block]; i < first[block + 1]; i++) {
            const uint32_t to = edges[i].to;
            if (is[to] || last[to] != Last::None)
                continue;
            is[to] = true;
            waiting.push_back(to);
        }
    }
}

bool ClearFlags::may_be_clear(uint32_t flag, uint32_t block)
{
    if (flag == asked)
        return is_clear[block];
    asked = flag;
    is_clear.clear();
    is_clear.resize(is_reached.size());
    for (const FlagChange &change : changes) {
        if (change.flag != flag)
            continue;
        last[change.block] = Last::Clear;
        if (change.is_there)
            last[change.block] = Last::Set;
    }
    for (const FlagChange &change : changes)
        if (last[change.block] == Last::Clear && is_reached[change.block] &&
            !is_clear[change.block]) {
            is_clear[change.block] = true;
            waiting.push_back(change.block);
        }
    spread(is_clear);
    for (const FlagChange &change : changes)
        last[change.block] = Last::None;
    return is_clear[block];
}

/* A place is whole where no way to its drop clears a flag of its own and does
   not set it again; the drops that share their code agree */
void FunctionLowering::settle_drops()
{
    if (partial_drops.empty())
        return;
    ClearFlags flags(b, flag_changes);
    /* (those of one place together, which have its flags) */
    OwnedArray<size_t> order;
    for (size_t i = 0; i < partial_drops.size(); i++)
        order.push_back(i);
    std::sort(order.data(), order.data() + order.size(),
              [this](size_t x, size_t y) {
                  const uint32_t one = flags_asked[partial_drops[x].first];
                  const uint32_t other = flags_asked[partial_drops[y].first];
                  return one < other || (one == other && x < y);
              });
    OwnedArray<bool> is_partly;
    is_partly.resize(partial_drops.size());
    for (size_t first = 0, end = 0; first < order.size(); first = end) {
        const uint32_t flag = flags_asked[partial_drops[order[first]].first];
        uint32_t count = 0; /* (a part of the place has fewer) */
        while (end < order.size() &&
               flags_asked[partial_drops[order[end]].first] == flag)
            count = std::max(count, partial_drops[order[end++]].count);
        for (uint32_t k = 0; k < count; k++)
            for (size_t i = first; i < end; i++) {
                const PartialDrop &drop = partial_drops[order[i]];
                if (k < drop.count &&
                    flags.may_be_clear(flags_asked[drop.first + k], drop.block))
                    is_partly[order[i]] = true;
            }
        for (size_t i = first; i < end; i++) {
            const PartialDrop &drop = partial_drops[order[i]];
            bool is_whole = !is_partly[order[i]];
            for (size_t k = first; k < end && is_whole; k++)
                is_whole = !is_partly[order[k]] ||
                           !drop.shares(partial_drops[order[k]]);
            b.settle(drop.branch, is_whole);
        }
    }
}

/* the parts of the t at address, but for those that place says are gone */
void FunctionLowering::drop_parts(Type *t, Value address, Owned *place)
{
    if (t->is_coroutine()) {
        drop_coroutine(t, address);
        return;
    }
    if (program.is_box(*t)) {
        drop_box(t, address, place);
        return;
    }
    if (program.is_lang(*t, "manually_drop") ||
        (t->is(Type::Kind::Adt) && t->adt->is_union))
        return;
    if (t->is(Type::Kind::Array) && !place) {
        drop_at(t, address);
        return;
    }
    if (t->is(Type::Kind::Array)) {
        drop_array(t, address, *place);
        return;
    }
    const Layout &layout = program.layout_of(t);
    Value tag;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum && !layout.is_single)
        tag = load_tag(t, address);
    Label end = b.label();
    for (uint32_t n = 0; n < layout.variants.count; n++) {
        const List<FieldLayout> &fields = layout.variants[n];
        bool is_needed = false;
        for (const FieldLayout &field : fields)
            is_needed = is_needed || program.needs_drop(field.type);
        if (!is_needed || !layout.may_be(n))
            continue;
        Label next = b.label();
        if (tag.id)
            test(b.compare(Compare::Eq, tag,
                           b.integer(tag.type, t->adt->variants[n].value),
                           false),
                 next);
        const size_t rest = scheduled.size();
        for (uint32_t i = fields.count; i-- > 0;)
            if (program.needs_drop(fields[i].type))
                leave({.kind = Rest::Kind::Part,
                       .type = t,
                       .address = address,
                       .part = fields[i].type,
                       .variant = n,
                       .index = i,
                       .place = place});
        for (uint32_t i = 0; i < fields.count; i++) {
            if (!program.needs_drop(fields[i].type))
                continue;
            if (scheduled.size() > rest)
                scheduled.pop_back();
            drop_part(t, fields[i].type, address, place, n, i);
        }
        b.branch(end);
        b.place(next);
        if (!tag.id)
            break;
    }
    b.branch(end);
    b.place(end);
}

void FunctionLowering::drop_part(Type *whole, Type *t, Value address,
                                 Owned *place, uint32_t variant, uint32_t index)
{
    if (!program.needs_drop(t))
        return;
    Owned *part = nullptr;
    if (place)
        part = find_part(*place, Owned::Kind::Field, variant, index);
    if (part) {
        drop_owned(*part);
        return;
    }
    if (program.unsized_tail(whole)) {
        drop_at(t, reference_to(field_of(whole, open_fat(address), index), {}));
        return;
    }
    uint32_t packed = program.layout_of(whole).packed;
    if (place)
        if (const uint32_t around = packed_around(*place);
            around && (!packed || around < packed))
            packed = around;
    drop_at(t, aligned(t, b.offset(address, offset_in(whole, variant, index)),
                       packed));
}

/* a Box, whose destructor is the compiler's: what it has, then its memory */
void FunctionLowering::drop_box(Type *t, Value address, Owned *place)
{
    Type *content = t->arguments[0];
    const Value pointer = box_pointer(t, address);
    const size_t rest =
        leave({.kind = Rest::Kind::Box, .type = t, .address = address});
    /* (rustc waits for nothing that is in a box) */
    const bool awaited = std::exchange(awaits_drops, false);
    if (place)
        drop_owned(*place->first);
    else
        drop_at(content, pointer);
    awaits_drops = awaited;
    scheduled.resize(rest);
    free_box(t, address);
}

void FunctionLowering::free_box(Type *t, Value address)
{
    if (b.is_terminated())
        return;
    const List<FieldLayout> &fields = program.layout_of(t).variants[0];
    /* (1.101's has a Drop that only gives the memory back) */
    if (!program.box_free) {
        call_function(program.method_named(*program.drop_trait, "drop", t),
                      &address, {});
        for (uint32_t i = 1; i < fields.count; i++)
            drop_at(fields[i].type,
                    b.offset(address, static_cast<int64_t>(fields[i].offset)));
        return;
    }
    OwnedArray<Value> arguments;
    for (const FieldLayout &field : fields)
        arguments.push_back(load(
            field.type, b.offset(address, static_cast<int64_t>(field.offset))));
    call_function(types.definition(program.box_free, t->arguments),
                  arguments.data(), {});
}

/* the function that drops the `of` its parameter has the address of */
void FunctionLowering::run_drop(Type *of)
{
    Type *parameter = types.pointer(of, true);
    OwnedArray<Value> received;
    receive({.parameters = unit.pool.list(&parameter, 1),
             .result = types.unit_type},
            received);
    const Value address = load(parameter, received[0]);
    if (program.has_destructor(of) && !program.is_box(*of)) {
        leave({.type = of, .address = address});
        call_function(program.method_named(*program.drop_trait, "drop", of),
                      &address, {});
        scheduled.clear();
    }
    drop_parts(of, address, nullptr);
    if (!b.is_terminated())
        b.return_void();
}

/* that function, which is made later: a type may have itself as a part */
Symbol CrateLowering::drop_symbol(Type *of)
{
    if (of->drop_symbol)
        return of->drop_symbol;
    of->drop_symbol = private_function(".Ldrop.%u");
    pending_drops.push_back(of);
    drops.push_back(of);
    return of->drop_symbol;
}

Type *CrateLowering::dropped_by(Symbol symbol) const
{
    size_t first = 0, last = drops.size();
    while (first < last) {
        const size_t middle = first + (last - first) / 2;
        if (drops[middle]->drop_symbol < symbol)
            first = middle + 1;
        else
            last = middle;
    }
    if (first < drops.size() && drops[first]->drop_symbol == symbol)
        return drops[first];
    return nullptr;
}

void CrateLowering::make_drop(Type *of)
{
    Type *parameter = program.types.pointer(of, true);
    lower_body(of, of->drop_symbol, Role::Drop,
               {.parameters = program.unit.pool.list(&parameter, 1),
                .result = program.types.unit_type},
               {});
}

} // namespace rust

} // extern "C++"
