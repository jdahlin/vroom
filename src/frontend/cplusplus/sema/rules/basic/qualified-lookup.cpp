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
module;

#include <string_view>
#include <initializer_list>
#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_class;
import :rules_expression;
import :rules_declaration;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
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
    return NameLookup::resolved(context, introduced(region, name, at, which),
                                name, at);
}

Analysed<LookupResult>
QualifiedNameRules::lookup_called(QualifiedRegion region, Name name,
                                  Location at,
                                  const Context::SearchedWith &searched)
{
    if (!context.watch() || region.kind() == QualifiedRegion::Kind::Class ||
        region.kind() == QualifiedRegion::Kind::Enumeration ||
        is_builtin_function(context, name))
        return lookup(region, name, at);
    /* (a call that waits keeps whether there is one function alone:
       waiting_qualified_call) */
    NameLookup names(context);
    auto found = ArgumentDependentLookup::found_for(
        context, names, region.members(), name, at, searched);
    if (found && searched.waits &&
        (found->only_function() ||
         (searched.specified && !found->has_function_template())))
        return lookup(region, name, at);
    return NameLookup::resolved(context, found, name, at);
}

Analysed<LookupResult> QualifiedNameRules::introduced(QualifiedRegion region,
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
        /* [impl.sema]: a member whose declaration was refused */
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
    return names.in_namespace(region.members(), name, at);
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

Optional<Type> introduced_typename(Context &context, Declaration found)
{
    auto using_ = found.as_base_using();
    if (!using_)
        return none_value;
    /* ([temp.res]/8: of a class that depends on nothing, which a dependent
       base may have as its base: the type is that class's member) */
    if (auto named = using_->qualifier.as_class();
        named && !using_->qualifier.is_dependent() && !using_->constructors) {
        Diagnostics::Trap quiet(context);
        auto members = MemberLookupRules(context).introduced(
            *named, found.name(), found.where());
        if (!members)
            return none_value;
        auto member = members->found.first();
        if (!member)
            return none_value;
        if (auto c = member->as_class())
            return Type::of_class(*c);
        if (auto e = member->as_enumeration())
            return Type::of_enumeration(*e);
        return member->as_type_alias();
    }
    if (!using_->typename_)
        return none_value;
    /* ([temp.variadic]/5: of a pack, what its expansion introduces in the
       class) */
    Type qualifier = using_->qualifier;
    if (qualifier.as_pack_expansion())
        qualifier = Type::of_class(*found.scope().owner()->as_class());
    return context.dependent_name_type(qualifier, found.name());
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

/* [basic.lookup.classref]/4: the class, enumeration or template `name` is in
   the class `object` has or points to (empty: none is) */
static Analysed<LookupResult> object_class_name(Context &context, Type object,
                                                Name name, SyntaxElement at)
{
    auto c = object.as_class();
    if (!c)
        return LookupResult();
    if (Checked made = TemplateRules(context).complete(Type::of_class(*c),
                                                       context.location(at));
        !made)
        return made.failure();
    if (!c->is_defined())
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

/* `found`, before a ::, names no region (clang's words: a typedef-name's type
   after it, and where a variable or function was declared) */
static Failed not_a_region(Context &context, SyntaxElement id,
                           Declaration found)
{
    Name name = context.name(id);
    if (auto aliased = found.as_type_alias())
        return context.ill_formed(id, "basic.lookup.qual",
                                  "'{}' (aka '{}') is not a class, "
                                  "namespace, or enumeration",
                                  name, *aliased);
    Failed failed = context.ill_formed(id, "basic.lookup.qual",
                                       "'{}' is not a class, "
                                       "namespace, or enumeration",
                                       name);
    context.note(found.where(), "'{}' declared here", name);
    return failed;
}

/* [basic.lookup.qual]/3: members of a class are looked up once it is complete
   or being defined */
static Checked complete_region(Context &context, QualifiedRegion region,
                               SyntaxElement at)
{
    if (region.kind() != QualifiedRegion::Kind::Class)
        return done;
    Class of = *region.owner()->as_class();
    if (Checked made = completed_qualifier(context, of, at); !made)
        return made;
    if (of.is_defined() || of.is_pattern() ||
        of.members().encloses(context.scope()))
        return done;
    return context.ill_formed(at, "basic.lookup.qual",
                              "incomplete type '{}' named in nested name "
                              "specifier",
                              Declaration(of));
}

Checked QualifiedNameRules::kept_names(SyntaxElement written)
{
    if (SyntaxElement type = syntax::kept_type_name(written)) {
        auto found = NameLookup(context).unqualified(context.name(type), type);
        if (!found)
            return found.failure();
        if (found->empty())
            return context.ill_formed(type, "basic.lookup.unqual",
                                      "unknown type name '{}'",
                                      context.name(type));
    }
    OwnedArray<SyntaxElement> names;
    syntax::KeptQualifiedNames kept(written);
    auto same = [&](SyntaxElement a, SyntaxElement b) {
        return context.name(a) == context.name(b);
    };
    while (kept.next(names, same))
        if (Checked checked = kept_name({names.data(), names.size()},
                                        kept.global, kept.qualifies);
            !checked)
            return checked;
    return done;
}

Checked QualifiedNameRules::kept_name(CheckedSpan<const SyntaxElement> names,
                                      bool global, bool qualifies)
{
    Optional<QualifiedRegion> region;
    if (global)
        region = QualifiedRegion::global(context.global_scope());
    for (uint32_t i = 0; i < names.size(); i++) {
        SyntaxElement id = names[i];
        bool last = i + 1 == names.size() && !qualifies;
        Name name = context.name(id);
        auto entries = qualifier_lookup(context, region, name, id);
        if (!entries)
            return entries.failure();
        Optional<Declaration> found = entries->first();
        if (!found && !region)
            return context.ill_formed(id, "basic.lookup.qual",
                                      "use of undeclared identifier '{}'",
                                      name);
        if (!found) {
            /* (a dependent base may have it) */
            if (auto owner = region->owner())
                if (auto of = owner->as_class();
                    of &&
                    (of->dependent_base_count() || of->has_lost_members()))
                    return done;
            const char *what = "member";
            if (last)
                what = "type";
            return not_found_in(context, id, *region, what);
        }
        if (last)
            return done;
        auto next = region_of(*found);
        auto aliased = found->as_type_alias();
        if (!next &&
            (found->as_template() || found->scope().is_template_parameters() ||
             (aliased && aliased->is_dependent())))
            return done;
        if (!next)
            return not_a_region(context, id, *found);
        region = *next;
        if (Checked complete = complete_region(context, *region, id); !complete)
            return complete;
    }
    return done;
}

/* [basic.lookup.qual]/1: the names of a nested-name-specifier, each looked up
   in what the names before it nominate */
class QualifierNames
{
  public:
    QualifierNames(Context &context, NestedNameSpecifier written,
                   bool declarator, Optional<QualifyingScalar &> scalar,
                   Optional<Type> object, bool members_searched)
        : context(context), written(written), declarator(declarator),
          scalar(scalar), object(object), members_searched(members_searched),
          names(context.scratch),
          parts(syntax::nested_name_components(written, &names)),
          after(names.size())
    {
    }
    Analysed<Qualifier> nominated();
    Analysed<Optional<ComparedMember>> compared();

  private:
    /* a name before a ::, `template_id` with the template arguments after
       it; `id` the name's own token */
    struct Component {
        SyntaxElement written;
        SyntaxElement id;
        Name name;
        bool template_id = false;
    };
    Checked component(SyntaxElement element);
    Checked decltype_component(DecltypeSpecifier element);
    Checked member_of_dependent(const Component &c);
    Analysed<Optional<SpecializationIndex>> arguments(const Component &c);
    Analysed<bool> in_object_class(const Component &c, LookupResult &found);
    Checked not_found(const Component &c);
    Checked template_component(const Component &c, Declaration found,
                               const Optional<QualifiedRegion> &searched);
    bool dependent_component(const Component &c, Declaration found);
    Checked region_component(const Component &c, Declaration found,
                             const Optional<QualifiedRegion> &searched);

    Context &context;
    NestedNameSpecifier written;
    bool declarator;
    Optional<QualifyingScalar &> scalar;
    Optional<Type> object;
    bool members_searched;
    ScratchFrame<SyntaxElement> names;
    syntax::NestedNameParts parts;
    /* how many names follow the one looked up */
    uint32_t after;
    /* the names so far when the first is a typedef-name of a class, for the
       alias of a dependent member template's specialization after them */
    WrittenAlias class_alias;
    /* what the names so far nominate */
    Qualifier result;
};

Analysed<Qualifier> QualifierNames::nominated()
{
    if (!parts.plain)
        return context.not_yet(written, "basic.lookup.qual",
                               "a nested-name-specifier of this form");
    result.written = {.levels = 0, .global = parts.global};
    if (parts.global)
        result.region = QualifiedRegion::global(context.global_scope());
    for (SyntaxElement element : names) {
        after--;
        if (Checked checked = component(element); !checked)
            return checked.failure();
    }
    /* (a nested-name-specifier is :: or names one at least) */
    return result;
}

Analysed<Optional<ComparedMember>> QualifierNames::compared()
{
    using Result = Optional<ComparedMember>;
    /* (the form alone rules most out, before anything is looked up) */
    if (!parts.plain || names.size() < 2)
        return Result();
    SyntaxElement last = names[names.size() - 1];
    if (last.is_token() || !SimpleTemplateId::accepts(last.kind()))
        return Result();
    SimpleTemplateIdTemplateId id = SimpleTemplateId(last).template_id();
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.arguments(), &items);
    if (!id.name().is_identifier() || items.size() != 1 ||
        items[0].is(SyntaxKind::BracedInitList) ||
        (!items[0].is_token() && cplusplus::TypeId::accepts(items[0].kind())))
        return Result();
    if (parts.global)
        result.region = QualifiedRegion::global(context.global_scope());
    for (uint32_t i = 0; i + 1 < names.size(); i++) {
        after--;
        if (Checked checked = component(names[i]); !checked)
            return checked.failure();
    }
    if (result.dependent || !result.region)
        return Result();
    auto found = QualifiedNameRules(context).lookup(
        *result.region, context.name(id.name()), id.name());
    if (!found)
        return found.failure();
    auto first = found->first();
    if (!first || !(first->as_variable() || first->as_enumerator()))
        return Result();
    syntax::AngleBrackets operators = syntax::angle_brackets(last);
    return Result(ComparedMember{.region = *result.region,
                                 .identifier = id.name(),
                                 .less = operators.less,
                                 .right = items[0],
                                 .greater = operators.greater});
}

Checked QualifierNames::component(SyntaxElement element)
{
    if (!element.is_token() && DecltypeSpecifier::accepts(element.kind()))
        return decltype_component(DecltypeSpecifier(element));
    /* [temp.names]/1: a simple-template-id names a class, looked up
       by its template-name */
    SyntaxElement id = element;
    bool template_id = !element.is_token();
    if (template_id)
        id = SimpleTemplateId(element).template_id().name();
    Component c{.written = element,
                .id = id,
                .name = context.name(id),
                .template_id = template_id};
    if (result.dependent)
        return member_of_dependent(c);
    Optional<QualifiedRegion> region = result.region;
    if (region && region->kind() == QualifiedRegion::Kind::Enumeration)
        return context.ill_formed(id, "basic.lookup.qual",
                                  "'{}' is not a class, namespace, or "
                                  "enumeration",
                                  c.name);
    /* (std::, found by the parser in the global namespace: no scope
       between is searched again; a friend's declarator looks in the
       class it names first) */
    Optional<QualifiedRegion> searched = region;
    if (!region && !context.friend_declarator &&
        SyntaxRef(written).has(SyntaxFact::GlobalNamespace))
        searched = QualifiedRegion::global(context.global_scope());
    if (scalar)
        scalar->searched = searched;
    auto looked_up = qualifier_lookup(context, searched, c.name, id);
    if (!looked_up)
        return looked_up.failure();
    LookupResult entries = *looked_up;
    if (object && after + 1 == names.size() && !parts.global) {
        auto waits = in_object_class(c, entries);
        if (!waits)
            return waits.failure();
        if (*waits)
            return done;
    }
    Optional<Declaration> found = entries.first();
    /* (a member of a nested class is in the classes around it) */
    bool nested =
        declarator && found && (found->as_class() || found->as_template());
    /* [class.access]/5: a first name found in a class, too (the
       injected-class-name of a base) */
    if ((region || entries.naming()) && !nested)
        if (Checked checked =
                AccessRules(context).accessible_found(id, entries);
            !checked)
            return checked;
    if (!found)
        return not_found(c);
    if (template_id)
        return template_component(c, *found, searched);
    if (dependent_component(c, *found))
        return done;
    return region_component(c, *found, searched);
}

/* [expr.prim.id.qual]: decltype(e):: */
Checked QualifierNames::decltype_component(DecltypeSpecifier element)
{
    auto named = DeclarationRules(context).decltype_specifier(element);
    if (!named)
        return named.failure();
    if (named->is_dependent()) {
        result.dependent = *named;
        result.written.levels = WrittenQualifier::Unnamed;
        return done;
    }
    auto found = region_of_type(context, element, *named);
    if (!found)
        return found.failure();
    result.region = *found;
    return done;
}

/* [temp.res]/5: a member of a dependent type is a dependent type itself (a
   type or a class: what precedes a ::) */
Checked QualifierNames::member_of_dependent(const Component &c)
{
    if (c.template_id)
        if (Checked keyword =
                TemplateArgumentRules::after_template_keyword(context, c.id);
            !keyword)
            return keyword;
    auto given = arguments(c);
    if (!given)
        return given.failure();
    result.dependent =
        context.dependent_name_type(*result.dependent, c.name, *given);
    result.alias.members++;
    return done;
}

/* the template arguments of a dependent component, none when it is a name */
Analysed<Optional<SpecializationIndex>>
QualifierNames::arguments(const Component &c)
{
    if (!c.template_id)
        return Optional<SpecializationIndex>(none_value);
    DeclarationRules declarations(context);
    auto given = TemplateArgumentRules(declarations)
                     .dependent_arguments(
                         SimpleTemplateId(c.written).template_id().arguments());
    if (!given)
        return given.failure();
    return Optional<SpecializationIndex>(*given);
}

/* [basic.lookup.classref]/4: the first name, looked up in the object's class
   too: what is found there is `found`.  True: it is looked up there in each
   instantiation */
Analysed<bool> QualifierNames::in_object_class(const Component &c,
                                               LookupResult &found)
{
    auto member = object_class_name(context, *object, c.name, c.id);
    if (!member)
        return member.failure();
    if (!member->empty())
        found = *member;
    /* [basic.lookup.qual]: of a dependent object's class, a name that
       no unqualified lookup finds is looked up there, in each
       instantiation */
    bool template_ =
        c.template_id && !(found.first() && injected_template(*found.first()));
    /* (or finds as a class template, whose injected-class-name it is to be
       there: [temp.local]/1) */
    bool injected =
        !c.template_id && found.first() && found.first()->as_template();
    if (!object->is_dependent() || !(found.empty() || template_ || injected))
        return false;
    auto given = arguments(c);
    if (!given)
        return given.failure();
    result.dependent =
        context.dependent_name_type(Type::placeholder(), c.name, *given);
    result.written.levels++;
    return true;
}

/* no declaration has the name: a dependent base may, or it is a builtin
   template's */
Checked QualifierNames::not_found(const Component &c)
{
    /* [temp.dep.type]/6: "a member of an unknown specialization": a
       dependent base of the current instantiation may have the name, as
       its own injected-class-name */
    if (result.region && !declarator)
        if (auto owner = result.region->owner())
            if (auto of = owner->as_class(); of && of->dependent_base_count()) {
                if (c.template_id)
                    if (Checked keyword =
                            TemplateArgumentRules::after_template_keyword(
                                context, c.id);
                        !keyword)
                        return keyword;
                auto given = arguments(c);
                if (!given)
                    return given.failure();
                result.dependent = context.dependent_name_type(
                    Type::of_class(*of), c.name, *given);
                result.region = none_value;
                return done;
            }
    if (result.region)
        return not_found_in(context, c.id, *result.region, "member");
    /* [ext:clang_builtin_templates]: __make_integer_seq<...>:: */
    if (c.template_id && context.is_reserved(c.name)) {
        DeclarationRules declarations(context);
        auto named = TemplateArgumentRules(declarations)
                         .builtin_template_id(SimpleTemplateId(c.written));
        if (!named)
            return named.failure();
        if (named->is_dependent()) {
            result.dependent = *named;
            return done;
        }
        auto within = region_of_type(context, c.written, *named);
        if (!within)
            return within.failure();
        result.region = *within;
        return done;
    }
    /* [impl.clang]: with -fms-compatibility, a dependent base's */
    if (!c.template_id) {
        result.dependent = DependentBaseLookup(context).assumed_member(c.id);
        if (result.dependent) {
            result.written.levels = WrittenQualifier::Unnamed;
            return done;
        }
    }
    return context.ill_formed(c.id, "basic.lookup.qual",
                              "use of undeclared identifier '{}'", c.name);
}

/* [temp.dep.type]/1: whether a template-id of the template-name `name` may be
   the class whose member is defined: one its declarator-id names, where a
   template-head before that is read */
static bool names_class_defined(Context &context, Name name)
{
    SyntaxElement qualifier = context.nesting.member_qualifier;
    if (!qualifier)
        return true;
    ScratchFrame<SyntaxElement> names(context.scratch);
    syntax::nested_name_components(SyntaxRef(qualifier), &names);
    for (SyntaxElement each : names)
        if (!each.is_token() && SimpleTemplateId::accepts(each.kind()) &&
            context.name(SimpleTemplateId(each).template_id().name()) == name)
            return true;
    return false;
}

/* [temp.names]/1: a simple-template-id, whose template-name names `found` */
Checked
QualifierNames::template_component(const Component &c, Declaration found,
                                   const Optional<QualifiedRegion> &searched)
{
    Optional<Template> of = injected_template(found);
    if (!of)
        return context.ill_formed(c.id, "temp.names", "'{}' is not a template",
                                  c.name);
    Optional<SpecializationIndex> written_as;
    Restore<bool> named_alone(context.keeps_aliases, false);
    DeclarationRules declarations(context);
    auto named = TemplateArgumentRules(declarations)
                     .template_id_type(SimpleTemplateId(c.written), *of,
                                       none_value, written_as);
    if (!named)
        return named.failure();
    /* [temp.dep.type]/9.6: a template-id with a dependent
       argument names a dependent type */
    if (named->is_dependent()) {
        if (context.nesting.member_heads &&
            names_class_defined(context, c.name))
            if (auto defined = TemplateRules(context).defined_class(*named)) {
                result.region = QualifiedRegion::of_class(*defined);
                context.nesting.member_defined = *defined;
                result.written.levels++;
                return done;
            }
        result.dependent = *named;
        result.alias = {.template_id = written_as};
        if (class_alias) {
            result.alias = class_alias;
            result.alias.members++;
        }
        result.written.arguments = written_arguments(context, *of, c.written);
        return done;
    }
    /* [basic.lookup.qual]/1: an alias template's
       enumeration */
    if (auto e = named->as_enumeration()) {
        result.region = QualifiedRegion::of_enumeration(*e);
        result.written.levels++;
        return done;
    }
    if (!named->as_class() && scalar && !after) {
        *scalar = {.named = *named, .searched = searched};
        result = Qualifier{};
        return done;
    }
    if (!named->as_class())
        return context.ill_formed(
            c.id, "expr.prim.id.qual",
            "'{}' cannot be used prior to '::' because it has no "
            "members",
            *named);
    /* [temp.inst]/2: its members are looked up */
    if (members_searched || after)
        if (Checked made =
                completed_qualifier(context, *named->as_class(), c.id);
            !made)
            return made;
    result.region = QualifiedRegion::of_class(*named->as_class());
    result.written.levels++;
    return done;
}

/* [temp.dep.type]/7: whether the name `found` has is a dependent type's */
bool QualifierNames::dependent_component(const Component &c, Declaration found)
{
    /* [temp.dep.type]/7.1: a type template parameter, or a
       typedef-name of a dependent type */
    if (found.as_template_parameter() == TemplateParameterKind::Type) {
        result.dependent = context.template_parameter_type(
            *found.template_parameter_position());
        return true;
    }
    if (auto aliased = found.as_type_alias();
        aliased && aliased->is_dependent()) {
        result.dependent = *aliased;
        result.written.levels = WrittenQualifier::Unnamed;
        if (after + 1 == names.size() && !parts.global)
            result.alias.name = c.name;
        return true;
    }
    /* [namespace.udecl]/20: "the name introduced by the
       using-declaration is treated as a typedef-name", of a dependent
       type */
    if (auto introduced = introduced_typename(context, found)) {
        result.dependent = *introduced;
        result.written.levels = WrittenQualifier::Unnamed;
        return true;
    }
    /* [temp.names]: a template is named with its arguments.  [impl.clang]:
       with -fms-compatibility it is a dependent base's name */
    if (!found.as_template())
        return false;
    result.dependent = DependentBaseLookup(context).assumed_member(c.id);
    if (!result.dependent)
        return false;
    result.written.levels = WrittenQualifier::Unnamed;
    return true;
}

/* a name of a namespace, class or enumeration, or a typedef-name of one;
   [temp.dep.type]/1: a class template's own name inside it is a class's */
Checked
QualifierNames::region_component(const Component &c, Declaration found,
                                 const Optional<QualifiedRegion> &searched)
{
    if (found.as_template())
        return context.ill_formed(c.id, "temp.names",
                                  "use of class template '{}' requires "
                                  "template arguments",
                                  found);
    if (found.scope().is_template_parameters() && !found.as_class())
        return context.ill_formed(c.id, "basic.lookup.qual",
                                  "'{}' is not a class, namespace, or "
                                  "enumeration",
                                  found);
    auto next = region_of(found);
    if (!next && found.as_type_alias() && scalar && !after) {
        *scalar = {.named = *found.as_type_alias(), .searched = searched};
        result = Qualifier{};
        return done;
    }
    if (!next)
        return not_a_region(context, c.id, found);
    if (!declarator)
        if (Checked usable = available(context, context.location(c.id), found);
            !usable)
            return usable;
    /* [temp.inst]/2: a class template's specialization, a member class of
       one, or a typedef-name of either, whose members are looked up */
    if (Optional<Declaration> owner = next->owner();
        owner && (members_searched || after))
        if (auto of = owner->as_class())
            if (Checked made = completed_qualifier(context, *of, c.id); !made)
                return made;
    if (!declarator && members_searched && !after)
        if (Checked complete = complete_region(context, *next, c.id); !complete)
            return complete;
    if (found.as_type_alias() && after + 1 == names.size() && !parts.global)
        class_alias.name = c.name;
    else if (class_alias)
        class_alias.members++;
    result.region = *next;
    result.written.levels++;
    return done;
}

Analysed<Qualifier> qualifier(Context &context, NestedNameSpecifier written,
                              bool declarator,
                              Optional<QualifyingScalar &> scalar,
                              Optional<Type> object, bool members_searched)
{
    return QualifierNames(context, written, declarator, scalar, object,
                          members_searched)
        .nominated();
}

Analysed<Optional<ComparedMember>> compared_member(Context &context,
                                                   NestedNameSpecifier written)
{
    return QualifierNames(context, written, false, none_value, none_value, true)
        .compared();
}

/* of a word of not_found_in's */
static SpellingRules::Wanted wanted_of(std::string_view what)
{
    if (what == "member")
        return SpellingRules::Wanted::Member;
    return what == "class template" ? SpellingRules::Wanted::Template
                                    : SpellingRules::Wanted::Type;
}

Failed not_found_in(Context &context, SyntaxElement id, QualifiedRegion region,
                    const char *what)
{
    Name name = context.name(id);
    /* ([stmt.ambig]/1: what could be a declaration is one) */
    if (std::string_view(what) == "member" &&
        context.reads_as_declaration(context.location(id)))
        what = "type";
    Optional<Declaration> owner = region.owner();
    DiagnosticText message;
    if (!owner || region.kind() == QualifiedRegion::Kind::Namespace) {
        if (owner)
            context.format(message, "no {} named '{}' in namespace '{}'", what,
                           name, *owner);
        else
            context.format(message, "no {} named '{}' in the global namespace",
                           what, name);
        return SpellingRules(context).not_member(
            id, region, "basic.lookup.qual", message.text(), wanted_of(what));
    }
    /* (one its instantiation did not make, which was reported) */
    if (auto c = owner->as_class(); c && c->has_lost_members())
        return Failed{Failure::Diagnosed};
    if (is_undefined_specialization(*owner))
        return incomplete_variable_type(context, context.location(id),
                                        Type::of_class(*owner->as_class()));
    /* [class.copy.assign]/2: the implicitly-declared one */
    if (region.kind() == QualifiedRegion::Kind::Class &&
        name == Name::operator_of(PreprocessingOpOrPunc::Equal))
        return context.not_yet(id, "class.copy.assign",
                               "a call of the implicit assignment operator by "
                               "name");
    /* (by its declaration: an enumeration is named in its own
       enumerator-list, before it has a type) */
    context.format(message, "no {} named '{}' in '{}'", what, name, *owner);
    return SpellingRules(context).not_member(id, region, "basic.lookup.qual",
                                             message.text(), wanted_of(what));
}

} // namespace cplusplus::sema

} // extern "C++"
