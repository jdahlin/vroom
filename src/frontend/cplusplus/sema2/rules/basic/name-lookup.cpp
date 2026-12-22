/*
 * name-lookup.cpp: [basic.lookup.unqual], [namespace.def]/7 and
 * [namespace.udir], see name-lookup.h.
 */
#include "name-lookup.h"
#include "../../model/namespace.h"
#include "../class/member-lookup.h"

namespace cplusplus::sema2
{

/* the innermost namespace scope `region` is in, itself if it is one */
static Scope namespace_around(Scope region)
{
    while (region.kind() != ScopeKind::Namespace)
        region = *region.enclosing();
    return region;
}

/* [namespace.udir]/2: "the nearest enclosing namespace which contains
   both the using-directive and the nominated namespace" */
static Scope common_namespace(Scope directive, Scope nominated)
{
    for (Optional<Scope> a = namespace_around(directive); a; a = a->enclosing())
        for (Optional<Scope> b = nominated; b; b = b->enclosing())
            if (*a == *b)
                return *a;
    VBUG("two namespaces in no namespace");
}

bool NameLookup::considers(Declaration target) const
{
    if (which == LookupFor::Any)
        return true;
    if (which == LookupFor::Namespace)
        return static_cast<bool>(target.as_namespace());
    if (target.as_class() || target.as_enumeration() || target.as_type_alias())
        return true;
    if (auto parameter = target.as_template_parameter())
        return *parameter != TemplateParameterKind::NonType;
    if (auto t = target.as_template())
        return t->templated() == DeclarationKind::Class ||
               t->templated() == DeclarationKind::TypeAlias;
    return which == LookupFor::Qualifier && target.as_namespace();
}

Optional<Declaration> NameLookup::considered(Scope region, Name name) const
{
    LookupResult here = context.lookup_in(region, name);
    for (auto entry = here.begin(); entry != here.end(); ++entry)
        if (considers(*entry))
            return entry.entry().introduction();
    /* [basic.scope.hiding]/2: a class or enumeration another name of the
       scope hides */
    if (which == LookupFor::Type || which == LookupFor::Qualifier)
        return region.class_or_enumeration(name);
    return none_value;
}

void NameLookup::nominations(Scope directive, Scope region,
                             ScratchFrame<Nominated> &nominated)
{
    for (auto cursor = region.first_directive(); cursor;) {
        Scope named = context.next_directive(cursor).members();
        bool known = named == directive;
        for (Nominated n : nominated)
            known = known || n.region == named;
        if (known)
            continue;
        nominated.append({.region = named,
                          .appears_in = common_namespace(directive, named)});
        /* /4: "The using-directive is transitive: if a scope contains a
           using-directive that nominates a second namespace that itself
           contains using-directives, the effect is as if the
           using-directives from the second namespace also appeared in the
           first." */
        nominations(directive, named, nominated);
    }
    /* [namespace.def]/7: its inline namespaces' directives as its own */
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        nominations(directive, inner->members(), nominated);
}

/* [basic.lookup.unqual]/1: the scopes from the current one outward, the
   first that has a declaration of the name ([basic.lookup]/1: lookup stops
   there), each with its inline namespace set; /2: "The declarations from
   the namespace nominated by a using-directive become visible in a
   namespace enclosing the using-directive" */
Analysed<LookupResult> NameLookup::unqualified(Name name, Location at)
{
    /* [basic.scope.param]/1: it hides what the scopes around declare (but
       from a lookup that considers only types and namespaces) */
    bool parameter = false;
    bool outside = false;
    uint32_t position = 0;
    if (which == LookupFor::Any)
        for (Name declared : context.parameter_names) {
            if (position++ < context.outside_parameter_names)
                outside = outside || declared == name;
            else
                parameter = parameter || declared == name;
        }
    if (parameter)
        return context.not_yet(at, "basic.scope.param",
                               "a function parameter named in a trailing "
                               "requires-clause");
    ScratchFrame<Nominated> nominated(context.scratch);
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing()) {
        /* /10: "a name used in the function declarator and not part
           of a template-argument in the declarator-id is first looked up in the
           scope of the member function's class" (clang: of a namespace's
           function, in the namespace) */
        if (context.friend_declarator &&
            context.friend_declarator->granting == *region) {
            auto first = in_scope(context.friend_declarator->region, name, at);
            if (!first || !first->empty())
                return first;
        }
        if (region->first_directive() || region->has_inline_namespaces())
            nominations(namespace_around(*region), *region, nominated);
        if (region->kind() != ScopeKind::Namespace || nominated.empty()) {
            auto found = in_scope(*region, name, at);
            if (!found)
                return found.failure();
            if (!found->empty())
                return found;
            if (outermost && *outermost == *region)
                return found;
            /* (the parameter is around the lambda-expression) */
            auto owner = region->owner();
            if (outside && owner && owner->as_class() &&
                owner->as_class()->is_closure())
                return context.not_yet(at, "basic.scope.param",
                                       "a parameter's name before the body");
            continue;
        }
        ScratchFrame<Declaration> found(context.scratch);
        collect(*region, name, found);
        for (Nominated n : nominated)
            if (n.appears_in == *region)
                collect(n.region, name, found);
        if (!found.empty() || (outermost && *outermost == *region))
            return together(found, name, at);
    }
    /* [impl.sema2]: a name whose declaration was refused */
    bool held = false;
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing())
        held = held || refused(*region, name);
    for (Nominated n : nominated)
        held = held || refused(n.region, name);
    if (held)
        return context.refused_quietly();
    return LookupResult();
}

