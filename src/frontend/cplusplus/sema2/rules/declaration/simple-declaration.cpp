/*
 * simple-declaration.cpp: [dcl.pre] simple-declarations, [dcl.decl]
 * init-declarators.
 *
 *     simple-declaration:
 *         decl-specifier-seq init-declarator-list_opt ;
 *         attribute-specifier-seq decl-specifier-seq init-declarator-list ;
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ] initializer ;
 */
#include "../template/constraint-expressions.h"
#include "../template/specializations.h"
#include "../template/unexpanded-packs.h"
#include "../basic/linkage.h"
#include "functions.h"
#include "variables.h"
#include "declarations.h"
#include "symbol-pragmas.h"
#include "../class/access.h"
#include "../../context/restore.h"
#include "../expression/expressions.h"
#include "../class/anonymous-unions.h"

namespace cplusplus::sema2
{

/* [dcl.typedef]/1, /2: `id` declared as a typedef-name of `type` */
static Checked declare_typedef_name(Context &context, SyntaxElement id,
                                    Type type, AliasAlignment alias,
                                    const UseAdvice &advice);

Checked DeclarationRules::simple_declaration(syntax::SimpleDeclaration written)
{
    /* [dcl.pre]/8: "A simple-declaration with an identifier-list is called a
       structured binding declaration" */
    if (syntax::structured_binding(written))
        return structured_binding(written);
    SyntaxElement list = syntax::init_declarator_list(written);
    DeferredAccessCheck access(context);
    /* (first: an enumeration it declares is refused as such) */
    DeclSpecifiers specifiers{.attributes = written.attribute_specifier_seq(),
                              .placeholder_allowed = true,
                              .class_template_allowed = true,
                              .thread_allowed = true,
                              .register_allowed = true,
                              .anonymous_allowed = true};
    /* [dcl.pre]/9: a declarator without decl-specifiers, no function's */
    if (list && !written.decl_specifier_seq())
        return context.ill_formed(list, "dcl.type",
                                  "a type specifier is required for all "
                                  "declarations");
    uint32_t unknown = context.unnamed_types.unknown;
    auto type = decl_specifier_seq(written.decl_specifier_seq(),
                                   static_cast<bool>(list), specifiers);
    access.collected();
    if (!type && list && context.unnamed_types.unknown != unknown)
        declarators_without_type(list, specifiers);
    if (!type)
        return type.failure();
    /* [dcl.pre]/2: "The attribute-specifier-seq appertains to each of
       the entities declared by the declarators": with none, checked here;
       [dcl.typedef]: a typedef-name's */
    if (!list) {
        if (Checked checked = attributes(context, specifiers.attributes,
                                         AttributeSubject::Declared);
            !checked)
            return checked.failure();
        if (Checked checked = no_effects(context, specifiers.effects); !checked)
            return checked.failure();
    }
    /* [class.friend]/1: "A class specifies its friends, if any, by way of
       friend declarations" (clang: of a declaration out of a class) */
    if (specifiers.friend_)
        return context.ill_formed(specifiers.friend_, "class.friend",
                                  "'friend' used outside of class");
    /* [dcl.fct.spec]/2: "The virtual specifier shall be used only in the
       initial declaration of a non-static class member function" */
    if (specifiers.explicit_)
        return context.ill_formed(specifiers.explicit_, "dcl.fct.spec",
                                  "'explicit' can only be specified inside "
                                  "the class definition");
    if (specifiers.typeless)
        return context.ill_formed(written, "dcl.type",
                                  "a type specifier is required for all "
                                  "declarations");
    if (specifiers.virtual_)
        return context.ill_formed(specifiers.virtual_, "dcl.fct.spec",
                                  "'virtual' can only appear on non-static "
                                  "member functions");
    if (specifiers.thread_ && (!list || specifiers.typedef_))
        return context.not_yet(specifiers.thread_, "dcl.stc",
                               "thread_local where no variable is declared");
    if (specifiers.anonymous)
        return AnonymousUnionRules(context).anonymous_object(*type, specifiers);
    if (!list)
        if (Checked checked = constexpr_nothing(specifiers, *type); !checked)
            return checked;
    /* [dcl.pre]/5: a class it declares is the whole declaration */
    if (!list && type->as_class())
        return done;
    if (auto enumeration = type->as_enumeration(); enumeration && !list)
        if (!(enumeration->name() == Name(0)) ||
            enumeration->enumerators().begin() !=
                enumeration->enumerators().end())
            return done;
    /* [dcl.pre]/5: "the optional init-declarator-list can be omitted only
       when declaring a class or enumeration" and it shall declare a
       name (clang's words of what it takes as an extension) */
    if (!list) {
        const char *message = "declaration does not declare anything";
        if (specifiers.typedef_)
            message = "typedef requires a name";
        context.extension_warning(context.location(written),
                                  "missing-declarations", message);
        return done;
    }
    /* [dcl.decl]/3: "Each init-declarator in a declaration is analyzed
       separately as if it was in a declaration by itself." */
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    syntax::init_declarators(list, &declarators);
    /* (each declarator is analysed, after a failure too: its
       diagnostics are its own; the first failure is the declaration's) */
    Checked result = done;
    if (specifiers.register_ &&
        !syntax::gnu_asm_label(
            syntax::init_declarator_parts(declarators[0]).gnu))
        unused_register(specifiers.register_);
    for (SyntaxElement written_declarator : declarators) {
        Checked declared = done;
        if (SyntaxElement id = syntax::declarator_id(
                syntax::init_declarator_parts(written_declarator).declarator))
            context.declarator_names(*type, context.name(id));
        if (specifiers.typedef_)
            declared = typedef_name(written_declarator, *type, specifiers);
        else
            declared = init_declarator(
                *type, written_declarator, specifiers,
                syntax::simple_declaration_requires_clause(written));
        if (result && !declared)
            result = declared;
    }
    if (result && !specifiers.typedef_)
        result = alone_in_group(specifiers, declarators);
    return result;
}

/* the declarators of `list`, whose decl-specifiers name an ill-formed type
   that was reported (Context::unnamed_types): a typedef-name is declared,
   another name is refused and its initializer analysed */
void DeclarationRules::declarators_without_type(
    SyntaxElement list, const DeclSpecifiers &specifiers)
{
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    syntax::init_declarators(list, &declarators);
    for (SyntaxElement written : declarators) {
        syntax::InitDeclaratorParts parts =
            syntax::init_declarator_parts(written);
        if (specifiers.typedef_) {
            (void)typedef_name(written, Type::fundamental(FundamentalType::Int),
                               specifiers);
            continue;
        }
        context.declarator_refused(written);
        if (SyntaxElement value =
                syntax::equal_initializer_clause(parts.initializer);
            value && !BracedInitList::accepts(value.kind()))
            (void)ExpressionRules(context).expression(value);
    }
}

/* [dcl.spec.auto]/7: "If the init-declarator-list contains more than one
   init-declarator, they shall all form declarations of variables", in
   clang's words, of the first that is none */
Checked
DeclarationRules::alone_in_group(const DeclSpecifiers &specifiers,
                                 const ScratchFrame<SyntaxElement> &declarators)
{
    if (!specifiers.placeholder || declarators.size() < 2)
        return done;
    SyntaxElement first;
    bool trailing = false;
    for (SyntaxElement one : declarators) {
        SyntaxElement declarator =
            syntax::init_declarator_parts(one).declarator;
        if (first || !declarator || declarator.is_token())
            continue;
        trailing = TrailingReturnDeclarator::accepts(declarator.kind());
        if (trailing || syntax::declared_parameters(declarator))
            first = declarator;
    }
    if (!first)
        return done;
    if (trailing)
        return context.ill_formed(first, "dcl.spec.auto",
                                  "declaration with trailing return type must "
                                  "be the only declaration in its group");
    return context.ill_formed(first, "dcl.spec.auto",
                              "function with deduced return type must be the "
                              "only declaration in its group");
}

/* [dcl.typedef]/1: "Declarations containing the decl-specifier typedef
   declare identifiers that can be used later for naming fundamental or
   compound types" */
Checked DeclarationRules::typedef_name(SyntaxElement written, Type type,
                                       const DeclSpecifiers &specifiers,
                                       Optional<DeferredMembers &> deferred)
{
    syntax::InitDeclaratorParts parts = syntax::init_declarator_parts(written);
    if (parts.requires_clause || parts.initializer) {
        return context.not_yet(written, "dcl.typedef",
                               "a typedef declarator with an initializer or a "
                               "requires-clause");
    }
    Type specified = type;
    auto meaning = declarator(parts.declarator, type,
                              {.of = DeclaratorOf::Typedef,
                               .specifiers = specifiers.written,
                               .deferred = deferred});
    if (!meaning)
        return meaning.failure();
    meaning =
        entity_attributes(context, specifiers.attributes, specifiers.effects,
                          parts.gnu, *meaning, AttributeSubject::Declared);
    if (!meaning)
        return meaning.failure();
    /* [dcl.align]/1: "An alignment-specifier may be applied to a variable or
       to a class data member" */
    if (meaning->effects.symbol.alignas_)
        return context.ill_formed(meaning->effects.at, "dcl.align",
                                  "'alignas' attribute only applies to "
                                  "variables, data members and tag types");
    if (meaning->type.is_placeholder() || meaning->type.has_placeholder())
        if (specifiers.placeholder &&
            (specifiers.placeholder.is_token() ||
             PlaceholderTypeSpecifier::accepts(specifiers.placeholder.kind())))
            return context.ill_formed(specifiers.placeholder, "dcl.spec.auto",
                                      "'auto' not allowed in typedef");
    /* (a mode is in the type; nothing is asked of a typedef-name's symbol) */
    type = meaning->type;
    AliasAlignment own{.bytes = meaning->effects.symbol.alignment,
                       .dependent =
                           meaning->effects.symbol.dependent_alignment};
    SymbolAttributes aligned;
    aligned.alignment = own.bytes;
    aligned.dependent_alignment = own.dependent;
    /* ([impl.clang]: <wincrypt.h> has one, which says nothing) */
    SymbolAttributes asked = meaning->effects.symbol;
    if (asked.asks(SymbolRequest::Imported)) {
        context.warning(context.location(meaning->id), "ignored-attributes",
                        "'dllimport' attribute only applies to functions, "
                        "variables, and classes");
        asked.take_back(SymbolRequest::Imported);
    }
    if (!(asked == aligned) || (own && meaning->function))
        return no_effects(context, meaning->effects);
    /* [ext:gnu_attributes] the typedef-name's own alignment, else that of
       the one it names */
    AliasAlignment alias = own;
    if (!own) {
        alias = kept_alias(specified, type, specifiers.alias);
        if (Checked divides =
                aligned_elements(meaning->id, specified, type, alias);
            !divides)
            return divides;
    } else if (own.bytes && !type.is_dependent()) {
        /* (nothing asked, of a class that is complete: naming one
           instantiates none) */
        auto natural = context.layout(type);
        if (natural && natural->alignment == own.bytes)
            alias = {};
    }
    carry_alias(type, specifiers.alias);
    if (Checked checked = parameter_not_redeclared(meaning->id); !checked)
        return checked.failure();
    /* [dcl.fct]/12: "A typedef of function type may be used to declare a
       function": the typedef-name of a function declarator names the
       function type, its parameters' names gone with it */
    if (meaning->function) {
        auto function =
            function_type(written, meaning->type, meaning->parameters);
        context.drop_parameters(meaning->parameters);
        if (!function)
            return function.failure();
        type = *function;
    }
    return declare_typedef_name(context, meaning->id, type, alias,
                                asked.advice);
}

/* [dcl.typedef]/2: "A typedef-name can also be introduced by an
   alias-declaration.  The identifier following the using keyword is not
   looked up; it becomes a typedef-name ... It has the same semantics as
   if it were introduced by the typedef specifier" */
Checked
DeclarationRules::alias_declaration(syntax::AliasDeclaration written,
                                    Optional<DeferredMembers &> deferred)
{
    AliasAlignment alias;
    UseAdvice advice;
    auto type = alias_type(
        written, {.alias = alias, .advice = advice, .deferred = deferred});
    if (!type)
        return type.failure();
    SyntaxElement id = written.identifier();
    redeclared_parameter(context, context.location(id), context.name(id));
    return declare_typedef_name(context, id, *type, alias, advice);
}

/* [dcl.typedef]/2: the type an alias-declaration's defining-type-id
   names */
Analysed<Type> DeclarationRules::alias_type(syntax::AliasDeclaration written,
                                            SpecifiersPlace place)
{
    /* [dcl.typedef]/2: the attributes appertain to the typedef-name; a
       vector one makes its type */
    AttributeEffects effects;
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Declared, effects);
        !checked)
        return checked.failure();
    AttributeEffects::VectorSize vector = effects.take_vector();
    AttributeEffects::AddressSpace space = effects.take_space();
    if (place.advice)
        *place.advice = effects.symbol.advice;
    /* [ext:gnu_attributes] aligned: the typedef-name's (a template's alias
       takes none yet) */
    AliasAlignment own{.bytes = effects.symbol.alignment,
                       .dependent = effects.symbol.dependent_alignment};
    if (own && place.alias) {
        effects.symbol.alignment = 0;
        effects.symbol.dependent_alignment = none_value;
        effects.settle();
    }
    if (Checked checked = no_effects(context, effects); !checked)
        return checked.failure();
    syntax::DefiningTypeId type_id = written.defining_type_id();
    Restore<bool> implied(context.typename_implied, true);

    NamedType named;
    place.without_placeholder = "in type alias";
    if (Checked checked =
            named_type(type_id.defining_type_specifier_seq(),
                       type_id.abstract_declarator(), none_value, named, place);
        !checked)
        return checked.failure();
    if (Checked checked = expanded(context, named.type,
                                   context.location(written.identifier()),
                                   "declaration type");
        !checked)
        return checked.failure();
    auto made = vector_type(context, vector, named.type);
    if (made)
        made = in_address_space(context, space, *made);
    if (!made || !place.alias)
        return made;
    AliasAlignment &alias = *place.alias;
    alias = own;
    if (!own && *made == named.type) {
        alias = kept_alias(named.specified, *made, named.alias);
        if (Checked divides =
                aligned_elements(written, named.specified, *made, alias);
            !divides)
            return divides.failure();
    } else if (own.bytes && !made->is_dependent()) {
        auto natural = context.layout(*made);
        if (natural && natural->alignment == own.bytes)
            alias = {};
    }
    return made;
}

