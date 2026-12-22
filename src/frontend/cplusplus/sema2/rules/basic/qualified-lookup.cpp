/*
 * qualified-lookup.cpp: [basic.lookup.qual] Qualified name lookup.
 *
 *     nested-name-specifier:
 *         ::
 *         type-name ::
 *         namespace-name ::
 *         decltype-specifier ::
 *         nested-name-specifier identifier ::
 *         nested-name-specifier template_opt simple-template-id ::
 *
 * Of these, the global namespace's ::, and identifiers naming a namespace,
 * a class, an enumeration or a typedef-name of one; a template-id or a
 * decltype-specifier is refused.
 */
#include "qualified-lookup.h"
#include "name-lookup.h"
#include "../class/access.h"
#include "../class/member-lookup.h"
#include "../declaration/declarations.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

Optional<Declaration> QualifiedRegion::lookup(Name name) const
{
    if (kind_ == Kind::Enumeration) {
        if (auto enumerator = owner_->as_enumeration()->enumerator(name))
            return *enumerator;
        return none_value;
    }
    return scope->find(name);
}

/* [namespace.qual]/2: "Let S'(X, m) be the set of all declarations of m in
   X and the inline namespace set of X ([namespace.def]) ... If S'(X, m) is
   not empty, S(X, m) is S'(X, m); otherwise, S(X, m) is the union of
   S(Ni, m) for all namespaces Ni nominated by using-directives in X and its
   inline namespace set" (sema2 has no using-directive yet) */
Analysed<LookupResult> QualifiedNameRules::lookup(QualifiedRegion region,
                                                  Name name, SyntaxElement at)
{
    /* [class.qual], [dcl.enum]/11: a class's members, an enumeration's
       enumerators (no inline namespaces) */
    if (region.kind() == QualifiedRegion::Kind::Class) {
        /* [basic.lookup.qual]/3: the class shall be complete: a
           specialization's definition is made ([temp.inst]/2) */
        Class named = *region.members().owner()->as_class();
        if (Checked made = TemplateRules(context).complete(named); !made)
            return made.failure();
        auto found = MemberLookupRules(context).lookup(named, name, at);
        if (!found)
            return found.failure();
        /* [impl.sema2]: a member whose declaration was refused */
        if (found->found.empty() && context.refused(region.members(), name))
            return context.refused_quietly();
        return found->found;
    }
    if (region.kind() == QualifiedRegion::Kind::Enumeration) {
        auto enumerator = region.lookup(name);
        if (!enumerator)
            return LookupResult();
        return context.lookup_in(enumerator->scope(), name);
    }
    auto found = NameLookup(context).in_scope(region.members(), name, at);
    if (found && found->empty() && context.refused(region.members(), name))
        return context.refused_quietly();
    return found;
}

/* the region a declaration found before a :: nominates */
static Optional<QualifiedRegion> region_of(Declaration found)
{
    if (auto n = found.as_namespace())
        return QualifiedRegion::of_namespace(*n);
    if (auto c = found.as_class())
        return QualifiedRegion::of_class(*c);
    if (auto e = found.as_enumeration())
        return QualifiedRegion::of_enumeration(*e);
    /* (a typedef-name of a class or enumeration: the same region) */
    if (auto aliased = found.as_type_alias()) {
        if (auto c = aliased->as_class())
            return QualifiedRegion::of_class(*c);
        if (auto e = aliased->as_enumeration())
            return QualifiedRegion::of_enumeration(*e);
    }
    return none_value;
}

/* [basic.lookup.qual]/1: the unqualified lookup of a nested-name-specifier's
   first name, which finds what may precede `::` and goes on past a
   variable or function of the name (a local `int E` hides no enumeration
   `E` there) */
