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
   functions here: the call's analysis saw to it; an operator's lookup
   passes members by, [over.match.oper]/3.2.) */
ArgumentDependentLookup::ArgumentDependentLookup(
    Context &context, Name name, LookupResult unqualified,
    const ScratchFrame<Expression> &arguments, bool performed)
    : context(context), name(name), unqualified(unqualified),
      namespaces(context.scratch), known_types(context.associated_types.size()),
      at(LookupResult().end())
{
    if (!performed)
        return;
    for (auto entry = unqualified.begin(); entry != unqualified.end();
         ++entry) {
        if (entry.entry().is_block_declaration())
            return;
        note_redeclared(entry.entry());
    }
    /* /2: "if the argument is the name or address of a set of overloaded
       functions and/or function templates, its associated entities and
       namespaces are the union of those associated with each of the
       members of the set" */
    for (Expression argument : arguments) {
        if (argument.kind() != ExpressionKind::OverloadSet) {
            associate(argument.type());
            continue;
        }
        for (uint32_t i = 0; i < argument.overload_count(); i++) {
            Declaration member = argument.overload(i);
            auto function = member.as_function();
            if (auto t = member.as_template())
                if (auto pattern = t->pattern())
                    function = pattern->as_function();
            if (!function)
                continue;
            /* (not its exception specification, which is not needed) */
            for (Parameter parameter : function->parameters())
                associate(parameter.type);
            associate(function->return_type());
        }
    }
}

/* [basic.lookup.argdep]/2: "If T is a class type (including unions), its
   associated entities are: the class itself; the class of which it is a
   member, if any; and its direct and indirect base classes.  Its associated
   namespaces are the innermost enclosing namespaces of its associated
   entities."; "If T is an enumeration type, its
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
        if (known(type))
            return;
        for (Type parameter : function->parameter_types())
            associate(parameter);
        associate(function->return_type());
        return;
    }
    if (auto class_ = type.as_class()) {
        associate_class(*class_);
        auto specialization = class_->specialization();
        if (!specialization)
            return;
        if (!known(type.unqualified()))
            associate_arguments(*specialization);
    }
    if (auto enumeration = type.as_enumeration())
        associate_namespace_of(*enumeration);
}

bool ArgumentDependentLookup::known(Type type)
{
    OwnedArray<Type> &types = context.associated_types;
    for (uint32_t i = known_types; i < types.size(); i++)
        if (types[i] == type)
            return true;
    types.append(type);
    return false;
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
void ArgumentDependentLookup::associate_class(Class c, bool base)
{
    /* [temp.inst]/2: its bases and friends are associated (a failure is
       reported there; the lookup goes on without them) */
    (void)TemplateRules(context).complete(c);
    /* (known, with its bases, unless as the class of a member alone) */
    if (associate_members(c)) {
        bool bases = true;
        for (BaseClass of : c.bases())
            bases = bases && associated(of.base.members());
        if (bases && base)
            return;
        if (bases) {
            associate_namespace_of(c);
            return;
        }
    }
    for (BaseClass of : c.bases())
        associate_class(of.base, true);
    associate_namespace_of(c, base);
}

bool ArgumentDependentLookup::associate_members(Class c)
{
    Scope members = c.members();
    if (associated(members))
        return true;
    namespaces.append(members);
    return false;
}

/* the innermost enclosing namespace of an associated entity; the class of
   which it is a member, if any, is associated too (its friends are
   visible, its bases are not associated) */
void ArgumentDependentLookup::associate_namespace_of(Declaration entity,
                                                     bool base)
{
    Scope region = entity.scope();
    if (auto owner = region.owner(); owner && !base)
        if (auto member_of = owner->as_class())
            (void)associate_members(*member_of);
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
   template arguments are members"; of T itself, not of a base class or of
   the class it is a member of (CWG384) */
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

void ArgumentDependentLookup::note_redeclared(LookupEntry entry)
{
    redeclared = redeclared || entry.is_using() ||
                 entry.target().has_c_language_linkage();
}

bool ArgumentDependentLookup::found_before(Declaration d) const
{
    if (in_order && unqualified.declares(d))
        return true;
    for (uint32_t i = 0; i + 1 < searched; i++)
        if (namespaces[i] == d.scope())
            return true;
    if (in_order && !redeclared && !unqualified.of_several_scopes())
        return false;
    for (Declaration earlier : unqualified)
        if (NameLookup::same_entity(earlier, d))
            return true;
    for (uint32_t i = 0; i + 1 < searched; i++)
        if (namespaces[i].kind() == ScopeKind::Namespace)
            for (Declaration earlier : context.lookup_in(namespaces[i], name))
                if (earlier == d)
                    return true;
    return false;
}

bool ArgumentDependentLookup::befriended_before(Declaration d) const
{
    for (uint32_t i = 0; i < searched; i++) {
        if (namespaces[i].kind() != ScopeKind::Class)
            continue;
        Optional<FriendIndex> cursor =
            namespaces[i].owner()->as_class()->first_friend();
        while (auto earlier = context.next_hidden_friend(name, cursor)) {
            /* (the one `d` is, in the class searched now) */
            if (i + 1 == searched && cursor == friend_at)
                break;
            if (NameLookup::same_entity(Declaration(*earlier), d))
                return true;
        }
    }
    return false;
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
            if (auto hidden = context.next_hidden_friend(name, friend_at)) {
                if (befriended_before(Declaration(*hidden)))
                    continue;
                return Declaration(*hidden);
            }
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
            latest = none_value;
        }
        if (befriending)
            continue;
        Declaration d = *at;
        note_redeclared(at.entry());
        DeclarationIndex introduced = at.entry().introduction().index();
        in_order = !latest || (*latest).precedes(introduced);
        if (in_order)
            latest = introduced;
        ++at;
        if ((d.as_function() || d.as_template()) && !found_before(d))
            return d;
    }
}

} // namespace cplusplus::sema2
