/*
 * usual-deallocation.cpp: [basic.stc.dynamic.deallocation] (the header's).
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :model;

extern "C++" {

namespace cplusplus::sema2
{

/* those `std_` declares */
static void add_types(Context &context, Namespace std_, AllocationTypes &types)
{
    /* (asked to tell one allocation function from another: the unit depends
       on the function it then calls, not on these) */
    context.aside(true);
    for (Declaration d :
         context.declared_in(std_.members(), context.name_of("align_val_t")))
        if (auto e = d.as_enumeration())
            types.align = Type::of_enumeration(*e);
    for (Declaration d : context.declared_in(
             std_.members(), context.name_of("destroying_delete_t")))
        if (auto c = d.as_class())
            types.destroying = Type::of_class(*c);
    for (Declaration d :
         context.declared_in(std_.members(), context.name_of("nothrow_t")))
        if (auto c = d.as_class())
            types.nothrow = context.reference_to(
                context.qualified(Type::of_class(*c), {.const_ = true}), true);
    context.aside(false);
}

AllocationTypes allocation_types(Context &context)
{
    AllocationTypes types{
        .size = Type::fundamental(context.size_type()),
        .align = none_value,
        .destroying = none_value,
        .nothrow = none_value,
    };
    ReachableNames reachable(context);
    for (Declaration named :
         context.declared_in(context.global_scope(), context.name_of("std")))
        if (auto std_ = named.as_namespace())
            add_types(context, *std_, types);
    if (auto std_ = context.undeclared_std())
        add_types(context, *std_, types);
    return types;
}

Optional<UsualParameters> usual_parameters(Function f,
                                           const AllocationTypes &types)
{
    /* /3: a specialization of a function template is never one */
    ParameterList parameters = f.parameters();
    if (parameters.empty() || parameters.variadic() || f.specialization())
        return none_value;
    UsualParameters usual;
    uint32_t i = 0;
    for (Parameter parameter : parameters) {
        Type type = parameter.type.unqualified();
        uint32_t at = i++;
        if (at == 0)
            continue;
        if (at == 1 && types.destroying && type == *types.destroying)
            usual.destroying = true;
        else if (!usual.sized && !usual.aligned && type == types.size)
            usual.sized = true;
        else if (!usual.aligned && types.align && type == *types.align)
            usual.aligned = true;
        else
            return none_value;
    }
    return usual;
}

Optional<Function> usual_deallocation(const LookupResult &found,
                                      const AllocationTypes &types,
                                      DeallocationWanted wanted)
{
    Optional<Function> best;
    uint32_t best_rank = 0;
    for (Declaration d : found) {
        auto f = d.as_function();
        if (!f)
            continue;
        auto usual = usual_parameters(*f, types);
        if (!usual || (usual->destroying && !wanted.destroying))
            continue;
        /* [expr.delete]/10: a destroying one first, then by the alignment
           parameter, then by the size's */
        uint32_t rank = 1;
        rank += static_cast<uint32_t>(usual->destroying) * 4;
        rank += static_cast<uint32_t>(usual->aligned == wanted.aligned) * 2;
        rank += static_cast<uint32_t>(usual->sized == wanted.sized);
        if (rank > best_rank) {
            best = f;
            best_rank = rank;
        }
    }
    return best;
}

Optional<Function> virtual_destructor(Class c)
{
    if (auto declared = c.destructor()) {
        if (declared->is_virtual())
            return declared;
        return none_value;
    }
    /* (a base's is known: only one that has it is looked into) */
    for (BaseClass base : c.bases())
        if (base.base.virtual_destructor_slot())
            return virtual_destructor(base.base);
    return none_value;
}

bool dispatches_destructor(Class c)
{
    if (!virtual_destructor(c) || c.is_final())
        return false;
    auto declared = c.destructor();
    return !declared || !declared->is_final();
}

/* (a class once, however many paths lead to it) */
static LookupResult deallocation_functions(Context &context, Class c, Name name,
                                           IndexSet<DeclarationIndex> &searched)
{
    LookupResult found = context.lookup_in(c.members(), name);
    for (BaseClass base : c.bases())
        if (found.empty() && searched.insert(base.base.index()))
            found = deallocation_functions(context, base.base, name, searched);
    return found;
}

LookupResult class_deallocation_functions(Context &context, Class c, Name name)
{
    IndexSet<DeclarationIndex> searched;
    return deallocation_functions(context, c, name, searched);
}

} // namespace cplusplus::sema2

} // extern "C++"
