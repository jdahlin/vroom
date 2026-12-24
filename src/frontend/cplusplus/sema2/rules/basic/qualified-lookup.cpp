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
 * A component after a dependent type extends it (a DependentName, a
 * template-id's with its arguments); the lookup of its members waits for
 * the instantiation ([temp.res]/5).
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

/* [namespace.qual]/2, by NameLookup */
Analysed<LookupResult> QualifiedNameRules::lookup(QualifiedRegion region,
                                                  Name name, Location at,
                                                  LookupFor which)
{
    NameLookup names(context, which);
    /* [class.qual], [dcl.enum]/11: a class's members, an enumeration's
       enumerators (no inline namespaces) */
    if (region.kind() == QualifiedRegion::Kind::Class) {
        /* [basic.lookup.qual]/3: the class shall be complete: a
           specialization's definition is made ([temp.inst]/2) */
        Class named = *region.members().owner()->as_class();
        if (Checked made = TemplateRules(context).complete(named); !made)
            return made.failure();
        auto found = names.in_scope(region.members(), name, at);
        /* [impl.sema2]: a member whose declaration was refused */
        if (found && found->empty())
            if (auto origin = context.refused(region.members(), name))
                return context.refused_quietly(*origin);
        return found;
    }
    if (region.kind() == QualifiedRegion::Kind::Enumeration) {
        /* [temp.inst]/3: a member enumeration's definition is made where
           its enumerators are looked up */
        Enumeration named = *region.members().owner()->as_enumeration();
        if (Checked made = TemplateRules(context).define(named); !made)
            return made.failure();
        auto enumerator = region.lookup(name);
        if (!enumerator)
            return LookupResult();
        return context.lookup_in(enumerator->scope(), name);
    }
    return NameLookup::resolved(
        context,
        names.in_namespace(region.members(), name, context.location(at)), name,
        context.location(at));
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

/* [basic.lookup.qual]/1: what a decltype-specifier before a :: nominates,
   of the type it names */
static Analysed<QualifiedRegion> region_of_type(Context &context,
                                                SyntaxElement at, Type named)
{
    if (auto c = named.as_class()) {
        if (Checked made = TemplateRules(context).complete(named); !made)
            return made.failure();
        return QualifiedRegion::of_class(*c);
    }
    if (auto e = named.as_enumeration())
        return QualifiedRegion::of_enumeration(*e);
    return context.ill_formed(at, "basic.lookup.qual",
                              "'{}' is not a class, namespace, or "
                              "enumeration",
                              named);
}

/* [basic.lookup.qual]/1: the lookup of a name before a ::, the first by
   unqualified lookup, "only namespaces, types, and templates whose
   specializations are types" considered (a local `int E` hides no
   enumeration `E` there); none of those, whatever else has the name, for
   the diagnostic */
static Analysed<LookupResult>
qualifier_lookup(Context &context, const Optional<QualifiedRegion> &region,
                 Name name, SyntaxElement at)
{
    for (LookupFor which : {LookupFor::Qualifier, LookupFor::Any}) {
        Analysed<LookupResult> found{LookupResult()};
        if (region)
            found =
                QualifiedNameRules(context).lookup(*region, name, at, which);
        else
            found = NameLookup(context, which).unqualified(name, at);
        if (!found || !found->empty())
            return found;
    }
    return LookupResult();
}

Analysed<QualifiedRegion> nested_name_specifier(Context &context,
                                                NestedNameSpecifier written,
                                                bool declarator)
{
    auto named = qualifier(context, written, declarator);
    if (!named)
        return named.failure();
    if (named->dependent)
        return context.ill_formed(
            written, "temp.res",
            "nested name specifier '{}' for declaration does not refer into "
            "a class, class template or class template partial "
            "specialization",
            *named->dependent);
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

static Optional<Class> class_of_dependent_bases(Context &context)
{
    for (Optional<Scope> at = context.scope(); at; at = at->enclosing())
        if (auto owner = at->owner())
            if (auto c = owner->as_class(); c && c->dependent_base_count())
                return c;
    return none_value;
}

/* [basic.lookup.classref]/4: the class, enumeration or template `name` is in
   the class `object` has or points to (empty: none is) */
static Analysed<LookupResult> object_class_name(Context &context, Type object,
                                                Name name, SyntaxElement at)
{
    auto c = object.as_class();
    if (!c || !c->is_defined())
        return LookupResult();
    auto member = MemberLookupRules(context).lookup(*c, name, at);
    if (!member)
        return member.failure();
    auto first = member->found.first();
    if (first && (first->as_class() || first->as_enumeration() ||
                  first->as_type_alias() || first->as_template()))
        return member->found;
    return LookupResult();
}

/* [temp.inst]/2: the class a nested-name-specifier names at `at`, whose
   members are looked up */
static Checked completed_qualifier(Context &context, Class c, SyntaxElement at)
{
    return TemplateRules(context).complete(Type::of_class(c),
                                           context.location(at));
}

Analysed<Qualifier> qualifier(Context &context, NestedNameSpecifier written,
                              bool declarator,
                              Optional<QualifyingScalar &> scalar,
                              Optional<Type> object)
{
    ScratchFrame<SyntaxElement> names(context.scratch);
    syntax::NestedNameParts parts =
        syntax::nested_name_components(written, &names);
    if (!parts.plain)
        return context.not_yet(written, "basic.lookup.qual",
                               "a nested-name-specifier of this form");
    Optional<QualifiedRegion> region;
    Optional<Type> dependent;
    WrittenQualifier before{.levels = 0, .global = parts.global};
    Name alias{0};
    if (parts.global)
        region = QualifiedRegion::global(context.global_scope());
    uint32_t after = names.size();
    for (SyntaxElement component : names) {
        after--;
        /* [expr.prim.id.qual]: decltype(e):: */
        if (!component.is_token() &&
            DecltypeSpecifier::accepts(component.kind())) {
            auto named = DeclarationRules(context).decltype_specifier(
                DecltypeSpecifier(component));
            if (!named)
                return named.failure();
            if (named->is_dependent()) {
                dependent = *named;
                before.levels = WrittenQualifier::Unnamed;
                continue;
            }
            auto found = region_of_type(context, component, *named);
            if (!found)
                return found.failure();
            region = *found;
            continue;
        }
        /* [temp.names]/1: a simple-template-id names a class, looked up
           by its template-name */
        SyntaxElement id = component;
        bool template_id = !component.is_token();
        if (template_id)
            id = SimpleTemplateId(component).template_id().name();
        Name name = context.name(id);
        /* [temp.names]/4 (clang's words): `<` after a member of a dependent
           type is a template-argument-list only after template */
        if (dependent && template_id &&
            !syntax::template_keyword_before(written, component))
            return context.ill_formed(component, "temp.names",
                                      "use 'template' keyword to treat '{}' "
                                      "as a dependent template name",
                                      name);
        /* [temp.res]/5: a member of a dependent type is a dependent type
           itself (a type or a class: what precedes a ::) */
        if (dependent) {
            Optional<SpecializationIndex> arguments;
            if (template_id) {
                auto given = DeclarationRules(context).dependent_arguments(
                    SimpleTemplateId(component).template_id().arguments());
                if (!given)
                    return given.failure();
                arguments = *given;
            }
            dependent =
                context.dependent_name_type(*dependent, name, arguments);
            continue;
        }
        if (region && region->kind() == QualifiedRegion::Kind::Enumeration)
            return context.ill_formed(id, "basic.lookup.qual",
                                      "'{}' is not a class, namespace, or "
                                      "enumeration",
                                      name);
        /* (std::, found by the parser in the global namespace: no scope
           between is searched again; a friend's declarator looks in the
           class it names first) */
        Optional<QualifiedRegion> searched = region;
        if (!region && !context.friend_declarator &&
            SyntaxRef(written).has(SyntaxFact::GlobalNamespace))
            searched = QualifiedRegion::global(context.global_scope());
        if (scalar)
            scalar->searched = searched;
        auto looked_up = qualifier_lookup(context, searched, name, id);
        if (!looked_up)
            return looked_up.failure();
        if (object && after + 1 == names.size() && !parts.global) {
            auto member = object_class_name(context, *object, name, id);
            if (!member)
                return member.failure();
            if (!member->empty())
                looked_up = *member;
            /* [basic.lookup.qual]: of a dependent object's class, a name that
               no unqualified lookup finds is looked up there, in each
               instantiation */
            bool template_ =
                template_id &&
                !(looked_up->first() && injected_template(*looked_up->first()));
            if (object->is_dependent() && (looked_up->empty() || template_)) {
                Optional<SpecializationIndex> arguments;
                if (template_id) {
                    auto given = DeclarationRules(context).dependent_arguments(
                        SimpleTemplateId(component).template_id().arguments());
                    if (!given)
                        return given.failure();
                    arguments = *given;
                }
                dependent = context.dependent_name_type(Type::placeholder(),
                                                        name, arguments);
                before.levels++;
                continue;
            }
        }
        Optional<Declaration> found = looked_up->first();
        /* (a member of a nested class is in the classes around it) */
        bool nested =
            declarator && found && (found->as_class() || found->as_template());
        /* [class.access]/5: a first name found in a class, too (the
           injected-class-name of a base) */
        if ((region || looked_up->naming()) && !nested)
            if (Checked checked =
                    AccessRules(context).accessible_found(id, *looked_up);
                !checked)
                return checked.failure();
        /* [temp.dep.type]/6: "a member of an unknown specialization": a
           dependent base of the current instantiation may have the name, as
           its own injected-class-name */
        if (!found && region && !template_id && !declarator)
            if (auto owner = region->owner())
                if (auto c = owner->as_class();
                    c && c->dependent_base_count()) {
                    dependent = context.dependent_name_type(Type::of_class(*c),
                                                            name, none_value);
                    region = none_value;
                    continue;
                }
        if (!found && region)
            return not_found_in(context, id, *region, "member");
        /* [ext:clang_builtin_templates]: __make_integer_seq<...>:: */
        if (!found && template_id && context.is_reserved(name)) {
            auto named = DeclarationRules(context).builtin_template_id(
                SimpleTemplateId(component));
            if (!named)
                return named.failure();
            if (named->is_dependent()) {
                dependent = *named;
                continue;
            }
            auto within = region_of_type(context, component, *named);
            if (!within)
                return within.failure();
            region = *within;
            continue;
        }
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
            /* [basic.lookup.qual]/1: an alias template's
               enumeration */
            if (auto e = named->as_enumeration()) {
                region = QualifiedRegion::of_enumeration(*e);
                before.levels++;
                continue;
            }
            if (!named->as_class() && scalar && !after) {
                *scalar = {.named = *named, .searched = searched};
                return Qualifier{};
            }
            if (!named->as_class())
                return context.ill_formed(
                    id, "expr.prim.id.qual",
                    "'{}' cannot be used prior to '::' because it has no "
                    "members",
                    *named);
            /* [temp.inst]/2: its members are looked up */
            if (Checked made =
                    completed_qualifier(context, *named->as_class(), id);
                !made)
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
            if (names.size() == 1 && !parts.global)
                alias = context.name(component);
            continue;
        }
        /* [namespace.udecl]/20: "the name introduced by the
           using-declaration is treated as a typedef-name", of a dependent
           type */
        if (auto using_ = found->as_base_using(); using_ && using_->typename_) {
            dependent = context.dependent_name_type(using_->qualifier, name);
            before.levels = WrittenQualifier::Unnamed;
            continue;
        }
        /* [temp.names]: a template is named with its arguments.  [impl.clang]:
           with -fms-compatibility it is a dependent base's name */
        if (auto derived = class_of_dependent_bases(context);
            found->as_template() && derived && context.microsoft_compatible()) {
            context.extension_warning(
                context.location(id), "microsoft-template",
                "use of undeclared identifier '{}'; unqualified lookup into "
                "dependent bases of class template '{}' is a Microsoft "
                "extension",
                name, Declaration(*derived).name());
            dependent =
                context.dependent_name_type(Type::of_class(*derived), name);
            before.levels = WrittenQualifier::Unnamed;
            continue;
        }
        if (found->as_template())
            return context.ill_formed(id, "temp.names",
                                      "use of class template '{}' requires "
                                      "template arguments",
                                      *found);
        if (found->scope().is_template_parameters() && !found->as_class())
            return context.ill_formed(id, "basic.lookup.qual",
                                      "'{}' is not a class, namespace, or "
                                      "enumeration",
                                      *found);
        auto next = region_of(*found);
        /* clang: "'x' is not a class, namespace, or enumeration", a
           typedef-name's type after it, and where a variable or function
           was declared */
        if (!next && found->as_type_alias() && scalar && !after) {
            *scalar = {.named = *found->as_type_alias(), .searched = searched};
            return Qualifier{};
        }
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
            if (Checked made = completed_qualifier(
                    context, *next->owner()->as_class(), id);
                !made)
                return made.failure();
        region = *next;
        before.levels++;
        /* [temp.inst]/2: a class template's specialization, or a member
           class of one, whose members are looked up */
        if (Optional<Declaration> owner = region->owner())
            if (auto c = owner->as_class())
                if (Checked made = completed_qualifier(context, *c, id); !made)
                    return made.failure();
    }
    /* (a nested-name-specifier is :: or names one at least) */
    return Qualifier{.region = region,
                     .dependent = dependent,
                     .written = before,
                     .alias = alias};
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
    /* [class.copy.assign]/2: the implicitly-declared one */
    if (region.kind() == QualifiedRegion::Kind::Class &&
        name == Name::operator_of(PreprocessingOpOrPunc::Equal))
        return context.not_yet(id, "class.copy.assign",
                               "a call of the implicit assignment operator by "
                               "name");
    /* (by its declaration: an enumeration is named in its own
       enumerator-list, before it has a type) */
    return context.ill_formed(id, "basic.lookup.qual",
                              "no {} named '{}' in '{}'", what, name, *owner);
}

} // namespace cplusplus::sema2
