/*
 * implementable.cpp: which item is behind each #[eii] (parse-implementable.cpp),
 * and whether it fits its declaration.
 */
module;

#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* a function against the declaration that it is for */
void Checker::check_implementation(const Implementation &one)
{
    Function *own = one.function, *declared = one.of->function;
    const Name name = one.of->name;
    if (own->generics.count) {
        unit.error(own->at, nullptr,
                   "`%.*s` cannot have generic parameters other than lifetimes",
                   unit.length_of(own->name), unit.text_of(own->name));
        return;
    }
    if (own->parameters.count != declared->parameters.count) {
        unit.error(own->at, "E0806",
                   "`%.*s` has %u parameters but #[%.*s] requires it to have "
                   "%u",
                   unit.length_of(own->name), unit.text_of(own->name),
                   own->parameters.count, unit.length_of(name),
                   unit.text_of(name), declared->parameters.count);
        return;
    }
    if (early_lifetimes(*own) != early_lifetimes(*declared)) {
        unit.error(own->at, nullptr,
                   "lifetime parameters or bounds of `%.*s` do not match the "
                   "declaration",
                   unit.length_of(own->name), unit.text_of(own->name));
        return;
    }
    const SignatureTypes a = program.signature_of(types.definition(own, {}));
    const SignatureTypes b =
        program.signature_of(types.definition(declared, {}));
    Location at;
    for (uint32_t n = 0; n < a.parameters.count && !at.at; n++)
        if (!types.unify(a.parameters[n], b.parameters[n]))
            at = own->parameters[n].type->at;
    if (!at.at && !types.unify(a.result, b.result)) {
        at = own->at;
        if (own->result)
            at = own->result->at;
    }
    if (at.at)
        unit.error(at, "E0806",
                   "function `%.*s` has a type that is incompatible with the "
                   "declaration of `#[%.*s]`",
                   unit.length_of(own->name), unit.text_of(own->name),
                   unit.length_of(name), unit.text_of(name));
}

void Checker::check_implementation_of_static(const Implementation &one)
{
    Constant &own = *one.constant, &declared = *one.of->constant;
    const Name name = one.of->name;
    if (own.is_mutable != declared.is_mutable) {
        unit.error(one.at, nullptr,
                   "mutability does not match with the definition of`#[%.*s]`",
                   unit.length_of(name), unit.text_of(name));
        return;
    }
    if (own.is_unsafe != declared.is_unsafe) {
        unit.error(one.at, nullptr,
                   "safety does not match with the definition of`#[%.*s]`",
                   unit.length_of(name), unit.text_of(name));
        return;
    }
    if (!types.unify(program.constant_type(own),
                     program.constant_type(declared)))
        unit.error(own.at, "E0806",
                   "static `%.*s` has a type that is incompatible with the "
                   "declaration of `#[%.*s]`",
                   unit.length_of(own.name), unit.text_of(own.name),
                   unit.length_of(name), unit.text_of(name));
}

void Checker::check_implementables()
{
    for (Implementable *of : unit.implementables)
        if (of->declared)
            if (const Definitions *d =
                    unit.definitions(of->module, of->declared);
                d && d->function) {
                of->function = d->function;
                of->function->implementable = of;
            }
    const Constant *before = nullptr;
    for (const Implementation &one : unit.implementations) {
        Implementable &of = *one.of;
        if (!of.function && !of.constant)
            continue;
        const char *wanted = nullptr;
        if (of.function && !one.function)
            wanted = "function";
        else if (of.constant && !one.constant)
            wanted = "static";
        if (wanted) {
            unit.error(one.at, nullptr, "`#[%.*s]` must be used on a %s",
                       unit.length_of(of.name), unit.text_of(of.name), wanted);
        } else if (of.is_unsafe && !one.is_unsafe) {
            unit.error(one.at, nullptr, "`#[%.*s]` is unsafe to implement",
                       unit.length_of(of.name), unit.text_of(of.name));
        } else if (one.constant && one.constant == before) {
            unit.error(one.constant->at, nullptr,
                       "static cannot implement multiple EIIs");
        } else if (one.function) {
            check_implementation(one);
        } else {
            check_implementation_of_static(one);
        }
        before = one.constant;
        if (of.is_repeated || one.is_default)
            continue;
        of.is_repeated = of.implementation && !of.implementation->is_default;
        if (of.is_repeated) {
            Location first;
            if (of.implementation->function)
                first = of.implementation->function->at;
            else
                first = of.implementation->constant->at;
            unit.error(first, nullptr, "multiple implementations of `#[%.*s]`",
                       unit.length_of(of.name), unit.text_of(of.name));
        } else {
            of.implementation = &one;
        }
    }
    for (const Implementable *of : unit.implementables) {
        if (of->constant && of->constant->is_mutable)
            unit.error(of->at, nullptr,
                       "`#[eii]` cannot be used on mutable statics");
        if (of->constant && of->constant->value)
            unit.error(of->constant->value->at, nullptr,
                       "`#[eii]` cannot be used on statics with a value");
        if (of->function && of->function->generics.count)
            unit.error(of->function->at, "E0044",
                       "externally implementable items may not have type "
                       "parameters");
        const bool has_own = (of->function && of->function->body) ||
                             (of->constant && of->constant->value);
        /* (one without a name was an error) */
        if (!has_own && !of->implementation && !unit.is_library && of->name)
            unit.error(of->at, nullptr, "`#[%.*s]` required, but not found",
                       unit.length_of(of->name), unit.text_of(of->name));
    }
}

} // namespace rust

} // extern "C++"