/* what the typedef-name's symbol records of `alias` */
static SymbolAttributes aliased(AliasAlignment alias, const UseAdvice &advice)
{
    SymbolAttributes asked;
    asked.alias_alignment = alias.bytes;
    asked.dependent_alignment = alias.dependent;
    asked.dependent_of_alias = static_cast<bool>(alias.dependent);
    asked.advice = advice;
    return asked;
}

static Checked declare_typedef_name(Context &context, SyntaxElement id,
                                    Type type, AliasAlignment alias,
                                    const UseAdvice &advice)
{
    Name name = context.name(id);
    if (context.watch() && !context.scope().is_global()) [[unlikely]]
        context.prefix_declared_in_scope(
            TokenIndex(context.location(id).token_number()));
    auto previous = context.scope().find(name);
    if (!previous) {
        /* [dcl.typedef]/9: "If the typedef declaration defines an unnamed
           class or enumeration, the first typedef-name declared by the
           declaration to be that type is used to denote the type for
           linkage purposes only" (and clang names it so in messages): of
           its own type, no const one, and a closure type is no class the
           typedef declaration defines */
        if (auto enumeration = type.as_enumeration();
            enumeration && enumeration->name() == Name(0) &&
            type == type.unqualified() &&
            enumeration->scope() == context.scope())
            context.name_for_linkage(*enumeration, name);
        if (auto class_ = type.as_class();
            class_ && class_->name() == Name(0) && !class_->is_closure() &&
            type == type.unqualified() && class_->scope() == context.scope()) {
            (void)LinkageRules(context).named_by_typedef(*class_);
            context.name_for_linkage(*class_, name);
        }
        context.declare_type_alias(context.location(id), name, type)
            .add_symbol_attributes(context, aliased(alias, advice));
        return done;
    }
    Optional<Type> earlier = previous->as_type_alias();
    if (previous->as_class())
        earlier = Type::of_class(*previous);
    if (auto enumeration = previous->as_enumeration())
        earlier = Type::of_enumeration(*enumeration);
    /* [basic.scope.declarative]/4: a variable, function, namespace or
       template of the name */
    if (!earlier) {
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of entity");
    }
    /* [dcl.typedef]/6: "a typedef specifier shall not be used to redeclare
       the name of any type declared in that scope to refer to a different
       type" */
    if (!(*earlier == type)) {
        /* ([temp.res]/8: valid with some arguments; [class.mem]/5: "A
           member shall not be declared twice in the member-specification") */
        if (earlier->is_dependent() || type.is_dependent()) {
            if (context.scope().kind() == ScopeKind::Class)
                return context.ill_formed(id, "class.mem",
                                          "redefinition of '{}'", name);
            context.saved_checks.append(
                {.type = type, .default_of = {}, .redeclares = *earlier});
            return done;
        }
        return context.ill_formed(id, "dcl.typedef",
                                  "a typedef-name redeclared as another type");
    }
    context.declared_again(*previous, context.location(id));
    /* [ext:gnu_attributes] [impl.clang] each declaration's alignment is
       the name's, the strictest; a class's or enumeration's own name takes
       it too (an elaborated-type-specifier does not) */
    AliasAlignment before = previous->symbol_attributes().alias();
    if (alias.dependent || before.dependent)
        return context.not_yet(id, "ext:gnu_attributes",
                               "a second declaration of a typedef-name of a "
                               "dependent alignment");
    if (alias.bytes > before.bytes || advice.any())
        previous->add_symbol_attributes(context, aliased(alias, advice));
    /* [dcl.typedef]/4: "In a given class scope, a typedef specifier can be
       used to redeclare any class-name declared in that scope that is not
       also a typedef-name"; /3: in a non-class scope, any type's name */
    auto owner = context.scope().owner();
    if (owner && owner->as_class() && previous->as_type_alias())
        return context.ill_formed(id, "class.mem", "a member declared twice");
    if (owner && owner->as_class() &&
        !context.first_in_class({.of = owner->index(),
                                 .name = context.name(id),
                                 .qualifier = type,
                                 .typename_ = true}))
        return context.ill_formed(id, "class.mem", "redefinition of '{}'",
                                  context.name(id));
    return done;
}

