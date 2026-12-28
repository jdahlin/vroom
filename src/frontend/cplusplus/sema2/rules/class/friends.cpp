/*
 * friends.cpp: [class.friend] Friends: a class's friend declarations of
 * classes and functions, and [namespace.memdef]/3's functions a friend
 * declaration first declares.
 */
#include "deferred-members.h"
#include "classes.h"
#include "conversion-functions.h"
#include "friends.h"
#include "local-class.h"
#include "../template/constraint-expressions.h"
#include "../template/specializations.h"
#include "../template/unexpanded-packs.h"
#include "../basic/linkage.h"
#include "../basic/allocation-functions.h"
#include "../declaration/declarations.h"
#include "../basic/name-lookup.h"
#include "access.h"
#include "special-members.h"
#include "../../context/exception-specification.h"
#include "../basic/qualified-lookup.h"
#include "../template/templates.h"
#include "../../context/unexpanded.h"
#include "../declaration/functions.h"
#include "../declaration/operator-function.h"

namespace cplusplus::sema2
{

/* [dcl.constexpr]/1: "all its declarations shall contain the same
   specifier"; [impl.clang] the friend declaration of a function template's
   specialization that nothing declared explicitly gives it its own, as an
   explicit specialization does; one of a consteval template stays an
   immediate function */
static Checked declared_constexpr(Context &context, Location at,
                                  Function befriended, ConstexprKind written)
{
    if (!befriended.specialization() ||
        befriended.explicitly() != Explicitly::No)
        return same_constexpr(context, at, befriended, written);
    if (befriended.constexpr_kind() != ConstexprKind::Consteval)
        befriended.declare_constexpr(context, written);
    return done;
}

/* [namespace.memdef]/3: "the innermost enclosing namespace" of the class
   being defined; [class.friend]/11: of a local class, "the innermost
   enclosing non-class scope" */
static Scope befriended_scope(Scope region)
{
    while (region.kind() != ScopeKind::Namespace && !region.is_block())
        region = *region.enclosing();
    return region;
}

static const char *storage_class_spelling(StorageClass kind)
{
    switch (kind) {
    case StorageClass::Static:
        return "static";
    case StorageClass::Extern:
        return "extern";
    case StorageClass::Mutable:
        return "mutable";
    case StorageClass::None:
        break;
    }
    return "";
}

static bool defines_no_default(Context &context,
                               const DeclaratorMeaning &meaning);

void FriendRules::befriend_type(SyntaxElement written, Type type)
{
    Class befriending = *context.scope().owner()->as_class();
    if (!expanded(context, type, context.location(written),
                  "friend declaration"))
        return;
    if (auto friend_class = type.as_class())
        context.befriend(befriending, *friend_class);
    /* (a specialization's friend is known only with its arguments) */
    else if (type.is_dependent())
        context.keep_friend(context.location(written), {.type = type}, {});
}

/* [ext:clang_later_edition_features] C++26's friend A, Ts...;: each type as
   in a declaration of its own, a pack's each element */
void FriendRules::friend_types(ClangFriendTypeDeclaration written)
{
    ScratchFrame<syntax::FriendTypeSpecifier> types(context.scratch);
    syntax::friend_type_specifiers(written, &types);
    SyntaxElement extension = types[0].ellipsis;
    if (!extension)
        extension = types[1].specifiers;
    if (!context.has(LanguageFeature::VariadicFriends))
        context.extension_warning(
            context.location(extension), "c++26-extensions",
            "variadic 'friend' declarations are a C++2c extension");
    SyntaxElement friend_;
    for (syntax::FriendTypeSpecifier one : types) {
        DeclSpecifiers flags;
        flags.friend_ = friend_;
        auto type = rules.decl_specifier_seq(one.specifiers, false, flags,
                                             {.deferred = place.deferred});
        friend_ = flags.friend_;
        if (!type)
            continue;
        if (!one.ellipsis) {
            befriend_type(one.specifiers, *type);
            continue;
        }
        if (!has_unexpanded_pack(context, *type)) {
            context.ill_formed(one.ellipsis, "temp.variadic",
                               "pack expansion does not contain any "
                               "unexpanded parameter packs");
            continue;
        }
        befriend_type(one.specifiers, context.pack_expansion(*type));
    }
}

/* [impl.clang] (CWG2917): ... of a template */
void FriendRules::templated_friend_types(
    ClangFriendTypeDeclaration written,
    const ScratchFrame<TemplateParameter> &own)
{
    ScratchFrame<syntax::FriendTypeSpecifier> types(context.scratch);
    syntax::friend_type_specifiers(written, &types);
    if (types.size() > 1) {
        context.ill_formed(types[1].specifiers, "temp.friend",
                           "a friend declaration that befriends a template "
                           "must contain exactly one type-specifier");
        return;
    }
    DeclSpecifiers flags;
    auto type = rules.decl_specifier_seq(types[0].specifiers, false, flags,
                                         {.deferred = place.deferred});
    if (!type)
        return;
    UnexpandedPacks named;
    unexpanded_packs(context, *type, named);
    for (UnexpandedPack pack : named)
        for (TemplateParameter parameter : own)
            if (pack.parameter && *pack.parameter == parameter.position &&
                parameter.name) {
                context.ill_formed(types[0].ellipsis, "temp.friend",
                                   "friend declaration expands pack '{}' that "
                                   "is declared it its own template "
                                   "parameter list",
                                   *parameter.name);
                return;
            }
    context.not_yet(written, "temp.friend",
                    "a friend template that is a pack expansion");
}

/* [class.friend]/3: "friend elaborated-type-specifier ; friend
   simple-type-specifier ; friend typename-specifier ;": friend first, and
   no cv-qualifier beside the type (clang's words) */
static bool only_friend(Context &context, syntax::MemberSimpleDeclaration of,
                        const DeclSpecifiers &flags)
{
    bool first = true;
    Failures failed;
    for (SyntaxElement specifier :
         syntax::decl_specifiers(of.decl_specifier_seq())) {
        StandardKeyword keyword = specifier.keyword();
        if (keyword == StandardKeyword::Friend && !first)
            failed.add(context.ill_formed(flags.friend_, "class.friend",
                                          "'friend' must appear first in a "
                                          "non-function declaration"));
        first = false;
        if (keyword == StandardKeyword::Const)
            failed.add(context.ill_formed(specifier, "class.friend",
                                          "'{}' is invalid in friend "
                                          "declarations",
                                          "const"));
        if (keyword == StandardKeyword::Volatile)
            failed.add(context.ill_formed(specifier, "class.friend",
                                          "'{}' is invalid in friend "
                                          "declarations",
                                          "volatile"));
    }
    return !failed;
}

/* [class.friend]/3: "If the type specifier in a friend declaration
   designates a (possibly cv-qualified) class type, that class is declared
   as a friend; otherwise, the friend declaration is ignored"; /8: "No
   storage-class-specifier shall appear in the decl-specifier-seq of a
   friend declaration" (clang: of a function, virtual neither) */
void FriendRules::friend_declaration(
    syntax::MemberSimpleDeclaration written, Type type,
    const DeclSpecifiers &flags, const ScratchFrame<SyntaxElement> &declarators)
{
    Class befriending = *context.scope().owner()->as_class();
    if (flags.storage.kind != StorageClass::None) {
        context.ill_formed(flags.storage.at, "class.friend",
                           "'{}' is invalid in friend declarations",
                           storage_class_spelling(flags.storage.kind));
        return;
    }
    if (!rules.not_constinit(flags))
        return;
    bool of_type = !flags.typeless;
    for (SyntaxElement member : declarators)
        of_type = of_type || syntax::qualified_or_template_declarator_id(
                                 syntax::declarator_of_gnu(member));
    if (!flags.explicit_ && !of_type && !flags.virtual_) {
        context.ill_formed(flags.friend_, "dcl.type",
                           "a type specifier is required for all "
                           "declarations");
        return;
    }
    if (flags.explicit_) {
        context.ill_formed(flags.explicit_, "class.friend",
                           "'explicit' is invalid in friend declarations");
        return;
    }
    if (flags.virtual_) {
        context.ill_formed(flags.virtual_, "class.friend",
                           "'virtual' is invalid in friend declarations");
        return;
    }
    if (declarators.empty()) {
        if (!only_friend(context, written, flags))
            return;
        befriend_type(written, type);
        return;
    }
    for (SyntaxElement member : declarators) {
        if (!member.is_token() &&
            MemberDeclaratorWithParts::accepts(member.kind())) {
            context.not_yet(member, "class.friend",
                            "a friend declarator with an initializer, "
                            "virt-specifier or attribute");
            continue;
        }
        if (SyntaxElement id = syntax::qualified_or_template_declarator_id(
                syntax::declarator_of_gnu(member))) {
            friend_member(member, id, type, flags);
            continue;
        }
        SyntaxElement gnu = syntax::gnu_declarator(member);
        auto meaning = rules.declarator(syntax::declarator_of_gnu(member), type,
                                        {.of = DeclaratorOf::Friend,
                                         .specifiers = flags.written,
                                         .deferred = place.deferred});
        if (!meaning)
            continue;
        meaning = entity_attributes(context, {}, flags.effects, gnu, *meaning,
                                    AttributeSubject::Declared);
        if (!meaning)
            continue;
        /* [class.friend]/1: "A friend of a class is a function or class" */
        if (!meaning->function) {
            context.ill_formed(meaning->id, "class.friend",
                               "friends can only be classes or functions");
            continue;
        }
        auto befriended = friend_function(*meaning, befriending, flags);
        /* (reported, and the function declared for argument-dependent lookup
           to find) */
        if (befriended && befriended->where() == context.location(meaning->id))
            (void)defines_no_default(context, *meaning);
        if (befriended && flags.inline_)
            Function(*befriended).mark_inline(context);
        if (befriended)
            Function(*befriended)
                .add_symbol_attributes(context, meaning->effects.symbol);
    }
}

static bool has_default(ParameterList parameters)
{
    bool found = false;
    for (Parameter p : parameters)
        found = found || p.has_default;
    return found;
}

/* [dcl.fct.default]/4: "If a friend declaration specifies a default
   argument expression, that declaration shall be a definition" (this one is
   not) */
static bool defines_no_default(Context &context,
                               const DeclaratorMeaning &meaning)
{
    if (!has_default(context.parameter_list(meaning.parameters)))
        return true;
    context.ill_formed(meaning.id, "dcl.fct.default",
                       "friend declaration specifying a default argument must "
                       "be a definition");
    return false;
}

/* ... "and shall be the only declaration of the function or function
   template in the translation unit": `earlier`, which a friend declaration
   of `parameters` declares again, or a later declaration (clang's words) */
Checked FriendRules::only_friend_declaration(SyntaxElement id, Function earlier,
                                             ParameterList parameters)
{
    if (!has_default(parameters) &&
        !(Declaration(earlier).is_hidden() && earlier.is_defined() &&
          has_default(earlier.parameters())))
        return done;
    Failed failed =
        context.ill_formed(id, "dcl.fct.default",
                           "friend declaration specifying a default argument "
                           "must be the only declaration");
    context.note(earlier.where(), "previous declaration is here");
    return failed;
}

/* [dcl.meaning]/1, in clang's words (`context.scope()`: the region named) */
Failed FriendRules::unmatched_friend(SyntaxElement id, Name name)
{
    if (Checked decided = decided_in_inline_set(context, id, name); !decided)
        return decided.failure();
    DiagnosticText written;
    context.format(written, "{}", name);
    if (ConversionFunctionId conversion = syntax::conversion_declarator_id(id))
        if (auto type =
                ConversionFunctionRules(rules).conversion_type(conversion))
            context.format(written, " {}", *type);
    auto owner = context.scope().owner();
    if (!owner)
        return context.ill_formed(id, "dcl.meaning",
                                  "friend declaration of '{}' does not match "
                                  "any declaration in the global namespace",
                                  written.text());
    if (owner->as_class())
        return context.ill_formed(id, "dcl.meaning",
                                  "friend declaration of '{}' does not match "
                                  "any declaration in '{}'",
                                  written.text(), *owner);
    return context.ill_formed(id, "dcl.meaning",
                              "friend declaration of '{}' does not match any "
                              "declaration in namespace '{}'",
                              written.text(), *owner);
}

/* [class.friend]/5, [temp.friend]/1: a friend named by a qualified-id or a
   template-id: the function of the class or namespace, or the specialization
   of its function template, the declaration matches; [dcl.meaning]/1:
   declared before.  In a class template, one the template's arguments decide
   is kept for each specialization (instantiated_friend) */
void FriendRules::friend_member(SyntaxElement written, SyntaxElement id,
                                Type type, const DeclSpecifiers &flags)
{
    Class befriending = *context.scope().owner()->as_class();
    bool in_template = befriending.is_pattern();
    DeferredAccessCheck access(context);
    Analysed<Scope> region = befriended_scope(context.scope());
    bool of_region = QualifiedId::accepts(id.kind());
    Optional<Type> dependent_class;
    if (of_region && in_template) {
        auto named =
            qualifier(context, QualifiedId(id).nested_name_specifier(), true);
        if (!named)
            return;
        dependent_class = named->dependent;
    }
    if (of_region && !dependent_class)
        region = rules.declarator_qualifier(
            QualifiedId(id), DeclarationRules::QualifiedOf::Friend);
    if (!region)
        return;
    /* (the current instantiation's members are each specialization's) */
    if (auto owner = region->owner(); of_region && !dependent_class && owner)
        if (auto of = owner->as_class(); of && of->is_pattern())
            dependent_class = Type::of_class(*of);
    SyntaxElement gnu = syntax::gnu_declarator(written);
    auto meaning = [&] {
        /* (an unqualified one's names are those of the class) */
        Context::FriendDeclarator names{.granting = context.scope(),
                                        .region = context.scope()};
        if (of_region)
            names.region = *region;
        Restore<Optional<Context::FriendDeclarator>> friend_(
            context.friend_declarator, names);
        return rules.declarator(syntax::declarator_of_gnu(written), type,
                                {.qualified = of_region,
                                 .specifiers = flags.written,
                                 .deferred = place.deferred});
    }();
    access.collected();
    if (meaning)
        meaning = entity_attributes(context, {}, flags.effects, gnu, *meaning,
                                    AttributeSubject::Declared);
    if (!meaning)
        return;
    if (!meaning->function) {
        context.ill_formed(meaning->id, "class.friend",
                           "friends can only be classes or functions");
        return;
    }
    if (!defines_no_default(context, *meaning)) {
        context.drop_parameters(meaning->parameters);
        return;
    }
    ParameterList parameters = context.parameter_list(meaning->parameters);
    /* (the injected-class-name is each specialization's too) */
    bool dependent = static_cast<bool>(dependent_class);
    if (in_template) {
        dependent = dependent || meaning->type.is_instantiation_dependent();
        for (Parameter p : parameters)
            dependent = dependent || p.type.is_instantiation_dependent();
    }
    OwnedArray<TemplateArgument> given;
    if (in_template && syntax::is_template_id(meaning->id)) {
        if (Checked converted = friend_arguments(
                *meaning, *region, dependent_class.has_value(), given);
            !converted) {
            context.drop_parameters(meaning->parameters);
            return;
        }
        for (TemplateArgument argument : given)
            dependent = dependent || context.is_dependent(argument);
    }
    if (dependent) {
        /* (what the pattern names that its class may not is not checked
           again for a specialization) */
        if (!access.empty()) {
            access.waived();
            context.drop_parameters(meaning->parameters);
            context.not_yet(id, "class.friend",
                            "a dependent friend declaration naming an "
                            "inaccessible member");
            return;
        }
        DependentFriend kept{.pattern = context.friend_pattern(
                                 *region, context.location(meaning->id),
                                 rules.declared_name(*meaning), meaning->type,
                                 meaning->parameters, flags.constexpr_.kind),
                             .qualifier = dependent_class,
                             .region = *region,
                             .qualified = of_region,
                             .written_token = meaning->id.is_token(),
                             .inline_ = static_cast<bool>(flags.inline_)};
        if (meaning->id.is_token())
            kept.written = meaning->id.token().index();
        else
            kept.written = meaning->id.index().index();
        kept.pattern->add_symbol_attributes(context, meaning->effects.symbol);
        context.keep_friend(context.location(id), kept,
                            {given.data(), given.size()});
        return;
    }
    if (!syntax::is_template_id(meaning->id)) {
        EnteredScope in(context, *region);
        if (!rules.names_typeless(flags.typeless, *meaning)) {
            context.drop_parameters(meaning->parameters);
            (void)rules.no_constructor(*meaning);
            return;
        }
    }
    auto chosen = [&] {
        DeclaratorMeaning granted = *meaning;
        granted.place.arguments_in = context.scope();
        return befriend_named(befriending, *region, of_region, granted, id,
                              none_value);
    }();
    context.drop_parameters(meaning->parameters);
    if (!chosen)
        return;
    SyntaxElement destroyed =
        syntax::destructor_declarator_id(meaning->id).identifier();
    auto owner = region->owner();
    if (!*chosen && destroyed && owner &&
        context.name(destroyed) != owner->name()) {
        context.ill_formed(id, "class.dtor",
                           "expected the class name after '~' to name the "
                           "enclosing class");
        return;
    }
    if (!*chosen) {
        if (!befriends_implicit_member(id, *meaning, *region,
                                       flags.constexpr_.kind))
            (void)unmatched(id, *meaning, *region);
        return;
    }
    Function befriended = **chosen;
    if (Checked same = declared_constexpr(context, context.location(id),
                                          befriended, flags.constexpr_.kind);
        !same)
        return;
    if (!AccessRules(context).befriended(context.location(meaning->id),
                                         befriended))
        return;
    if (of_region)
        context.used_by.region = *region;
    context.used_by.entity = befriended;
    if (flags.inline_)
        befriended.mark_inline(context);
    befriended.add_symbol_attributes(context, meaning->effects.symbol);
}

/* [class.default.ctor]/1, [class.dtor]/2: the implicitly declared default
   constructor or destructor of the class of `region`, no function of the model: it names nothing that being a
   friend lets it name */
bool FriendRules::befriends_implicit_member(SyntaxElement id,
                                            const DeclaratorMeaning &meaning,
                                            Scope region, ConstexprKind written)
{
    auto owner = region.owner();
    if (syntax::destructor_declarator_id(meaning.id) && owner)
        if (auto of = owner->as_class();
            of && of->is_defined() && !of->destructor()) {
            if (written == ConstexprKind::None &&
                of->has_constexpr_destructor())
                context.ill_formed(id, "dcl.constexpr",
                                   "non-constexpr declaration of '~{}' follows "
                                   "constexpr declaration",
                                   owner->name());
            return true;
        }
    if (!meaning.names_constructor || meaning.parameters.count ||
        meaning.parameters.variadic || !owner || !owner->as_class())
        return false;
    Class of = *owner->as_class();
    if (!of.is_defined() || !of.default_constructor_is_implicit())
        return false;
    if (written == ConstexprKind::None &&
        of.has_constexpr_default_constructor()) {
        context.ill_formed(id, "dcl.constexpr",
                           "non-constexpr declaration of '{}' follows "
                           "constexpr declaration",
                           owner->name());
        return true;
    }
    if (written == ConstexprKind::Constexpr &&
        !of.has_constexpr_default_constructor()) {
        context.ill_formed(id, "dcl.constexpr",
                           "constexpr declaration of '{}' follows "
                           "non-constexpr declaration",
                           owner->name());
        return true;
    }
    /* [except.spec]/3: the declarations' exception specifications are
       compatible */
    if (context.parameter_list(meaning.parameters).non_throwing() ==
        default_construction_throws(of))
        context.ill_formed(id, "except.spec",
                           "exception specification in declaration does not "
                           "match previous declaration");
    return true;
}

Failed FriendRules::unmatched(SyntaxElement id,
                              const DeclaratorMeaning &meaning, Scope region)
{
    EnteredScope in(context, region);
    SyntaxElement name = meaning.id;
    if (syntax::is_template_id(name))
        name = syntax::unqualified_name(name).name;
    return unmatched_friend(id, rules.declared_name(meaning, name));
}

/* [temp.arg.explicit]/3: whether `count` explicit arguments may be a function
   template's, one with fewer parameters being no candidate, and whether each
   is a type parameter's, so that another such template converts them alike */
struct ExplicitArgumentsTaken {
    bool may = false;
    bool types = true;
};
static ExplicitArgumentsTaken takes_arguments(Template of, uint32_t count)
{
    ExplicitArgumentsTaken taken{.may = of.parameter_count() >= count};
    uint32_t i = 0;
    for (TemplateParameter p : of.parameters()) {
        if (i++ == count)
            break;
        if (p.pack)
            return {.may = true, .types = false};
        taken.types = taken.types && p.kind == TemplateParameterKind::Type;
    }
    return taken;
}

/* the explicit arguments of a friend's template-id in a class template,
   converted for the parameters of the function templates of its name that
   take as many (one, or several that take the same) */
Checked FriendRules::friend_arguments(const DeclaratorMeaning &meaning,
                                      Scope region, bool dependent_class,
                                      OwnedArray<TemplateArgument> &given)
{
    syntax::UnqualifiedName id = syntax::unqualified_name(meaning.id);
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (id.arguments)
        template_argument_items(id.arguments, &items);
    if (items.empty())
        return done;
    Optional<Template> of;
    bool same = true;
    bool types = true;
    if (!dependent_class) {
        EnteredScope in(context, region);
        auto found = NameLookup(context).unqualified(
            rules.declared_name(meaning, id.name), id.name);
        if (!found)
            return found.failure();
        for (Declaration d : *found)
            if (auto t = d.as_template();
                t && t->templated() == DeclarationKind::Function) {
                ExplicitArgumentsTaken taken =
                    takes_arguments(*t, items.size());
                if (!taken.may)
                    continue;
                same = same && (!of || (types && taken.types));
                types = taken.types;
                of = t;
            }
    }
    if (!of || !same)
        return context.not_yet(meaning.id, "temp.friend",
                               "a friend template-id with arguments of more "
                               "than one template or of a dependent class");
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    if (Checked converted = SpecializationRules(rules).specialized_arguments(
            *of, items, meaning.id, &arguments, true);
        !converted)
        return converted;
    for (TemplateArgument argument : arguments)
        given.append(argument);
    return done;
}

static bool has_dependent_type(ParameterList parameters)
{
    return std::ranges::any_of(parameters, [](Parameter parameter) {
        return parameter.type.is_dependent();
    });
}

/* what `target` has of the name `name` lets a friend declaration of a
   function declare or redeclare it there: [basic.scope.declarative]/4, and
   no function of another namespace [impl.clang] */
static Checked own_function(Context &context, SyntaxElement id, Scope target,
                            Name name, ParameterList parameters)
{
    LookupResult here = context.declared_in(target, name);
    for (auto entry = here.begin(); entry != here.end(); ++entry) {
        Declaration previous = *entry;
        auto function = previous.as_function();
        if (function && entry.entry().is_using() &&
            function->parameters() == parameters &&
            !function->has_c_language_linkage()) {
            Failed failed =
                context.ill_formed(id, "class.friend",
                                   "cannot befriend target of using "
                                   "declaration");
            context.note(previous.where(), "target of using declaration");
            context.note(entry.entry().introduction().where(),
                         "using declaration");
            return failed;
        }
        if (function || previous.as_template() || previous.as_class() ||
            previous.as_enumeration() || entry.entry().is_block_declaration())
            continue;
        Failed failed = context.ill_formed(
            id, "basic.scope.declarative",
            "redefinition of '{}' as different kind of symbol", name);
        context.note(previous.where(), "previous definition is here");
        return failed;
    }
    return done;
}

/* ... the function `meaning` names in `region` made a friend (none: it
   names no function); `id`, the declarator-id as written, and `given`, a
   template-id's arguments made for a specialization */
Analysed<Optional<Function>>
FriendRules::befriend_named(Class befriending, Scope region, bool of_region,
                            const DeclaratorMeaning &meaning, SyntaxElement id,
                            Optional<CheckedSpan<const TemplateArgument>> given)
{
    ParameterList parameters = context.parameter_list(meaning.parameters);
    EnteredScope in(context, region);
    SyntaxElement name = meaning.id;
    Optional<Function> chosen;
    /* [temp.friend]/1: "if the name of the friend is a qualified-id and a
       matching non-template function is found in the specified class or
       namespace, the friend declaration refers to that function" */
    if (!syntax::is_template_id(name)) {
        /* [class.friend]/7: a constructor or destructor, too */
        /* (T::~T() of a template parameter T: the class's own name is not
           the one written) */
        auto owner = region.owner();
        SyntaxElement class_name = name;
        DestructorTypeId destructor = syntax::destructor_declarator_id(name);
        if (destructor)
            class_name = destructor.identifier();
        if (destructor && owner && context.name(class_name) != owner->name())
            return Optional<Function>();
        if (meaning.names_constructor && owner &&
            context.name(class_name) != owner->name())
            return context.not_yet(id, "class.friend",
                                   "a friend constructor of a class not "
                                   "named by its own name");
        /* [special]/1: implicitly declared, now that they are named */
        if (meaning.names_constructor && owner->as_class() &&
            owner->as_class()->is_defined())
            SpecialMemberRules(context).declare_copies(*owner->as_class());
        Analysed<LookupResult> found =
            context.declared_in(region, rules.declared_name(meaning));
        if (found->empty() && !meaning.names_constructor &&
            !context.name(name).is_destructor())
            found = NameLookup(context).in_scope(
                region, rules.declared_name(meaning), context.location(id));
        if (!found)
            return found.failure();
        if (of_region && !(owner && owner->as_class()))
            if (Checked own =
                    own_function(context, id, region,
                                 rules.declared_name(meaning), parameters);
                !own)
                return own.failure();
        for (Declaration d : *found)
            if (auto f = d.as_function(); f && f->parameters() == parameters &&
                                          f->return_type() == meaning.type)
                chosen = f;
    }
    /* (a destructor without one has the declared one's, [except.spec]/8) */
    if (chosen &&
        (!chosen->name().is_destructor() || parameters.noexcept_written()))
        if (Checked same =
                FunctionRules(rules, place.deferred)
                    .same_exception_specification(name, *chosen, parameters);
            !same)
            return same.failure();
    if (!chosen) {
        /* ([impl.clang] CWG386: a template-id names a template of a namespace
           around the friend declaration, not one that a using-declaration or
           using-directive names there) */
        Optional<Scope> of_namespace;
        if (syntax::is_template_id(name) && !given) {
            Name written = rules.declared_name(
                meaning, syntax::unqualified_name(name).name);
            for (Optional<Scope> at = region; at; at = at->enclosing()) {
                if (at->kind() != ScopeKind::Namespace)
                    continue;
                if (!of_namespace)
                    of_namespace = at;
                if (context.declared_in(*at, written).empty())
                    continue;
                of_namespace = at;
                break;
            }
            if (region.kind() == ScopeKind::Class && of_region)
                of_namespace = none_value;
        }
        auto named = SpecializationRules(rules).named_specialization(
            meaning, none_value, of_namespace, given, befriending);
        if (!named)
            return named.failure();
        if (named->matches == 1)
            chosen = named->chosen;
    }
    if (chosen)
        context.befriend(befriending, *chosen);
    return chosen;
}

/* [temp.inst]/3: the friend declaration `member` of a class template, with
   the arguments of its specialization `made` */
Checked FriendRules::instantiated_friend(Substitution &substitution, Class made,
                                         Declaration member)
{
    DependentFriend kept = *member.as_dependent_friend();
    Location at = member.where();
    if (kept.type) {
        Restore<bool> of_class(substitution.names_class, true);
        OwnedArray<Type> types;
        auto valid =
            TemplateRules(context).expanded(substitution, *kept.type, types);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return context.ill_formed(at, "temp.inst",
                                      "a friend's type invalid with the "
                                      "template's arguments");
        /* [class.friend]/3: "otherwise, the friend declaration is
           ignored" */
        for (Type type : types)
            if (auto friend_class = type.as_class())
                context.befriend(made, *friend_class);
        return done;
    }
    Scope region = *kept.region;
    if (kept.qualifier) {
        auto qualifier = substitution.type(*kept.qualifier);
        if (!qualifier)
            return qualifier.failure();
        Optional<Class> of;
        if (*qualifier)
            of = (**qualifier).as_class();
        if (!of)
            return context.ill_formed(at, "temp.inst",
                                      "a friend's qualifier that names no "
                                      "class with the template's arguments");
        if (Checked complete = TemplateRules(context).complete(*of); !complete)
            return complete;
        if (!of->is_defined())
            return context.ill_formed(at, "dcl.meaning",
                                      "incomplete type '{}' named in nested "
                                      "name specifier",
                                      Declaration(*of));
        region = of->members();
    }
    Function pattern = *kept.pattern;
    auto returns = substitution.type(pattern.return_type());
    if (!returns)
        return returns.failure();
    auto parameters = substitution.parameters(pattern);
    if (!parameters)
        return parameters.failure();
    if (!*returns || !*parameters)
        return context.ill_formed(at, "temp.inst",
                                  "a friend's type invalid with the "
                                  "template's arguments");
    ScratchFrame<TemplateArgument> given(context.scratch);
    for (uint32_t i = 0; i < kept.arguments; i++) {
        TemplateArgument written = member.friend_argument(i);
        Analysed<bool> valid = true;
        if (written.expansion) {
            valid =
                substitution.expand(written, given, ArgumentMatching::Matched);
        } else {
            auto argument = substitution.substituted_argument(
                written, ArgumentMatching::Matched);
            if (!argument)
                return argument.failure();
            valid = argument->has_value();
            if (*argument)
                given.append(**argument);
        }
        if (!valid)
            return valid.failure();
        if (!*valid)
            return context.ill_formed(at, "temp.inst",
                                      "a friend's template argument invalid "
                                      "with the template's arguments");
    }
    SyntaxElement id = SyntaxElement(SyntaxRef(NodeIndex(kept.written)));
    if (kept.written_token)
        id = SyntaxElement::from_token(TokenIndex(kept.written));
    DeclaratorMeaning meaning{.id = id,
                              .type = **returns,
                              .function = true,
                              .names_constructor =
                                  pattern.name().is_constructor(),
                              .parameters = **parameters,
                              .place = {.qualified = kept.qualified}};
    Optional<CheckedSpan<const TemplateArgument>> explicit_;
    if (kept.arguments != 0)
        explicit_ = given.span();
    auto chosen =
        befriend_named(made, region, kept.qualified, meaning, id, explicit_);
    context.drop_parameters(meaning.parameters);
    if (!chosen)
        return chosen.failure();
    if (!*chosen) {
        /* [impl.clang] a member a dependent class does not have befriends
           nothing */
        if (kept.qualifier)
            return done;
        return unmatched(id, meaning, region);
    }
    Function befriended = **chosen;
    if (Checked same = declared_constexpr(context, at, befriended,
                                          pattern.constexpr_kind());
        !same)
        return same;
    if (kept.inline_)
        befriended.mark_inline(context);
    befriended.add_symbol_attributes(context, pattern.symbol_attributes());
    return done;
}

/* [class.friend]/5: "When a friend declaration refers to an overloaded
   name or operator, only the function specified by the parameter types
   becomes a friend"; [namespace.memdef]/3: a function not declared before
   in the innermost enclosing namespace is first declared there, its name
   not introduced ([basic.lookup.argdep]/4.3 finds it); /4: with "the
   linkage of the namespace of which it is a member" */
Analysed<Function>
FriendRules::friend_function(const DeclaratorMeaning &meaning,
                             Class befriending, const DeclSpecifiers &flags,
                             bool defines)
{
    SyntaxElement id = meaning.id;
    if (meaning.parameters.of_object())
        return context.ill_formed(meaning.object_cv_written, "dcl.fct",
                                  "non-member function cannot have '{}' "
                                  "qualifier",
                                  meaning.parameters.object_qualifiers());
    ParameterList parameters = context.parameter_list(meaning.parameters);
    Name name = rules.declared_name(meaning);
    if (name.is_allocation())
        if (Checked checked = AllocationRules(context).declaration(
                id, name, meaning.type, parameters, false);
            !checked)
            return checked.failure();
    if (name.is_operator() || name.is_literal_operator())
        if (Checked checked = OperatorFunctionRules(context).operator_function(
                context.location(id), name, parameters, false, false);
            !checked)
            return checked.failure();
    Scope target = befriended_scope(context.scope());
    if (name.is_allocation() && !target.is_global())
        return context.ill_formed(id, "basic.stc.dynamic.allocation",
                                  "'{}' cannot be declared inside a namespace",
                                  name);
    Optional<Function> earlier;
    /* [temp.friend]/9: "A non-template friend declaration with a
       requires-clause shall be a definition"; "Such a constrained friend
       function ... does not declare the same function ... as a declaration
       in any other scope" */
    if (meaning.trailing_requires_clause) {
        /* (a class template's are told apart in each specialization) */
        for (Optional<FriendIndex> f = befriending.first_friend(); f;) {
            Optional<Function> other = context.next_friend(f).as_function();
            if (!other || befriending.is_pattern() ||
                !(other->name() == name) ||
                !(other->parameters() == parameters))
                continue;
            auto same = ConstraintRules(rules).same_constraint(*other, meaning);
            if (!same)
                return same.failure();
            if (*same)
                return *other;
        }
        (void)defaults_to_the_end(context, parameters);
        Function declared = context.declare_hidden_function(
            target, context.location(id), name, meaning.type,
            meaning.parameters, flags.constexpr_.kind);
        if (place.deferred)
            place.deferred->declared(declared, meaning.parameters,
                                     context.scope());
        declared.constrain(context, *meaning.trailing_requires_clause);
        context.befriend(befriending, declared);
        return declared;
    }
    if (Checked own = own_function(context, id, target, name, parameters); !own)
        return own.failure();
    earlier = FunctionRules(rules).earlier_function(target, name, parameters);
    /* [temp.friend]/1: one whose type depends on the class template's
       parameters is a function of each specialization: that another
       template's friend is written alike makes them no one function */
    if (earlier && befriending.is_pattern() &&
        !(earlier->declared_return_type() == meaning.type) &&
        has_dependent_type(parameters))
        earlier = {};
    if (earlier) {
        if (Checked same = FunctionRules(rules, place.deferred)
                               .redeclares(id, *earlier, meaning.type,
                                           parameters, flags.constexpr_.kind);
            !same)
            return same.failure();
        (void)only_friend_declaration(id, *earlier, parameters);
        /* [temp.inst]/3: a class template's definition of it defines the
           function in each specialization, not here */
        if (!defines || !befriending.is_pattern()) {
            context.befriend(befriending, *earlier);
            return *earlier;
        }
    }
    /* [class.friend]/11: of a local class, "if there is no prior
       declaration, the program is ill-formed" */
    if (target.is_block())
        return context.ill_formed(id, "class.friend",
                                  "cannot define friend function in a local "
                                  "class definition");
    /* (reported: the friend is declared all the same) */
    (void)defaults_to_the_end(context, parameters);
    Function declared = context.declare_hidden_function(
        target, context.location(id), name, meaning.type, meaning.parameters,
        flags.constexpr_.kind);
    LinkageRules(context).declared(declared);
    if (place.deferred)
        place.deferred->declared(declared, meaning.parameters, context.scope());
    context.befriend(befriending, declared);
    return declared;
}

/* [class.friend]/3: a friend elaborated-type-specifier: the class it
   names; [namespace.memdef]/3: one it would first declare is a member of
   the innermost enclosing namespace (refused) */
Analysed<Type>
FriendRules::friend_class(syntax::ElaboratedClassSpecifier written)
{
    /* [ext:gnu_attributes]: a visibility is that of a class the friend
       declaration first declares; of one declared before, ignored
       ([impl.clang]) */
    AttributeEffects effects;
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Class, effects);
        !checked)
        return checked.failure();
    SymbolAttributes others = effects.symbol.without_visibility();
    others.guid = none_value;
    if (!(others == SymbolAttributes()) ||
        (written.attribute_specifier_seq() &&
         (written.nested_name_specifier() || written.simple_template_id())))
        return context.not_yet(written, "dcl.type.elab",
                               "this elaborated-type-specifier");
    auto key = ClassKey::Struct;
    if (syntax::class_key(written).keyword() == StandardKeyword::Class)
        key = ClassKey::Class;
    else if (syntax::class_key(written).keyword() == StandardKeyword::Union)
        key = ClassKey::Union;
    /* (a qualified name or a template-id names a class declared before) */
    if (written.nested_name_specifier() || written.simple_template_id()) {
        /* (a member of a dependent class is a dependent type) */
        if (written.nested_name_specifier() && written.identifier()) {
            auto named =
                qualifier(context, written.nested_name_specifier(), false);
            if (!named)
                return named.failure();
            if (named->dependent)
                return rules.type_named_in(
                    written.nested_name_specifier(), written.identifier(), {},
                    {.typename_ = true, .class_name = true});
        }
        auto found = ClassRules(rules).elaborated_class_found(written, key);
        if (!found)
            return found.failure();
        if (!*found)
            return context.not_yet(written, "temp.friend",
                                   "a friend class of dependent type");
        return **found;
    }
    if (Checked checked = no_template_parameter(context, written.identifier());
        !checked)
        return checked.failure();
    Name name = context.name(written.identifier());
    /* [namespace.memdef]/3: "the lookup to determine whether the entity
       has been previously declared shall not consider any scopes outside
       the innermost enclosing namespace" */
    Scope target = befriended_scope(context.scope());
    /* (the same class whether it was declared before or is by this: the unit
       depends on neither) */
    context.aside(true);
    auto looked_up =
        NameLookup(context, LookupFor::Type)
            .unqualified_within(target, name, written.identifier());
    Optional<Declaration> found;
    if (looked_up)
        found = looked_up->first();
    bool defined = found && found->is_defined();
    context.aside(false);
    if (!looked_up)
        return looked_up.failure();
    if (found) {
        if (auto named = found->as_class()) {
            /* [dcl.type.elab]/3: the class-key agrees with the class's */
            if ((syntax::class_key(written).keyword() ==
                 StandardKeyword::Union) != (named->key() == ClassKey::Union))
                return tag_mismatch(context, written, *named);
            /* (an instantiation's names what its pattern declared) */
            if (!defined &&
                named->where() != context.location(written.identifier()))
                ClassRules(rules).note_displacement(written.identifier(),
                                                    *named);
            if (Checked same = same_guid(context, *named, effects.symbol,
                                         context.location(written));
                !same)
                return same.failure();
            named->add_symbol_attributes(context,
                                         {.guid = effects.symbol.guid});
            return Type::of_class(*named);
        }
        /* /2: "If the identifier ... resolves to a typedef-name ..., the
           elaborated-type-specifier is ill-formed" */
        if (found->as_type_alias()) {
            Failed failed = context.ill_formed(
                written.identifier(), "dcl.type.elab",
                "typedef '{}' cannot be referenced with the '{}' specifier",
                name, class_key_spelling(key));
            context.note(found->where(), "declared here");
            return failed;
        }
    }
    /* [namespace.memdef]/3: first declared, a member of the namespace
       (one declared before, hidden, again) */
    Class befriending = *context.scope().owner()->as_class();
    Optional<Class> declared = target.hidden_class(name);
    if (!declared) {
        declared = context.declare_hidden_class(
            target, context.location(written.identifier()), name, key);
        if (!(effects.symbol == SymbolAttributes()))
            declared->add_symbol_attributes(context, effects.symbol);
        ClassRules(rules).note_displacement(written.identifier(), *declared);
    } else if (declared->where() != context.location(written.identifier())) {
        ClassRules(rules).note_displacement(written.identifier(), *declared);
    }
    context.befriend(befriending, *declared);
    return Type::of_class(*declared);
}

} // namespace cplusplus::sema2
