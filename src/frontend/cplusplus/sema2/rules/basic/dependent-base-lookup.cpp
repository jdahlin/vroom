#include "dependent-base-lookup.h"

#include "../../context/specializations.h"
#include "../class/member-lookup.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

/* a partial specialization may derive from its primary template, which may
   derive from it */
static constexpr uint32_t depth_limit = 64;

static bool same_arguments(const Context &context, Type a, Type b)
{
    auto x = context.specialization(*a.as_dependent_specialization());
    auto y = context.specialization(*b.as_dependent_specialization());
    if (x.argument_count() != y.argument_count())
        return false;
    for (uint32_t i = 0; i < x.argument_count(); i++)
        if (!(x.argument(i) == y.argument(i)))
            return false;
    return true;
}

/* the class the dependent type `base` is written as a specialization of: the
   primary template's, or a base of the primary template itself, the partial
   specialization's of the same arguments */
Optional<Class> DependentBaseLookup::pattern_of(Type base, Class derived)
{
    auto written = base.unqualified().as_dependent_specialization();
    if (!written)
        return none_value;
    Template of = context.specialization(*written).of();
    auto pattern = of.pattern();
    if (!pattern || !pattern->as_class())
        return none_value;
    if (!(*pattern == Declaration(derived)))
        return pattern->as_class();
    ScratchFrame<Template> partials(context.scratch);
    TemplateRules(context).partial_specializations(of, partials);
    for (Template partial : partials)
        if (same_arguments(context, *partial.partial_of(), base.unqualified()))
            return partial.pattern()->as_class();
    return none_value;
}

DependentBaseLookup::Found
DependentBaseLookup::type_in_bases(Class derived, Name name, uint32_t depth)
{
    if (depth == depth_limit)
        return Found::Nothing;
    ScratchFrame<Class> bases(context.scratch);
    for (BaseClass base : derived.bases())
        bases.append(base.base);
    for (uint32_t i = 0; i < derived.dependent_base_count(); i++)
        if (auto pattern = pattern_of(derived.dependent_base(i).type, derived))
            bases.append(*pattern);
    Found found = Found::Nothing;
    for (uint32_t i = 0; i < bases.size(); i++) {
        Class base = bases[i];
        if (!base.is_defined())
            continue;
        Found here = Found::Nothing;
        for (Declaration d : context.lookup_in(base.members(), name)) {
            if (!d.as_class() && !d.as_enumeration() && !d.as_type_alias())
                return Found::Other;
            here = Found::Type;
        }
        if (here == Found::Nothing)
            here = type_in_bases(base, name, depth + 1);
        if (here == Found::Other)
            return here;
        if (here == Found::Type)
            found = here;
    }
    return found;
}

/* the innermost class template around this place with such a base */
Optional<Class> DependentBaseLookup::deriving_from_type(Name name)
{
    if (!context.microsoft_compatible())
        return none_value;
    for (Optional<Scope> at = context.scope(); at; at = at->enclosing()) {
        auto owner = at->owner();
        if (!owner)
            continue;
        auto c = owner->as_class();
        if (!c || !c->is_pattern())
            continue;
        auto of = Specializations(context).template_of(*c);
        if (!of || of->partial_of())
            continue;
        Found found = type_in_bases(*c, name, 0);
        if (found == Found::Other)
            return none_value;
        if (found == Found::Type)
            return c;
    }
    return none_value;
}

bool DependentBaseLookup::names_known_type(Name name)
{
    return deriving_from_type(name).has_value();
}

Optional<Type> DependentBaseLookup::known_type(SyntaxElement id)
{
    Name name = context.name(id);
    auto derived = deriving_from_type(name);
    if (!derived)
        return none_value;
    context.extension_warning(context.location(id), "microsoft-template",
                              "use of member '{}' found via unqualified lookup "
                              "into dependent bases of class templates is a "
                              "Microsoft extension",
                              name);
    return context.dependent_name_type(Type::of_class(*derived), name);
}

void DependentBaseLookup::warn_undeclared(SyntaxElement id, Class derived)
{
    Location at = context.location(id);
    if (context.assumed_of_base == Optional<Location>(at))
        return;
    context.assumed_of_base = at;
    context.extension_warning(
        at, "microsoft-template",
        "use of undeclared identifier '{}'; unqualified lookup into "
        "dependent bases of class template '{}' is a Microsoft "
        "extension",
        context.name(id), Declaration(derived).name());
}

Optional<Type> DependentBaseLookup::assumed_member(SyntaxElement id)
{
    if (!context.microsoft_compatible() || !context.enclosing_function())
        return none_value;
    /* (the class of the member function this place is in) */
    for (Optional<Scope> at = context.scope(); at; at = at->enclosing()) {
        auto owner = at->owner();
        if (!owner)
            continue;
        auto c = owner->as_class();
        if (!c || c->is_closure())
            continue;
        if (!c->is_pattern() || !c->dependent_base_count())
            return none_value;
        warn_undeclared(id, *c);
        return context.dependent_name_type(Type::of_class(*c),
                                           context.name(id));
    }
    return none_value;
}

bool DependentBaseLookup::calls_wait() const
{
    if (!context.microsoft_compatible() || context.is_trapping() ||
        !context.scope().is_templated())
        return false;
    if (context.enclosing_function())
        return true;
    for (Optional<Scope> at = context.scope(); at; at = at->enclosing())
        if (at->kind() == ScopeKind::Class)
            return true;
    return false;
}

Analysed<LookupResult> DependentBaseLookup::called_member(Class c, Name name,
                                                          Location at)
{
    auto members = MemberLookupRules(context).lookup(c, name, at);
    if (!members)
        return members.failure();
    LookupResult found = members->found;
    if (found.empty())
        return found;
    if (context.microsoft_compatible()) {
        context.extension_warning(at, "microsoft-template",
                                  "use of member '{}' found via unqualified "
                                  "lookup into dependent bases of class "
                                  "templates is a Microsoft extension",
                                  name);
        for (Declaration d : found)
            context.note(d.where(), "must qualify identifier to find this "
                                    "declaration in dependent base class");
        return found;
    }
    Failed failed = context.ill_formed(
        at, "temp.dep",
        "explicit qualification required to use member '{}' from "
        "dependent base class",
        name);
    for (Declaration d : found)
        context.note(d.where(), "member is declared here");
    return failed;
}

} // namespace cplusplus::sema2