Checked DeclarationRules::init_declarator(Type type, SyntaxElement written,
                                          const DeclSpecifiers &specifiers,
                                          SyntaxElement requires_clause)
{
    syntax::InitDeclaratorParts parts = syntax::init_declarator_parts(written);
    if (parts.requires_clause)
        requires_clause = parts.requires_clause;
    /* [dcl.meaning]/1: a qualified declarator-id's declaration is
       analysed in the namespace it names */
    Scope target = context.scope();
    QualifiedId qualified_id =
        syntax::qualified_declarator_id(parts.declarator);
    /* (its uses are checked with the decl-specifiers', at the end of the
       declaration) */
    Restore<bool> deferring(context.defer_access, true);
    if (qualified_id) {
        auto nominated = declarator_qualifier(qualified_id);
        if (!nominated)
            return nominated.failure();
        target = *nominated;
        context.used_by.region = target;
        if (Checked counted = SpecializationRules(*this).template_headers(
                target, false, qualified_id);
            !counted)
            return counted;
    }
    EnteredScope entered(context, target);
    /* [ext:clang_vla] what the declarator writes is evaluated where a
       variable is declared */
    BoundsCollector bounds(context);
    auto meaning = declarator(
        parts.declarator, type,
        {.qualified = static_cast<bool>(qualified_id),
         .immediate = specifiers.constexpr_.kind == ConstexprKind::Consteval,
         .specifiers = specifiers.written});
    /* (not what it was before: in a lambda's body the declaration around the
       lambda-expression defers its own names, none of the body's) */
    context.defer_access = false;
    if (!meaning)
        return meaning.failure();
    if (meaning->trailing_return)
        if (Checked checked = return_placeholder(specifiers, *meaning);
            !checked)
            return checked.failure();
    meaning = entity_attributes(
        context, specifiers.attributes, specifiers.effects, parts.gnu, *meaning,
        meaning->declared(false,
                          specifiers.storage.kind == StorageClass::Static));
    if (!meaning)
        return meaning.failure();
    DeclaratorMeaning aligned = *meaning;
    if (Checked taken = take_alias(aligned, type, specifiers.alias, true);
        !taken)
        return taken;
    meaning = aligned;
    type = meaning->type;
    if (qualified_id && !meaning->function && !type.as_function_type() &&
        !context.declarations_here(context.name(meaning->id)).first())
        return no_previous_declaration(*meaning, false, false);
    /* [dcl.fct]/12: "A typedef of function type may be used to declare a
       function but shall not be used to define a function": a declarator
       of function type that is no function declarator declares a function
       of that type, its parameters unnamed */
    meaning = FunctionRules(*this).through_function_type(*meaning);
    if (meaning->function) {
        meaning = ConstraintRules(*this).constrained(requires_clause, *meaning);
        if (!meaning)
            return meaning.failure();
        return FunctionRules(*this).function_declarator(*meaning, parts,
                                                        specifiers);
    }
    /* [dcl.decl]/4 (clang's words) */
    if (requires_clause)
        return context.ill_formed(requires_clause, "dcl.decl",
                                  "trailing requires clause can only be used "
                                  "when declaring a function");
    if (Checked checked = not_mutable(specifiers, meaning->id); !checked)
        return checked.failure();
    Restore<bool> unavailable(
        context.within.unavailable,
        meaning->effects.symbol.asks(SymbolRequest::Unavailable));
    Analysed<Variable> defined = VariableRules(*this).variable_definition(
        meaning->id, type, specifiers, parts.initializer,
        meaning->effects.symbol);
    if (!defined)
        return defined.failure();
    if (auto written_bounds = bounds.take(context.location(meaning->id)))
        context.set_written_bounds(*defined, *written_bounds);
    if (Checked same = same_abi_tag(context, *defined, meaning->effects.symbol,
                                    context.location(meaning->id));
        !same)
        return same;
    if (Checked same =
            same_asm_label(context, *defined, meaning->effects.symbol,
                           context.location(meaning->id));
        !same)
        return same;
    if (Checked same = same_import(context, *defined, meaning->effects.symbol,
                                   context.location(meaning->id));
        !same)
        return same;
    if (specifiers.register_ && meaning->effects.symbol.asm_label)
        if (Checked checked = VariableRules(*this).global_register(
                *defined, *meaning->effects.symbol.asm_label);
            !checked)
            return checked;
    if (Checked checked =
            VariableRules(*this).variable_effects(*defined, meaning->effects);
        !checked)
        return checked;
    defined->add_pragma_visibility(context, context.location(meaning->id));
    SymbolPragmaRules(context).declared(*defined);
    return done;
}