static Analysed<Optional<Declaration>>
qualifier_lookup(Context &context, Name name, SyntaxElement at)
{
    Optional<Declaration> first;
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing()) {
        Optional<Declaration> found = region->find(name);
        /* [class.member.lookup]: a class's bases' members too */
        if (!found && region->owner() && region->owner()->as_class()) {
            auto in = NameLookup(context).in_scope(*region, name,
                                                   context.location(at));
            if (!in)
                return in.failure();
            found = in->first();
        }
        /* [namespace.def]/7: a namespace's inline namespace set's members
           are found as its own */
        if (!found && region->has_inline_namespaces() &&
            !(region->owner() && region->owner()->as_class())) {
            auto in = NameLookup(context).in_scope(*region, name,
                                                   context.location(at));
            if (!in)
                return in.failure();
            found = in->first();
        }
        if (!found)
            continue;
        if (!first)
            first = found;
        if (found->as_namespace() || found->as_class() ||
            found->as_enumeration() || found->as_type_alias() ||
            found->as_template() || found->as_template_parameter())
            return found;
    }
    return first;
}

Analysed<QualifiedRegion> nested_name_specifier(Context &context,
                                                NestedNameSpecifier written)
{
    auto named = qualifier(context, written);
    if (!named)
        return named.failure();
    if (named->dependent)
        return context.not_yet(written, "temp.dep.type",
                               "a nested-name-specifier naming a template");
    return *named->region;
}

/* how many of `of`'s arguments the simple-template-id `written` has, the
   rest its default ones (a pack's: all) */
static uint8_t written_arguments(Context &context, Template of,
                                 SyntaxElement written)
{
    for (TemplateParameter parameter : of.parameters())
        if (parameter.pack)
            return WrittenQualifier().arguments;
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(SimpleTemplateId(written).template_id().arguments(),
                            &items);
    return static_cast<uint8_t>(items.size());
}

