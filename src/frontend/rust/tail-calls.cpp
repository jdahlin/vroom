/*
 * tail-calls.cpp: `become f(..)`, a call whose frame takes the place of the one
 * that it is in (feature explicit_tail_calls), so that the two functions have to
 * be called in the same way.
 */
module;

#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* the value is that of the function as it is: nothing is made of it after the
   call */
void Checker::check_become(Expression *e)
{
    if (closure) {
        unit.error(e->at, nullptr, "`become` is not allowed in closures");
        check(e->left, nullptr);
        return;
    }
    Type *t = TypeTable::known(check(e->left, result));
    if (t->is(Type::Kind::Never) !=
            TypeTable::known(result)->is(Type::Kind::Never) ||
        !types.unify(result, t))
        mismatch(e->left->at, result, t);
}

static bool is_operator(const Expression &e)
{
    switch (e.kind) {
    case Expression::Kind::Binary:
    case Expression::Kind::Not:
    case Expression::Kind::Negate:
    case Expression::Kind::Index:
    case Expression::Kind::CompoundAssign:
    case Expression::Kind::LogicalAnd:
    case Expression::Kind::LogicalOr:
        return true;
    default:
        return false;
    }
}

void Checker::finish_become(const Expression &e)
{
    const Expression &call = *e.left;
    if (!checked)
        return;
    if (is_operator(call)) {
        unit.error(e.at, nullptr, "`become` does not support operators");
        return;
    }
    if ((call.kind != Expression::Kind::Call &&
         call.kind != Expression::Kind::MethodCall) ||
        call.variant) {
        unit.error(e.at, nullptr, "`become` requires a function call");
        return;
    }
    const Function &own = *checked->function;
    if (program.is_tracked(checked)) {
        unit.error(e.at, nullptr,
                   "a function marked with `#[track_caller]` cannot perform a "
                   "tail-call");
        return;
    }
    SignatureTypes its;
    Convention how;
    if (call.callee) {
        const Function &f = *call.callee->function;
        if (f.intrinsic != Intrinsic::None) {
            unit.error(e.at, nullptr, "tail calling intrinsics is not allowed");
            return;
        }
        if (f.trait && f.trait->marker == Marker::Callable) {
            unit.error(e.at, nullptr,
                       "tail calls can only be performed with function "
                       "definitions or pointers");
            return;
        }
        its = program.signature_of(call.callee);
        how = f.convention();
    } else {
        const Type *t = used_type(call.left);
        if (t->is(Type::Kind::Closure)) {
            unit.error(e.at, nullptr,
                       "tail calling closures directly is not allowed");
            return;
        }
        if (!t->is(Type::Kind::Function) || call.peeled ||
            call.left->adjusted_count) {
            unit.error(e.at, nullptr,
                       "tail calls can only be performed with function "
                       "definitions or pointers");
            return;
        }
        its = {.parameters = t->arguments, .result = t->element};
        how = t->convention;
    }
    if (how.is_variadic || own.is_variadic) {
        unit.error(e.at, nullptr, "c-variadic functions can't be tail-called");
        return;
    }
    if (how.is_c != own.is_c || how.is_unwinding != own.is_unwinding) {
        unit.error(e.at, nullptr, "mismatched function ABIs");
        return;
    }
    const SignatureTypes here = program.signature_of(own_definition);
    bool is_same =
        its.parameters.count == here.parameters.count &&
        types.resolve(its.result, false) == types.resolve(here.result, false);
    for (uint32_t i = 0; is_same && i < its.parameters.count; i++)
        is_same = types.resolve(its.parameters[i], false) ==
                  types.resolve(here.parameters[i], false);
    if (!is_same)
        unit.error(e.at, nullptr,
                   "mismatched signatures: `become` requires caller and callee "
                   "to have matching signatures");
}

} // namespace rust

} // extern "C++"
