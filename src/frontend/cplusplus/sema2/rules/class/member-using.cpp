/*
 * member-using.cpp: [namespace.udecl] using-declarations of a class: a
 * base class's members introduced into the derived class's scope, those of
 * a base that depends on a template parameter in each specialization
 * ([temp.inst]/3), and the base's constructors ([class.inhctor.init],
 * inheriting-constructors.cpp).
 */
#include "../template/unexpanded-packs.h"
#include "../../context/specializations.h"
#include "../basic/qualified-lookup.h"
#include "../basic/usual-deallocation.h"
#include "../declaration/declarations.h"
#include "../template/templates.h"
#include "access.h"
#include "conversion-functions.h"
#include "member-lookup.h"
#include "../declaration/using-declaration.h"

namespace cplusplus::sema2
{

/* [class.qual]/2.2: "in a using-declarator of a using-declaration that is a
   member-declaration, if the name specified after the
   nested-name-specifier is the same as the identifier or the
   simple-template-id's template-name in the last component of the
   nested-name-specifier, the name is instead considered to name the
   constructor of class C" (or it is the injected-class-name, /2.1) */
static bool inherits_constructors(Context &context, NestedNameSpecifier written,
                                  Name name, Optional<Class> named)
{
    if (named && Declaration(*named).name() == name)
        return true;
    ScratchFrame<SyntaxElement> components(context.scratch);
    syntax::nested_name_components(SyntaxRef(written), &components);
    if (components.empty())
        return false;
    SyntaxElement last = components.back();
    if (!last.is_token() && last.kind() == SyntaxKind::SimpleTemplateId)
        last = SimpleTemplateId(last).template_id().name();
    return last && last.is_identifier() && context.name(last) == name;
}

/* clang: "using declaration refers into 'B::', which is not a base class of
   'D'" */
static Checked is_base(Context &context, Location at, Class of, Class base)
{
    if (Declaration(of) == Declaration(base))
        return context.ill_formed(at, "namespace.udecl",
                                  "using declaration refers to its own class");
    if (!of.derives_from(base))
        return context.ill_formed(at, "namespace.udecl",
                                  "using declaration refers into '{}', which "
                                  "is not a base class of '{}'",
                                  Declaration(base), Declaration(of));
    return done;
}

/* [namespace.udecl]/1: a using-declarator that names a constructor inherits
   those of "the nominated base class", a direct one: only its constructor
   is called by the class's ([class.base.init]; clang's words) */
static Checked is_direct_base(Context &context, Location at, Class of,
                              Class base)
{
    for (BaseClass direct : of.bases())
        if (Declaration(direct.base) == Declaration(base))
            return done;
    return context.ill_formed(at, "namespace.udecl",
                              "'{}' is not a direct base of '{}', cannot "
                              "inherit constructors",
                              Declaration(base), Declaration(of));
}

Checked UsingRules::member_using_declaration(UsingDeclaration written,
                                             MemberAccessGiven access)
{
    AttributeEffects leading;
    leading.of_using_declarator = true;
    if (Checked checked =
            attributes(context, syntax::using_leading_attributes(written),
                       AttributeSubject::Declared, leading);
        !checked)
        return checked;
    using_attribute_extension(context,
                              syntax::using_leading_attributes(written));
    ScratchFrame<syntax::ListedUsing> declarators(context.scratch);
    syntax::using_declarators(written, &declarators);
    Checked result = done;
    for (syntax::ListedUsing d : declarators) {
        auto if_exists = using_if_exists(d, leading);
        if (!if_exists) {
            result = if_exists.failure();
            continue;
        }
        if (Checked declared =
                member_using_declarator(d.written, access, d.pack, *if_exists);
            !declared)
            result = declared;
    }
    return result;
}

Checked UsingRules::member_using_declarator(UsingDeclarator written,
                                            MemberAccessGiven access, bool pack,
                                            bool if_exists)
{
    SyntaxElement id = written.identifier();
    if (!id)
        id = written.unqualified_id();
    ConversionFunctionId conversion = syntax::conversion_declarator_id(id);
    if (!id || (!id.is_identifier() && !conversion &&
                !OperatorFunctionId::accepts(id.kind()) &&
                !LiteralOperatorId::accepts(id.kind())))
        return template_id_named(written);
    Optional<Type> converts_to;
    if (conversion) {
        DeclarationRules declarations(context);
        auto type =
            ConversionFunctionRules(declarations).conversion_type(conversion);
        if (!type)
            return type.failure();
        converts_to = *type;
    }
    Class of = *context.scope().owner()->as_class();
    NestedNameSpecifier nested = written.nested_name_specifier();
    auto named = qualifier(context, nested);
    if (!named)
        return named.failure();
    Name name = context.name(id);
    bool typename_ = syntax::using_declarator_typename(written);
    Location at = context.location(id);
    Location qualifier_at = context.location(nested);
    /* [temp.variadic]/5: "In a using-declaration ([namespace.udecl]); the
       pattern is a using-declarator." */
    bool names_pack =
        named->dependent && has_unexpanded_pack(context, *named->dependent);
    if (pack && !names_pack)
        return context.ill_formed(written, "temp.variadic",
                                  "pack expansion does not contain any "
                                  "unexpanded parameter packs");
    if (names_pack && !pack)
        if (Checked checked = expanded(context, *named->dependent, qualifier_at,
                                       "using declaration");
            !checked)
            return checked.failure();
    Optional<Class> base;
    bool constructors = false;
    if (!named->dependent) {
        auto owner = named->region->owner();
        if (owner)
            base = owner->as_class();
        constructors = inherits_constructors(context, nested, name, base);
        /* [namespace.udecl]/3: "In a using-declaration used as a
           member-declaration, each using-declarator shall either name an
           enumerator or have a nested-name-specifier naming a base class of
           the class being defined." */
        if (!constructors && !conversion && !(base && of.derives_from(*base))) {
            auto found =
                QualifiedNameRules(context).lookup(*named->region, name, id);
            if (!found)
                return found.failure();
            if (found->empty() && !base &&
                named->region->kind() == QualifiedRegion::Kind::Enumeration)
                return not_found_in(context, id, *named->region, "member");
            auto first = found->first();
            /* (a name of a class or enumeration that the enumerator hides
               is introduced with it: none is a member here) */
            bool hides_type = false;
            if (first && first->as_enumerator() &&
                named->region->kind() != QualifiedRegion::Kind::Enumeration) {
                auto types = QualifiedNameRules(context).lookup(
                    *named->region, name, id, LookupFor::Type);
                if (!types)
                    return types.failure();
                hides_type = !types->empty() && !(*types->first() == *first);
            }
            if (first && first->as_enumerator() && !hides_type) {
                if (typename_)
                    return context.ill_formed(at, "namespace.udecl",
                                              "'typename' keyword used on a "
                                              "non-type");
                if (Checked checked =
                        AccessRules(context).accessible_found(at, *found);
                    !checked)
                    return checked;
                Optional<DeclarationIndex> qualified_by;
                if (owner)
                    qualified_by = owner->index();
                return member_enumerator_declarator(at, *first->as_enumerator(),
                                                    qualified_by, access);
            }
        }
        if (!base)
            return context.ill_formed(qualifier_at, "namespace.udecl",
                                      "using declaration in class refers into "
                                      "a namespace");
    }
    Optional<Type> through = named->dependent;
    if (!through && base)
        through = Type::of_class(*base);
    if (through && !conversion && !pack)
        /* [class.mem]/5: "A member shall not be declared twice in the
           member-specification" (clang's words, of the same qualifier) */
        if (!context.first_in_class({.of = Declaration(of).index(),
                                     .name = name,
                                     .qualifier = *through,
                                     .typename_ = typename_}))
            return context.ill_formed(at, "class.mem",
                                      "redeclaration of using declaration");
    BaseUsing kept{.qualifier = Type::of_class(of),
                   .typename_ = typename_,
                   .constructors = constructors,
                   .if_exists = if_exists};
    if (named->dependent)
        kept.constructors = inherits_constructors(context, nested, name, base);
    if (kept.constructors && if_exists)
        return context.ill_formed(at, "namespace.udecl",
                                  "'using_if_exists' attribute cannot be "
                                  "applied to an inheriting constructor");
    if (named->dependent) {
        kept.qualifier = *named->dependent;
        if (conversion)
            kept.qualifier =
                converting_qualifier(kept.qualifier, name, *converts_to);
        if (pack)
            kept.qualifier = context.pack_expansion(kept.qualifier);
        context.member_accessed(context.declare_base_using(at, name, kept),
                                access.access, access.written);
        return done;
    }
    kept.qualifier = Type::of_class(*base);
    /* (a class template's own dependent bases may have it as theirs: each
       specialization asks, [temp.res]/8) */
    if (of.dependent_base_count() && !of.derives_from(*base) && !conversion &&
        !pack) {
        context.member_accessed(context.declare_base_using(at, name, kept),
                                access.access, access.written);
        return done;
    }
    kept.resolved = true;
    if (conversion && (of.is_pattern() || converts_to->is_dependent()))
        kept.qualifier =
            converting_qualifier(kept.qualifier, name, *converts_to);
    /* (a class template's own dependent bases may have it as theirs) */
    if (of.dependent_base_count() && !of.derives_from(*base))
        return context.not_yet(nested, "namespace.udecl",
                               "a using-declarator of a class that is no base "
                               "of the class template");
    if (Checked checked = is_base(context, qualifier_at, of, *base); !checked)
        return checked;
    if (kept.constructors) {
        if (Checked checked = is_direct_base(context, at, of, *base); !checked)
            return checked;
        context.member_accessed(context.declare_base_using(at, name, kept),
                                access.access, access.written);
        return done;
    }
    /* [class.mem]/5: "A member shall not be declared twice in the
       member-specification" (clang's words, of the same qualifier) */
    LookupResult here = context.declarations_here(name);
    for (auto it = here.begin(); it != here.end(); ++it)
        if (it.entry().is_using() && (*it).scope() == base->members() &&
            !conversion && !(*it).as_enumerator())
            return context.ill_formed(at, "class.mem",
                                      "redeclaration of using declaration");
    /* (of a dependent type, introduced at instantiation alone) */
    if (!conversion || !converts_to->is_dependent())
        if (Checked introduced = introduce_members(
                at, *base, name, typename_, access, converts_to, if_exists);
            !introduced)
            return introduced;
    /* (an enumerator's is made again from its own record) */
    if (of.is_pattern() && !names_enumerator(*base, name, at))
        context.member_accessed(context.declare_base_using(at, name, kept),
                                access.access, access.written);
    return done;
}

bool UsingRules::names_enumerator(Class base, Name name, Location at)
{
    auto found = MemberLookupRules(context).introduced(base, name, at);
    if (!found)
        return false;
    auto first = found->found.first();
    return first && first->as_enumerator();
}

/* [namespace.udecl]/19: the class's member is the enumerator, with this
   declaration's access */
Checked
UsingRules::member_enumerator_declarator(Location at, Enumerator e,
                                         Optional<DeclarationIndex> qualifier,
                                         MemberAccessGiven access)
{
    Declaration of = *context.scope().owner();
    /* (a specialization's is another enumerator: not mapped to it) */
    if (of.as_class()->is_pattern() && Declaration(e).scope().is_templated())
        return context.not_yet(at, "namespace.udecl",
                               "a using-declaration in a class template of "
                               "an enumerator of a template");
    if (!record_member_enumerator_using({.of = of.index(),
                                         .qualifier = qualifier,
                                         .enumerator = Declaration(e).index(),
                                         .at = at,
                                         .access = access.access,
                                         .access_written = access.written}))
        return context.ill_formed(at, "namespace.udecl",
                                  "redeclaration of using declaration");
    return enumerator_used(e, at, access);
}

/* a using-declarator of a conversion function kept for instantiation:
   `qualifier`::operator `to` as a DependentName type */
Type UsingRules::converting_qualifier(Type qualifier, Name name, Type to)
{
    std::array converted{TemplateArgument::of_type(to)};
    TemplateArgument list =
        Specializations(context).pack({converted.data(), converted.size()});
    return context.dependent_name_type(qualifier, name,
                                       context.elements(list).index());
}

Checked UsingRules::instantiated_using(Class made, Declaration member,
                                       Type qualifier,
                                       Optional<Type> converts_to)
{
    BaseUsing using_ = *member.as_base_using();
    Location at = member.where();
    MemberAccessGiven access{.access = member.member_access(),
                             .written = member.access_written()};
    /* (a member class template's class template instantiated: dependent on
       the member's own parameters still) */
    if (qualifier.is_dependent() ||
        (converts_to && converts_to->is_dependent())) {
        using_.qualifier = qualifier;
        if (converts_to)
            using_.qualifier =
                converting_qualifier(qualifier, member.name(), *converts_to);
        context.member_accessed(
            context.declare_base_using(at, member.name(), using_),
            access.access, access.written);
        return done;
    }
    /* [namespace.udecl]/3: an enumerator's qualifier need be no base */
    Optional<QualifiedRegion> region;
    if (auto e = qualifier.as_enumeration())
        region = QualifiedRegion::of_enumeration(*e);
    if (auto c = qualifier.as_class();
        c && !using_.constructors && !made.derives_from(*c))
        region = QualifiedRegion::of_class(*c);
    if (region) {
        auto found =
            QualifiedNameRules(context).lookup(*region, member.name(), at);
        if (!found)
            return found.failure();
        if (auto first = found->first(); first && first->as_enumerator())
            return member_enumerator_declarator(
                at, *first->as_enumerator(), region->owner()->index(), access);
        /* [temp.inst]/3: an opaque one, declared and never defined */
        if (auto e = qualifier.as_enumeration()) {
            if (e->enumerators().begin() == e->enumerators().end())
                return context.ill_formed(
                    at, "temp.inst",
                    "implicit instantiation of undefined member '{}'",
                    qualifier);
            return context.ill_formed(at, "namespace.udecl",
                                      "no member named '{}' in '{}'",
                                      member.name(), qualifier);
        }
    }
    if (!qualifier.as_class())
        return context.ill_formed(at, "namespace.udecl", "'{}' is not a class",
                                  qualifier);
    Class base = *qualifier.as_class();
    if (Checked checked = is_base(context, at, made, base); !checked)
        return checked;
    if (!using_.constructors)
        return introduce_members(at, base, member.name(), using_.typename_,
                                 access, converts_to, using_.if_exists);
    if (Checked checked = is_direct_base(context, at, made, base); !checked)
        return checked;
    using_.qualifier = Type::of_class(base);
    using_.resolved = true;
    context.member_accessed(
        context.declare_base_using(at, member.name(), using_), access.access,
        access.written);
    return done;
}

Checked UsingRules::introduce_members(Location at, Class base, Name name,
                                      bool typename_, MemberAccessGiven access,
                                      Optional<Type> conversion, bool if_exists)
{
    LookupResult found;
    Optional<Declaration> hidden_type;
    if (conversion) {
        auto one =
            ExpressionRules(context).conversion_lookup(at, base, *conversion);
        if (!one)
            return one.failure();
        found = *one;
    } else {
        auto looked_up = MemberLookupRules(context).introduced(base, name, at);
        if (!looked_up)
            return looked_up.failure();
        found = looked_up->found;
        /* [basic.scope.hiding]/2: a class or enumeration that a member of
           its name hides is introduced with it */
        if (looked_up->in && !found.is_injected())
            hidden_type = looked_up->in->members().class_or_enumeration(name);
    }
    if (found.empty() && if_exists) {
        auto unresolved = unresolved_introduced(at, name);
        if (!unresolved)
            return unresolved.failure();
        if (*unresolved)
            context.member_accessed(**unresolved, access.access,
                                    access.written);
        return done;
    }
    if (found.empty())
        return context.ill_formed(at, "namespace.udecl",
                                  "no member named '{}' in '{}'", name,
                                  Declaration(base));
    for (Declaration target : found) {
        if (auto dependent = target.as_base_using()) {
            /* (a base in the template that introduces it itself) */
            BaseUsing kept{.qualifier = Type::of_class(base),
                           .typename_ = dependent->typename_,
                           .if_exists = dependent->if_exists};
            context.member_accessed(context.declare_base_using(at, name, kept),
                                    access.access, access.written);
            return done;
        }
        bool type = target.as_class() || target.as_enumeration() ||
                    target.as_type_alias();
        auto enumerator = target.as_enumerator();
        if (typename_ && !type) {
            Failed failed = context.ill_formed(
                at, "namespace.udecl", "'typename' keyword used on a non-type");
            context.note(target.where(), "target of using declaration");
            return failed;
        }
        /* [namespace.udecl]/17: "all members of the set of introduced
           declarations shall be accessible" */
        if (Checked checked = AccessRules(context).nameable(at, target, base);
            !checked)
            return checked;
        if (enumerator) {
            if (Checked used = member_enumerator_declarator(
                    at, *enumerator, Declaration(base).index(), access);
                !used)
                return used;
            continue;
        }
        /* /14: a function the class declares hides the base's */
        bool hidden = false;
        LookupResult own = context.declarations_here(name);
        for (auto it = own.begin(); it != own.end(); ++it) {
            if (it.entry().is_using())
                continue;
            auto f = target.as_function();
            auto declared = (*it).as_function();
            /* ([class.conv.fct]/1: of the same type) */
            bool same_type =
                !name.is_conversion() ||
                (f && declared &&
                 f->declared_return_type() == declared->declared_return_type());
            hidden = hidden || (f && declared && same_type &&
                                f->parameters() == declared->parameters());
            auto t = target.as_template();
            auto own_template = (*it).as_template();
            if (!t || !own_template ||
                t->templated() != DeclarationKind::Function ||
                own_template->templated() != DeclarationKind::Function)
                continue;
            Equivalence same =
                TemplateRules(context).equivalent(*t, *own_template, false);
            if (same == Equivalence::Unknown)
                return context.not_yet(at, "temp.over.link",
                                       "a using-declaration of a function "
                                       "template whose signature has this "
                                       "dependent expression");
            hidden = hidden || same == Equivalence::Same;
        }
        if (hidden)
            continue;
        auto introduced = introduce(at, target);
        if (!introduced)
            return introduced.failure();
        if (*introduced)
            context.member_accessed(**introduced, access.access,
                                    access.written);
        if (hidden_type && *hidden_type == target)
            hidden_type = none_value;
    }
    if (!hidden_type)
        return done;
    if (Checked checked = AccessRules(context).nameable(at, *hidden_type, base);
        !checked)
        return checked;
    auto introduced = introduce(at, *hidden_type);
    if (!introduced)
        return introduced.failure();
    if (*introduced)
        context.member_accessed(**introduced, access.access, access.written);
    return done;
}

Checked UsingRules::hide_equivalent_templates(Location at, Template t)
{
    if (t.templated() != DeclarationKind::Function)
        return done;
    LookupResult here = context.declarations_here(Declaration(t).name());
    for (auto it = here.begin(); it != here.end(); ++it) {
        auto other = (*it).as_template();
        if (!it.entry().is_using() || !other ||
            other->templated() != DeclarationKind::Function)
            continue;
        Equivalence same = TemplateRules(context).equivalent(*other, t, false);
        if (same == Equivalence::Unknown)
            return context.not_yet(at, "temp.over.link",
                                   "a function template whose signature has "
                                   "this dependent expression, beside a "
                                   "using-declaration's");
        if (same == Equivalence::Same)
            context.hide_using(it.entry().introduction());
    }
    return done;
}

} // namespace cplusplus::sema2
