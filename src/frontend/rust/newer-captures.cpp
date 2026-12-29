/*
 * newer-captures.cpp: the lint rust_2021_incompatible_closure_captures: a
 * closure of an earlier edition that would have parts of a variable from 2021
 * on, where that is seen: a destructor runs at another time, or the closure has
 * another set of traits.
 */
module;

#include <algorithm>
#include <array>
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

class NewerCaptures
{
  public:
    NewerCaptures(Program &of, const Expression &closure_made,
                  const OwnedArray<Capture> &all)
        : program(of), made(closure_made), captures(all)
    {
        traits = {program.clone_trait,
                  program.sync_trait,
                  program.lang_trait("send_trait"),
                  program.unpin_trait,
                  program.lang_trait("unwind_safe_trait"),
                  program.lang_trait("ref_unwind_safe_trait")};
    }
    void check(Local *local);
    void report() const;

  private:
    /* a destructor that is seen to run (rustc_insignificant_dtor) */
    bool drops_visibly(Type *t, uint32_t depth);
    /* ... of a part of t that none of the places in it is */
    bool leaves(Type *t, const OwnedArray<List<PlaceStep>> &moved,
                uint32_t depth);
    /* what the closure has of a t that it uses so */
    Type *held(Type *t, Use use);

    Program &program;
    const Expression &made;
    const OwnedArray<Capture> &captures;
    std::array<const Trait *, 6> traits{};
    bool changes_drop = false, changes_traits = false;
};

/* (deeper is a type in ever larger ones) */
static constexpr uint32_t deepest = 40;

bool NewerCaptures::drops_visibly(Type *t, uint32_t depth)
{
    t = program.types.resolve(t, true);
    switch (t->kind) {
    case Type::Kind::Parameter:
    case Type::Kind::Opaque:
        return !program.is_copy(t);
    default:
        break;
    }
    if (!t->has_parameter && !program.needs_drop(t))
        return false;
    if (depth > deepest || t->is(Type::Kind::Object) || t->is_coroutine())
        return true;
    bool found = false;
    if (t->is(Type::Kind::Array) || t->is(Type::Kind::Slice))
        found = drops_visibly(t->element, depth + 1);
    if (t->is(Type::Kind::Tuple))
        for (Type *element : t->arguments)
            found = found || drops_visibly(element, depth + 1);
    if (t->is(Type::Kind::Closure))
        for (const Capture &c : t->closure->captures)
            found = found || drops_visibly(c.type, depth + 1);
    if (!t->is(Type::Kind::Adt) || t->adt->is_union ||
        program.is_lang(*t, "manually_drop"))
        return found;
    if (t->adt->has_minor_destructor || program.is_box(*t)) {
        for (Type *argument : t->arguments)
            found = found || drops_visibly(argument, depth + 1);
        return found;
    }
    if (program.drop_trait && program.satisfies(t, *program.drop_trait))
        return true;
    for (const Variant &v : t->adt->variants)
        for (uint32_t i = 0; i < v.fields.count; i++)
            found =
                found || drops_visibly(program.field_type(t, v, i), depth + 1);
    return found;
}

bool NewerCaptures::leaves(Type *t, const OwnedArray<List<PlaceStep>> &moved,
                           uint32_t depth)
{
    if (moved.empty())
        return drops_visibly(t, 0);
    for (const List<PlaceStep> &steps : moved)
        if (steps.count == depth)
            return false;
    t = TypeTable::known(t);
    const bool is_struct = t->is(Type::Kind::Adt) && !t->adt->is_enum;
    if (!is_struct && !t->is(Type::Kind::Tuple))
        return false;
    uint32_t count = t->arguments.count;
    if (is_struct)
        count = t->adt->variants[0].fields.count;
    bool found = false;
    for (uint32_t i = 0; i < count; i++) {
        OwnedArray<List<PlaceStep>> of_field;
        for (const List<PlaceStep> &steps : moved)
            if (!steps[depth].is_dereference && steps[depth].field == i)
                of_field.push_back(steps);
        Type *field = nullptr;
        if (is_struct)
            field = program.field_type(t, t->adt->variants[0], i);
        else
            field = t->arguments[i];
        found = found || leaves(field, of_field, depth + 1);
    }
    return found;
}

Type *NewerCaptures::held(Type *t, Use use)
{
    if (made.is_move || use == Use::Move)
        return t;
    return program.types.reference(t, use == Use::Write);
}

void NewerCaptures::check(Local *local)
{
    OwnedArray<List<PlaceStep>> moved;
    Use most = Use::Read;
    bool is_captured = false, is_in_parts = false;
    for (const Capture &c : captures) {
        if (c.local != local)
            continue;
        is_captured = true;
        is_in_parts = is_in_parts || !c.steps.empty();
        most = std::max(most, c.use);
        if (made.is_move || c.use == Use::Move)
            moved.push_back(c.steps);
    }
    if (!is_captured) {
        changes_drop =
            changes_drop || (made.is_move && drops_visibly(local->type, 0));
        return;
    }
    if (!is_in_parts)
        return;
    changes_drop =
        changes_drop || (!moved.empty() && drops_visibly(local->type, 0) &&
                         leaves(local->type, moved, 0));
    Type *whole = held(local->type, most);
    for (const Trait *t : traits) {
        if (!t || !program.satisfies(whole, *t))
            continue;
        for (const Capture &c : captures) {
            if (c.local != local || c.steps.empty())
                continue;
            Type *part =
                program.types.resolve(c.steps[c.steps.count - 1].type, true);
            changes_traits =
                changes_traits || !program.satisfies(held(part, c.use), *t);
        }
    }
}

void NewerCaptures::report() const
{
    const char *what = "drop order and which traits the closure implements";
    if (!changes_traits)
        what = "drop order";
    else if (!changes_drop)
        what = "which traits the closure implements";
    if (changes_drop || changes_traits)
        program.unit.lint(Lint::NewerCaptures, made.at,
                          "changes to closure capture in Rust 2021 will affect "
                          "%s",
                          what);
}

} // namespace

void check_newer_captures(Program &program, const Expression &made,
                          const List<Capture> &now,
                          const OwnedArray<Capture> &newer)
{
    NewerCaptures check(program, made, newer);
    for (const Capture &c : now)
        check.check(c.local);
    check.report();
}

} // namespace rust

} // extern "C++"