bool NameLookup::refused(Scope region, Name name) const
{
    if (context.refused(region, name))
        return true;
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        if (refused(inner->members(), name))
            return true;
    return false;
}

/* [namespace.def]/7: "Members of an inline namespace can be used in most
   respects as though they were members of the enclosing namespace."; "The
   inline namespace set of N is the transitive closure of all inline
   namespaces in N."  (a scope without an inline namespace, nearly every
   one, is searched alone) */
Analysed<LookupResult> NameLookup::in_scope(Scope region, Name name,
                                            Location at)
{
    /* [class.member.lookup]: a class's scope, its bases' too */
    if (auto owner = region.owner())
        if (auto class_ = owner->as_class()) {
            auto members = MemberLookupRules(context).lookup(*class_, name, at);
            if (!members)
                return members.failure();
            if (which == LookupFor::Any || members->found.empty() ||
                members->found.is_injected())
                return members->found;
            region = *members->found.scope();
        }
    if (which == LookupFor::Any && !region.has_inline_namespaces())
        return context.lookup_in(region, name);
    ScratchFrame<Declaration> found(context.scratch);
    collect(region, name, found);
    return together(found, name, at);
}

/* a namespace a qualified lookup searches, and whether it declares the
   name, past which its using-directives are not followed */
struct Searched {
    Scope region;
    bool declares;
};

/* (each once) */
static void search(Scope next, ScratchFrame<Searched> &searched)
{
    for (Searched s : searched)
        if (s.region == next)
            return;
    searched.append({.region = next, .declares = false});
}

/* [namespace.qual]/2: "Let S'(X, m) be the set of all declarations of m in
   X and the inline namespace set of X ([namespace.def]) ... If S'(X, m) is
   not empty, S(X, m) is S'(X, m); otherwise, S(X, m) is the union of
   S(Ni, m) for all namespaces Ni nominated by using-directives in X and its
   inline namespace set." */
Analysed<LookupResult> NameLookup::in_namespace(Scope region, Name name,
                                                Location at)
{
    auto own = in_scope(region, name, at);
    if (!own || !own->empty())
        return own;
    ScratchFrame<Searched> searched(context.scratch);
    searched.append({.region = region, .declares = false});
    for (uint32_t i = 0; i < searched.size(); i++) {
        Scope in = searched[i].region;
        if (considered(in, name)) {
            searched.set(i, {.region = in, .declares = true});
            continue;
        }
        for (auto inner = in.first_inline_namespace(); inner;
             inner = inner->next_inline())
            search(inner->members(), searched);
        for (auto cursor = in.first_directive(); cursor;)
            search(context.next_directive(cursor).members(), searched);
    }
    ScratchFrame<Declaration> found(context.scratch);
    bool held = false;
    for (Searched s : searched) {
        held = held || context.refused(s.region, name);
        if (s.declares)
            collect(s.region, name, found);
    }
    if (found.empty() && held)
        return context.refused_quietly();
    return together(found, name, at);
}

