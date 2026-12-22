/*
 * argument-dependent-lookup.cpp: [basic.lookup.argdep], see
 * argument-dependent-lookup.h.  Moved from the call's analysis
 * (expression/function-call.cpp), which had it from sema/'s.
 */
#include "argument-dependent-lookup.h"
#include "../template/templates.h"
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
   entities."; an enumeration's likewise, and the class whose member it
   is, without its bases; "If T is a pointer to U or an array of U, its associated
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
    if (auto class_ = type.as_class()) {
        associate_class(*class_);
        return;
    }
    auto enumeration = type.as_enumeration();
    if (!enumeration)
        return;
    Scope region = Declaration(*enumeration).scope();
    if (region.kind() == ScopeKind::Class)
        if (!associated(region))
            namespaces.append(region);
    while (region.kind() != ScopeKind::Namespace)
        region = *region.enclosing();
    NameLookup::associated_namespace(region, namespaces);
}

bool ArgumentDependentLookup::associated(Scope region) const
{
    bool found = false;
    for (Scope known : namespaces)
        found = found || known == region;
    return found;
}

/* [basic.lookup.argdep]/4: "Any using-directives in N are ignored." and
   "All names except those of (possibly overloaded) functions and
   function templates are ignored." */
void ArgumentDependentLookup::associate_class(Class c)
{
    /* [temp.inst]/2: its bases and friends are associated (a failure is
       reported there; the lookup goes on without them) */
    (void)TemplateRules(context).complete(c);
    Scope members = c.members();
    if (!associated(members))
        namespaces.append(members);
    /* (known: with its bases, unless as an enumeration's class alone) */
    else if (c.bases().empty() ||
             associated((*c.bases().begin()).base.members()))
        return;
    for (BaseClass base : c.bases())
        associate_class(base.base);
    if (auto specialization = c.specialization())
        associate_arguments(*specialization);
    Scope region = c.scope();
    while (region.kind() != ScopeKind::Namespace)
        region = *region.enclosing();
    NameLookup::associated_namespace(region, namespaces);
}

/* [basic.lookup.argdep]/2: a class template specialization's associated
   namespaces and entities also include "the namespaces and entities
   associated with the types of the template arguments provided for
   template type parameters (excluding template template parameters)",
   "the namespaces of which any template template arguments are members;
   and the classes of which any member templates used as template
   template arguments are members" */
void ArgumentDependentLookup::associate_arguments(Specialization list)
{
    for (uint32_t i = 0; i < list.argument_count(); i++) {
        TemplateArgument argument = list.argument(i);
        if (argument.kind == TemplateArgumentKind::Type) {
            associate(context.bound_type(argument.type));
        } else if (argument.kind == TemplateArgumentKind::Pack) {
            associate_arguments(context.elements(argument));
        } else if (argument.kind == TemplateArgumentKind::Template) {
            Scope region = context.named_template(argument).scope();
            if (region.kind() == ScopeKind::Class) {
                if (auto of = region.owner()->as_class())
                    associate_class(*of);
                continue;
            }
            while (region.kind() != ScopeKind::Namespace)
                region = *region.enclosing();
            NameLookup::associated_namespace(region, namespaces);
        }
    }
}

Optional<Declaration> ArgumentDependentLookup::next()
{
    for (;;) {
        /* [basic.lookup.argdep]/4.3: "Any namespace-scope friend functions
           or friend function templates ([class.friend]) declared in classes with reachable
           definitions in the set of associated entities are visible within
           their respective namespaces even if they are not visible during
           an ordinary lookup" */
        if (befriending) {
            if (auto hidden = context.next_hidden_friend(name, friend_at))
                return Declaration(*hidden);
            befriending = none_value;
        }
        while (at == LookupResult().end()) {
            if (searched == namespaces.size())
                return none_value;
            Scope region = namespaces[searched++];
            if (region.kind() == ScopeKind::Class) {
                befriending = region.owner()->as_class();
                friend_at = befriending->first_friend();
                break;
            }
            at = context.lookup_in(region, name).begin();
        }
        if (befriending)
            continue;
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