Analysed<Qualifier> qualifier(Context &context, NestedNameSpecifier written)
{
    ScratchFrame<SyntaxElement> names(context.scratch);
    syntax::NestedNameParts parts =
        syntax::nested_name_components(written, &names);
    if (!parts.plain)
        return context.not_yet(written, "basic.lookup.qual",
                               "a nested-name-specifier of a template-id or "
                               "a decltype-specifier");
    Optional<QualifiedRegion> region;
    Optional<Type> dependent;
    WrittenQualifier before{.levels = 0, .global = parts.global};
    if (parts.global)
        region = QualifiedRegion::global(context.global_scope());
    for (SyntaxElement component : names) {
        /* [temp.names]/1: a simple-template-id names a class, looked up
           by its template-name */
        SyntaxElement id = component;
        bool template_id = !component.is_token();
        if (template_id)
            id = SimpleTemplateId(component).template_id().name();
        Name name = context.name(id);
        /* [temp.res]/5: a member of a dependent type is a dependent type
           itself (a type or a class: what precedes a ::) */
        if (dependent) {
            if (template_id)
                return context.not_yet(id, "temp.names",
                                       "a template-id after a dependent "
                                       "nested-name-specifier");
            dependent = context.dependent_name_type(*dependent, name);
            continue;
        }
        Optional<Declaration> found;
        /* [basic.lookup.qual]/1: the first name is looked up as an
           unqualified one, "only namespaces, types, and templates whose
           specializations are types" considered */
        if (!region) {
            auto first = qualifier_lookup(context, name, id);
            if (!first)
                return first.failure();
            found = *first;
        } else if (region->kind() == QualifiedRegion::Kind::Enumeration)
            return context.ill_formed(id, "basic.lookup.qual",
                                      "'{}' is not a class, namespace, or "
                                      "enumeration",
                                      name);
        else {
            auto in = QualifiedNameRules(context).lookup(*region, name, id);
            if (!in)
                return in.failure();
            if (Checked checked =
                    AccessRules(context).accessible_found(id, *in);
                !checked)
                return checked.failure();
            found = in->first();
        }
        if (!found && region)
            return not_found_in(context, id, *region, "member");
        if (!found)
            return context.ill_formed(id, "basic.lookup.qual",
                                      "use of undeclared identifier '{}'",
                                      name);
        if (template_id) {
            Optional<Template> of = injected_template(*found);
            if (!of)
                return context.ill_formed(id, "temp.names",
                                          "'{}' is not a template", name);
            auto named = DeclarationRules(context).template_id_type(
                SimpleTemplateId(component), *of);
            if (!named)
                return named.failure();
            /* [temp.dep.type]/9.6: a template-id with a dependent
               argument names a dependent type */
            if (named->is_dependent()) {
                if (context.nesting.member_heads)
                    if (auto c = TemplateRules(context).defined_class(*named)) {
                        region = QualifiedRegion::of_class(*c);
                        context.nesting.member_defined = *c;
                        before.levels++;
                        continue;
                    }
                dependent = *named;
                before.arguments = written_arguments(context, *of, component);
                continue;
            }
            if (!named->as_class())
                return context.not_yet(id, "temp.names",
                                       "a template-id of a non-class");
            /* [temp.inst]/2: its members are looked up */
            if (Checked made = TemplateRules(context).complete(*named); !made)
                return made.failure();
            region = QualifiedRegion::of_class(*named->as_class());
            before.levels++;
            continue;
        }
        /* [temp.dep.type]/1: a class template's own name inside it */
        /* [temp.dep.type]/7.1: a type template parameter, or a
           typedef-name of a dependent type */
        if (found->as_template_parameter() == TemplateParameterKind::Type) {
            dependent = context.template_parameter_type(
                *found->template_parameter_position());
            continue;
        }
        if (auto aliased = found->as_type_alias();
            aliased && aliased->is_dependent()) {
            dependent = *aliased;
            before.levels = WrittenQualifier::Unnamed;
            continue;
        }
        if ((found->scope().is_template_parameters() && !found->as_class()) ||
            found->as_template())
            return context.not_yet(id, "temp.dep.type",
                                   "a nested-name-specifier naming a "
                                   "template");
        auto next = region_of(*found);
        /* clang: "'x' is not a class, namespace, or enumeration", a
           typedef-name's type after it, and where a variable or function
           was declared */
        if (!next && found->as_type_alias())
            return context.ill_formed(id, "basic.lookup.qual",
                                      "'{}' (aka '{}') is not a class, "
                                      "namespace, or enumeration",
                                      name, *found->as_type_alias());
        if (!next) {
            Failed failed = context.ill_formed(id, "basic.lookup.qual",
                                               "'{}' is not a class, "
                                               "namespace, or enumeration",
                                               name);
            context.note(found->where(), "'{}' declared here", name);
            return failed;
        }
        /* [temp.inst]/2: a class template specialization named by a
           typedef-name, its members looked up */
        if (next->kind() == QualifiedRegion::Kind::Class)
            if (Checked made =
                    TemplateRules(context).complete(*next->owner()->as_class());
                !made)
                return made.failure();
        region = *next;
        before.levels++;
        /* [temp.inst]/2: a class template's specialization, or a member
           class of one, whose members are looked up */
        if (Optional<Declaration> owner = region->owner())
            if (auto c = owner->as_class())
                if (Checked made = TemplateRules(context).complete(*c); !made)
                    return made.failure();
    }
    /* (a nested-name-specifier is :: or names one at least) */
    return Qualifier{
        .region = region, .dependent = dependent, .written = before};
}

Failed not_found_in(Context &context, SyntaxElement id, QualifiedRegion region,
                    const char *what)
{
    Name name = context.name(id);
    Optional<Declaration> owner = region.owner();
    if (!owner)
        return context.ill_formed(id, "basic.lookup.qual",
                                  "no {} named '{}' in the global namespace",
                                  what, name);
    if (region.kind() == QualifiedRegion::Kind::Namespace)
        return context.ill_formed(id, "basic.lookup.qual",
                                  "no {} named '{}' in namespace '{}'", what,
                                  name, *owner);
    /* (by its declaration: an enumeration is named in its own
       enumerator-list, before it has a type) */
    return context.ill_formed(id, "basic.lookup.qual",
                              "no {} named '{}' in '{}'", what, name, *owner);
}

} // namespace cplusplus::sema2