/* the type a class's, enumeration's or typedef-name's declaration names */
static Optional<Type> named_type(Declaration d)
{
    if (auto aliased = d.as_type_alias())
        return aliased;
    if (d.as_class())
        return Type::of_class(d);
    if (auto e = d.as_enumeration();
        e && e->underlying_type() != FundamentalType::None)
        return Type::of_enumeration(*e);
    return none_value;
}

/* [dcl.link]/6: "Two declarations for a function with C language linkage
   with the same function name ... that appear in different namespace scopes
   refer to the same function"; two typedef-names of one type name it */
bool NameLookup::same_entity(Declaration a, Declaration b)
{
    if (a == b)
        return true;
    if (a.has_c_language_linkage() && b.has_c_language_linkage()) {
        auto f = a.as_function();
        auto g = b.as_function();
        if (f && g)
            return f->parameters() == g->parameters();
        return a.as_variable() && b.as_variable();
    }
    auto one = named_type(a);
    auto other = named_type(b);
    return one && other && *one == *other;
}

void NameLookup::add(Declaration introduction, ScratchFrame<Declaration> &found)
{
    Declaration target = LookupEntry(introduction).target();
    for (Declaration earlier : found)
        if (same_entity(LookupEntry(earlier).target(), target))
            return;
    found.append(introduction);
}

void NameLookup::collect(Scope region, Name name,
                         ScratchFrame<Declaration> &found)
{
    if (which == LookupFor::Any) {
        LookupResult here = context.lookup_in(region, name);
        for (auto entry = here.begin(); entry != here.end(); ++entry)
            add(entry.entry().introduction(), found);
    } else if (auto one = considered(region, name)) {
        add(*one, found);
    }
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        collect(inner->members(), name, found);
}

static bool function_or_template(Declaration target)
{
    if (auto t = target.as_template())
        return t->templated() == DeclarationKind::Function;
    return static_cast<bool>(target.as_function());
}

/* "A class name or enumeration name can be hidden by the name of a
   variable, data member, function, or enumerator declared in the same
   scope." */
bool NameLookup::hides(Declaration d, Declaration type)
{
    return (type.as_class() || type.as_enumeration()) && hides(d);
}

bool NameLookup::hides(Declaration d)
{
    return function_or_template(d) || d.as_variable() || d.as_data_member() ||
           d.as_enumerator();
}

/* [namespace.udir]/6: "If name lookup finds a declaration for a name in two
   different namespaces, and the declarations do not declare the same entity
   and do not declare functions, the use of the name is ill-formed." (clang's
   words) */
Analysed<LookupResult>
NameLookup::together(const ScratchFrame<Declaration> &found, Name name,
                     Location at)
{
    if (found.empty())
        return LookupResult();
    bool functions = true;
    for (Declaration d : found)
        functions = functions && function_or_template(LookupEntry(d).target());
    if (functions || found.size() == 1)
        return context.found_together(found.span());
    Failed failed = context.ill_formed(at, "namespace.udir",
                                       "reference to '{}' is ambiguous", name);
    for (Declaration d : found) {
        Declaration target = LookupEntry(d).target();
        context.note(target.where(), "candidate found by name lookup is '{}'",
                     target);
    }
    return failed;
}

/* [basic.lookup.argdep]/2: "If an associated namespace is an inline
   namespace ([namespace.def]), its enclosing namespace is also included in
   the set.  If an associated namespace directly contains inline
   namespaces, those inline namespaces are also included in the set." */
void NameLookup::associated_namespace(Scope region, ScratchFrame<Scope> &set)
{
    for (Scope known : set)
        if (known == region)
            return;
    set.append(region);
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        associated_namespace(inner->members(), set);
    if (auto owner = region.owner())
        if (auto namespace_ = owner->as_namespace();
            namespace_ && namespace_->is_inline())
            associated_namespace(*region.enclosing(), set);
}

} // namespace cplusplus::sema2
