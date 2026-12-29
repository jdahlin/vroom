/*
 * constant-borrows.cpp: what the value of a constant may refer to.
 *
 * `&f()` in the value of a constant or static is there as long as the program
 * is, so it is refused where it could be changed through the reference
 * (reference.const-eval.const-expr.borrows).
 */
module;

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

using Kind = Expression::Kind;

struct Given {
    const Local *local = nullptr;
    const Expression *value = nullptr;
};

class ConstantBorrows
{
  public:
    ConstantBorrows(Program &p, bool is_changed)
        : program(p), unit(p.unit), may_change(is_changed)
    {
    }
    void walk(const Expression &e);

  private:
    void borrow(const Expression &e);
    void enter(const Block &b);
    bool holds_cell(const Expression &e);
    bool items_hold_cell(const Expression &e);

    Program &program;
    Unit &unit;
    OwnedArray<Given> variables;
    bool may_change = false; /* of a `static mut` */
};

/* what e, a place, is a part of */
const Expression &whole_of(const Expression &e)
{
    const Expression *whole = &e;
    while (whole->adjustment == Adjustment::None && whole->steps.empty() &&
           !whole->peeled &&
           (whole->kind == Kind::Field ||
            (whole->kind == Kind::Index && !whole->callee)))
        whole = whole->left;
    return *whole;
}

bool is_temporary(const Expression &e)
{
    switch (e.kind) {
    case Kind::Path:
        return !e.local && !(e.constant && e.constant->is_static);
    case Kind::Field:
    case Kind::Index:
    case Kind::Dereference:
        return false;
    default:
        return true;
    }
}

void ConstantBorrows::enter(const Block &b)
{
    for (const Statement &s : b.statements)
        if (s.pattern && s.value && s.pattern->kind == Pattern::Kind::Binding)
            variables.push_back({.local = s.pattern->local, .value = s.value});
}

bool ConstantBorrows::items_hold_cell(const Expression &e)
{
    bool holds = e.left && e.kind == Kind::Struct && holds_cell(*e.left);
    for (const Expression *item : e.items)
        holds = holds || holds_cell(*item);
    for (const FieldValue &f : e.fields)
        holds = holds || holds_cell(*f.value);
    return holds;
}

/* whether the value of e may have a cell in it: None has not, whatever it is
   an Option of */
bool ConstantBorrows::holds_cell(const Expression &e)
{
    if (!program.has_cell(e.type))
        return false;
    switch (e.kind) {
    case Kind::Path:
        for (const Given &given : variables)
            if (e.local && given.local == e.local)
                return holds_cell(*given.value);
        if (e.constant && !e.constant->is_static && e.constant->value)
            return holds_cell(*e.constant->value);
        return false;
    case Kind::Call:
        return !e.variant || items_hold_cell(e);
    case Kind::Tuple:
    case Kind::Array:
        return items_hold_cell(e);
    case Kind::Struct:
        return program.is_lang(*e.type, "unsafe_cell") || items_hold_cell(e);
    case Kind::Block:
        enter(*e.block);
        return e.block->tail && holds_cell(*e.block->tail);
    case Kind::Loop:
    case Kind::If:
    case Kind::Match:
        return false;
    default:
        return true;
    }
}

void ConstantBorrows::borrow(const Expression &e)
{
    const Expression &whole = whole_of(*e.left);
    if (!e.is_raw && is_temporary(whole)) {
        if (e.is_mutable && !may_change)
            unit.error(e.at, "E0764",
                       "mutable borrows of temporaries that have their "
                       "lifetime extended until the end of the program are not "
                       "allowed");
        else if (!e.is_mutable && program.has_cell(e.left->type) &&
                 holds_cell(whole))
            unit.error(e.at, "E0492",
                       "interior mutable shared borrows of temporaries that "
                       "have their lifetime extended until the end of the "
                       "program are not allowed");
    }
    walk(*e.left);
}

/* reference.destructors.scope.lifetime-extension.exprs */
void ConstantBorrows::walk(const Expression &e)
{
    switch (e.kind) {
    case Kind::Borrow:
        borrow(e);
        return;
    case Kind::Call:
        if (!e.variant)
            return;
        [[fallthrough]];
    case Kind::Tuple:
    case Kind::Array:
    case Kind::Struct:
        for (const Expression *item : e.items)
            walk(*item);
        for (const FieldValue &f : e.fields)
            walk(*f.value);
        return;
    case Kind::Cast:
        walk(*e.left);
        return;
    case Kind::Block:
        enter(*e.block);
        if (e.block->tail)
            walk(*e.block->tail);
        return;
    case Kind::If:
        walk(*e.third);
        if (e.right)
            walk(*e.right);
        return;
    case Kind::Match:
        for (const Arm &arm : e.arms)
            walk(*arm.body);
        return;
    default:
        return;
    }
}

} // namespace

/* value, of a constant, a static or a const { }, once it is checked */
void Checker::check_constant_borrows(const Expression &value, bool may_change)
{
    if (!environment.module->in_core)
        ConstantBorrows(program, may_change).walk(value);
}

} // namespace rust

} // extern "C++"