Checked DeclarationRules::not_member_function(const DeclSpecifiers &specifiers)
{
    /* [dcl.fct.spec]/2, /3 */
    if (specifiers.virtual_)
        return context.ill_formed(specifiers.virtual_, "dcl.fct.spec",
                                  "'virtual' can only appear on non-static "
                                  "member functions");
    if (specifiers.explicit_)
        return context.ill_formed(specifiers.explicit_, "dcl.fct.spec",
                                  "'explicit' can only appear on non-static "
                                  "member functions");
    /* [class.friend]/1 */
    if (specifiers.friend_)
        return context.ill_formed(specifiers.friend_, "class.friend",
                                  "'friend' used outside of class");
    return done;
}

/* [dcl.stc]/8: "The mutable specifier shall appear only in the declaration
   of a non-static data member" */
Checked DeclarationRules::not_mutable(const DeclSpecifiers &specifiers,
                                      SyntaxElement at)
{
    if (specifiers.storage.kind != StorageClass::Mutable)
        return done;
    return context.ill_formed(at, "dcl.stc",
                              "mutable on a declaration that is not of a "
                              "data member");
}

Checked DeclarationRules::not_constinit(const DeclSpecifiers &specifiers)
{
    if (!specifiers.constinit_)
        return done;
    return context.ill_formed(specifiers.constinit_, "dcl.constinit",
                              "constinit can only be used in variable "
                              "declarations");
}

