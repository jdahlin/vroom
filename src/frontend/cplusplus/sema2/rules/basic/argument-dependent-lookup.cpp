/*
 * argument-dependent-lookup.cpp: [basic.lookup.argdep], see
 * argument-dependent-lookup.h.  Moved from the call's analysis
 * (expression/function-call.cpp), which had it from sema/'s.
 */
#include "argument-dependent-lookup.h"
#include "name-lookup.h"

namespace cplusplus::sema2
{

/* [basic.lookup.argdep]/3: "Let X be the lookup set produced by
   unqualified lookup ([basic.lookup.unqual]) and let Y be the lookup set
   produced by argument dependent lookup (defined as follows).  If X
   contains ... a block-scope function declaration that is not a
   using-declaration ... then Y is empty.  Otherwise Y is the set of
   declarations found in the namespaces associated with the argument types
   as described below.  The set of declarations found by the lookup of the
   name is the union of X and Y."  (X holds no class member and only
   functions here: the call's analysis saw to it.) */
ArgumentDependentLookup::ArgumentDependentLookup(
    Context &context, Name name, LookupResult unqualified,
    const ScratchFrame<Expression> &arguments, bool performed)
    : context(context), name(name), unqualified(unqualified),
      namespaces(context.scratch), at(LookupResult().end())
{
    if (!performed)
        return;
    for (Declaration d : unqualified)
        if (d.scope().is_block())
            return;
    for (Expression argument : arguments)
        associate(argument.type());
}

/* [basic.lookup.argdep]/2: "If T is a class type (including unions), its
   associated entities are: the class itself; the class of which it is a
   member, if any; and its direct and indirect base classes.  Its associated
   namespaces are the innermost enclosing namespaces of its associated
   entities." (a class has no bases yet); "If T is an enumeration type, its
   associated namespace is the innermost enclosing namespace of its
   declaration"; "If T is a pointer to U or an array of U, its associated
   namespaces and entities are those associated with U."; "If T is a
   function type, its associated namespaces and entities are those
   associated with the function parameter types and those associated with
   the return type."; a fundamental type has none */
void ArgumentDependentLookup::associate(Type type)
{
    /* (an expression's type is no reference, [expr.type]/1, but a
       function type's parameter or return type may be: its entities are
       those of the type referred to) */
    if (auto reference = type.as_reference()) {
        associate(reference->referred());
        return;
    }
    if (auto pointer = type.as_pointer()) {
        associate(pointer->pointee());
        return;
    }
    if (auto array = type.as_array()) {
        associate(array->element());
        return;
    }
    if (auto function = type.as_function_type()) {
        for (Type parameter : function->parameter_types())
            associate(parameter);
        associate(function->return_type());
        return;
    }
    Optional<Declaration> declared;
    if (auto class_ = type.as_class())
        declared = *class_;
    else if (auto enumeration = type.as_enumeration())
        declared = *enumeration;
    if (!declared)
        return;
    Scope region = declared->scope();
    while (region.kind() != ScopeKind::Namespace)
        region = *region.enclosing();
    NameLookup::associated_namespace(region, namespaces);
}

/* [basic.lookup.argdep]/4: "Any using-directives in N are ignored." and
   "All names except those of (possibly overloaded) functions and
   function templates are ignored." */
Optional<Declaration> ArgumentDependentLookup::next()
{
    for (;;) {
        while (at == LookupResult().end()) {
            if (searched == namespaces.size())
                return none_value;
            at = context.lookup_in(namespaces[searched++], name).begin();
        }
        Declaration d = *at;
        ++at;
        if (!d.as_function() && !d.as_template())
            continue;
        bool seen = false;
        for (Declaration earlier : unqualified)
            seen = seen || earlier == d;
        if (!seen)
            return d;
    }
}

} // namespace cplusplus::sema2
