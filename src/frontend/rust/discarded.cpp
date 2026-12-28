/*
 * discarded.cpp: lints about values that are gone too early or never used: what
 * a `let _` drops, a pointer into a temporary, a map() that nobody iterates
 * over, and a `for` over an Option.
 */
module;

#include <array>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

class Discarded
{
  public:
    explicit Discarded(Program &of) : program(of), unit(of.unit)
    {
    }
    void let(const Statement &s);
    void statement(const Expression &e);
    void drop(const Expression &e, Location at);
    void loop(const Expression &e);
    void pointer(const Expression &e);

  private:
    bool is_library(const Type *t, const char *name) const
    {
        return t->is(Type::Kind::Adt) && t->adt->module->in_core &&
               unit.is_named(t->adt->name, name);
    }
    Type *known(Type *t) const
    {
        return program.types.resolve(t, false);
    }
    bool has_lock(Type *t) const;
    bool locks(const Pattern *p) const;
    bool owns_what_is_lent(Type *t) const;

    Program &program;
    Unit &unit;
};

bool Discarded::has_lock(Type *t) const
{
    t = known(t);
    if (is_library(t, "MutexGuard") || is_library(t, "RwLockReadGuard") ||
        is_library(t, "RwLockWriteGuard"))
        return true;
    for (Type *argument : t->arguments)
        if (has_lock(argument))
            return true;
    return t->element && has_lock(t->element);
}

/* each `_` for a lock's guard */
bool Discarded::locks(const Pattern *p) const
{
    bool found = false;
    if (p->kind == Pattern::Kind::Wildcard && !p->is_never && p->whole &&
        has_lock(p->whole)) {
        unit.lint(Lint::LetUnderscoreLock, p->at,
                  "non-binding let on a synchronization lock");
        return true;
    }
    if (p->element)
        found = locks(p->element);
    for (const FieldPattern &f : p->fields)
        if (f.pattern)
            found = locks(f.pattern) || found;
    return found;
}

/* let _ = e; */
void Discarded::drop(const Expression &e, Location at)
{
    /* (one that is not known to have none counts) */
    Type *t = known(e.type);
    if ((t->is(Type::Kind::Parameter) && !program.is_copy(t)) ||
        program.needs_drop(program.types.erase(t)))
        unit.lint(Lint::LetUnderscoreDrop, at,
                  "non-binding let on a type that has a destructor");
}

void Discarded::let(const Statement &s)
{
    /* (an `async fn`'s own, of a parameter `_`) */
    if (s.value->kind == Expression::Kind::Path &&
        s.value->at.at == s.pattern->at.at &&
        s.value->at.expansion == s.pattern->at.expansion)
        return;
    if (locks(s.pattern) || s.pattern->kind != Pattern::Kind::Wildcard)
        return;
    drop(*s.value, s.at);
}

/* a.map(f); of an f that gives nothing */
void Discarded::statement(const Expression &e)
{
    if (e.kind == Expression::Kind::Assign &&
        e.left->kind == Expression::Kind::Path && e.left->path &&
        e.left->path->segments.count == 1 && !e.left->local &&
        unit.is_named(e.left->path->last().name, "_"))
        drop(*e.right, e.left->at);
    if (e.kind != Expression::Kind::MethodCall || !e.callee ||
        e.items.count != 1 || !e.callee->is(Type::Kind::Definition))
        return;
    const Function &f = *e.callee->function;
    if (!f.trait || !f.trait->module->in_core ||
        !unit.is_named(f.name, "map") ||
        !unit.is_named(f.trait->name, "Iterator"))
        return;
    Type *mapped = known(e.items[0]->type);
    const Type *result = nullptr;
    if (mapped->is(Type::Kind::Closure))
        result = known(mapped->closure->result);
    else if (mapped->is(Type::Kind::Definition) && mapped->function)
        result = known(program.signature_of(mapped).result);
    if (result && (result->is_unit() || result->is(Type::Kind::Never)))
        unit.lint(Lint::MapUnitFn, starts_at(e),
                  "`Iterator::map` call that discard the iterator's values");
}

void Discarded::loop(const Expression &e)
{
    if (unit.is_of_library(e.at))
        return;
    const Type *t = known(e.left->type);
    const char *article = "an", *reference = "";
    if (t->is(Type::Kind::Reference)) {
        article = "a";
        reference = "&";
        if (t->is_mutable)
            reference = "&mut ";
        t = known(t->element);
    }
    const char *name = "Option";
    if (is_library(t, "Result")) {
        article = "a";
        name = "Result";
    } else if (!is_library(t, "Option")) {
        return;
    }
    unit.lint(Lint::ForLoopsOverFallibles,
              unit.outermost_call(starts_at(*e.left)),
              "for loop over %s `%s%s`. This is more readably written as an "
              "`if let` statement",
              article, reference, name);
}

/* whether what its as_ptr() leads to ends with it */
bool Discarded::owns_what_is_lent(Type *t) const
{
    t = known(t);
    if (t->is(Type::Kind::Array))
        return true;
    if (program.is_box(*t)) {
        const Type *inner = known(t->arguments[0]);
        return inner->is(Type::Kind::Slice) || inner->is(Type::Kind::Str) ||
               is_library(inner, "CStr") || owns_what_is_lent(t->arguments[0]);
    }
    static constexpr auto owners = std::to_array<const char *>(
        {"CString", "String", "Vec", "Cell", "RefCell", "MaybeUninit",
         "UnsafeCell", "SyncUnsafeCell"});
    bool owns = false;
    for (const char *owner : owners)
        owns = owns || is_library(t, owner);
    return owns;
}

static bool is_temporary(const Expression &e)
{
    switch (e.kind) {
    case Expression::Kind::Call:
    case Expression::Kind::MethodCall:
    case Expression::Kind::Binary:
    case Expression::Kind::If:
    case Expression::Kind::Loop:
    case Expression::Kind::Match:
    case Expression::Kind::Block:
        return true;
    default:
        return false;
    }
}

void Discarded::pointer(const Expression &e)
{
    const Function &f = *e.callee->function;
    /* (what Deref gives of it) */
    const Expression *from = e.left;
    while (from->kind == Expression::Kind::Dereference)
        from = from->left;
    if (!f.module->in_core || e.items.count || !is_temporary(*from) ||
        !known(e.type)->is(Type::Kind::Pointer) ||
        !(unit.is_named(f.name, "as_ptr") || unit.is_named(f.name, "get") ||
          unit.is_named(f.name, "as_mut_ptr")) ||
        !owns_what_is_lent(from->type))
        return;
    unit.lint(Lint::DanglingPointers, e.at,
              "this creates a dangling pointer because temporary `%s` is "
              "dropped at end of statement",
              Spelled(program.types, known(from->type)).c_str());
}

} // namespace

void report_let(Program &program, const Statement &s)
{
    Discarded(program).let(s);
}

void report_statement(Program &program, const Expression &e)
{
    Discarded(program).statement(e);
}

void report_loop(Program &program, const Expression &e)
{
    Discarded(program).loop(e);
}

void report_pointers(Program &program, const Flow &flow)
{
    for (const Expression *e : flow.lent)
        Discarded(program).pointer(*e);
}

} // namespace rust

} // extern "C++"