/* (clang's words) */
Checked DeclarationRules::not_thread_local(const DeclSpecifiers &specifiers)
{
    if (!specifiers.thread_)
        return done;
    return context.ill_formed(specifiers.thread_, "dcl.stc",
                              "'{}' is only allowed on variable declarations",
                              thread_word(specifiers.thread_));
}

/* [namespace.udecl]/14: a declaration of a name a using-declaration
   introduced in its scope, of another entity (clang's words) */
Failed using_conflict(Context &context, Location id, LookupEntry using_)
{
    Failed failed = context.ill_formed(
        id, "namespace.udecl",
        "declaration conflicts with target of using declaration already in "
        "scope");
    context.note(using_.target().where(), "target of using declaration");
    context.note(using_.introduction().where(), "using declaration");
    return failed;
}

Checked type_after_using(Context &context, SyntaxElement id, Name name)
{
    auto introduced = context.scope().introduction(name);
    if (!introduced || introduced->kind() != DeclarationKind::Using)
        return done;
    LookupEntry using_(*introduced);
    Declaration target = using_.target();
    auto of = target.as_template();
    if ((!target.as_class() && !target.as_enumeration() &&
         !(of && of->templated() == DeclarationKind::Class)) ||
        target.scope() == context.scope())
        return done;
    /* [namespace.udecl]/15: the derived class's member hides the base's */
    return using_conflict(context, context.location(id), using_);
}

} // namespace cplusplus::sema2
