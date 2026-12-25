/*
 * simple-declaration.cpp: [dcl.pre] simple-declarations, [dcl.decl]
 * init-declarators.
 *
 *     simple-declaration:
 *         decl-specifier-seq init-declarator-list_opt ;
 *         attribute-specifier-seq decl-specifier-seq init-declarator-list ;
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ] initializer ;
 */
#include "../class/deferred-members.h"
#include "../template/unexpanded-packs.h"
#include "../basic/linkage.h"
#include "x86-header-functions.h"
#include "../expression/constant-expression.h"
#include "../class/abstract-classes.h"
#include "declarations.h"
#include "symbol-pragmas.h"
#include "../basic/allocation-functions.h"
#include "../../context/expression-nodes.h"
#include "../template/templates.h"
#include "../basic/main-function.h"
#include "../initialization/initialization.h"
#include "../class/access.h"
#include "../../context/expression-nodes.h"
#include "../../context/restore.h"
#include "../../context/exception-specification.h"

namespace cplusplus::sema2
{

static Checked constinit_redeclared(Context &context, SyntaxElement constinit_,
                                    SyntaxElement id, Variable earlier,
                                    bool defines);
/* [dcl.typedef]/1, /2: `id` declared as a typedef-name of `type` */
static Checked declare_typedef_name(Context &context, SyntaxElement id,
                                    Type type, AliasAlignment alias = {});
static Type earlier_bound(Context &context, SyntaxElement id, Type type,
                          bool constexpr_);
static bool same_declared_type(Context &context, Type earlier, Type later);
static Failed exception_specification_mismatch(Context &context,
                                               SyntaxElement id,
                                               Function earlier);
static Analysed<Expression> initial_value(InitializationRules &initialization,
                                          Type type,
                                          Optional<Expression> analysed,
                                          SyntaxElement initializer);
static bool is_memcpy(Context &context, Function declared);

/* the first run-time bound of the variably sized `type` */
static Expression bound_of(Context &context, Type type)
{
    ArrayType array = *type.as_array();
    while (!array.is_variable())
        array = *array.element().as_array();
    return context.expression(array.variable_bound());
}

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
    type_unknown = false;
    auto type = decl_specifier_seq(written.decl_specifier_seq(),
                                   static_cast<bool>(list), specifiers);
    access.collected();
    if (!type && list && type_unknown)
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
        return anonymous_object(*type, specifiers);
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
   that was reported (DeclarationRules::type_unknown): a typedef-name is declared,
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
                                       const DeclSpecifiers &specifiers)
{
    syntax::InitDeclaratorParts parts = syntax::init_declarator_parts(written);
    if (parts.requires_clause || parts.initializer) {
        return context.not_yet(written, "dcl.typedef",
                               "a typedef declarator with an initializer or a "
                               "requires-clause");
    }
    Type specified = type;
    Restore<DeclaratorOf> of(declarator_of, DeclaratorOf::Typedef);
    auto meaning = declarator(parts.declarator, type);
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
    if (!(meaning->effects.symbol == aligned) || (own && meaning->function))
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
    return declare_typedef_name(context, meaning->id, type, alias);
}

/* [dcl.typedef]/2: "A typedef-name can also be introduced by an
   alias-declaration.  The identifier following the using keyword is not
   looked up; it becomes a typedef-name ... It has the same semantics as
   if it were introduced by the typedef specifier" */
Checked DeclarationRules::alias_declaration(syntax::AliasDeclaration written)
{
    AliasAlignment alias;
    auto type = alias_type(written, alias);
    if (!type)
        return type.failure();
    SyntaxElement id = written.identifier();
    redeclared_parameter(context, context.location(id), context.name(id));
    return declare_typedef_name(context, id, *type, alias);
}

/* [dcl.typedef]/2: the type an alias-declaration's defining-type-id
   names */
Analysed<Type> DeclarationRules::alias_type(syntax::AliasDeclaration written,
                                            Optional<AliasAlignment &> alias)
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
    /* [ext:gnu_attributes] aligned: the typedef-name's (a template's alias
       takes none yet) */
    AliasAlignment own{.bytes = effects.symbol.alignment,
                       .dependent = effects.symbol.dependent_alignment};
    if (own && alias) {
        effects.symbol.alignment = 0;
        effects.symbol.dependent_alignment = none_value;
        effects.settle();
    }
    if (Checked checked = no_effects(context, effects); !checked)
        return checked.failure();
    syntax::DefiningTypeId type_id = written.defining_type_id();
    Restore<bool> implied(context.typename_implied, true);
    Restore<const char *> place(placeholder_place, "in type alias");
    NamedType named;
    if (Checked checked =
            named_type(type_id.defining_type_specifier_seq(),
                       type_id.abstract_declarator(), none_value, named);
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
    if (!made || !alias)
        return made;
    *alias = own;
    if (!own && *made == named.type) {
        *alias = kept_alias(named.specified, *made, named.alias);
        if (Checked divides =
                aligned_elements(written, named.specified, *made, *alias);
            !divides)
            return divides.failure();
    } else if (own.bytes && !made->is_dependent()) {
        auto natural = context.layout(*made);
        if (natural && natural->alignment == own.bytes)
            *alias = {};
    }
    return made;
}

/* [basic.def]/5, in clang's words: an array of unknown bound, or the
   incomplete type an array is of */
Failed DeclarationRules::incomplete_variable(SyntaxElement id, Type type)
{
    context.declarator_refused(id);
    Type incomplete = type;
    while (auto array = incomplete.as_array()) {
        if (!array->has_bound() && !array->is_variable())
            return context.ill_formed(id, "dcl.array",
                                      "definition of variable with array "
                                      "type needs an explicit size or an "
                                      "initializer");
        incomplete = array->element();
    }
    return context.ill_formed(id, "basic.def",
                              "variable has incomplete type '{}'", incomplete);
}

/* what the typedef-name's symbol records of `alias` */
static SymbolAttributes aliased(AliasAlignment alias)
{
    SymbolAttributes asked;
    asked.alias_alignment = alias.bytes;
    asked.dependent_alignment = alias.dependent;
    asked.dependent_of_alias = static_cast<bool>(alias.dependent);
    return asked;
}

static Checked declare_typedef_name(Context &context, SyntaxElement id,
                                    Type type, AliasAlignment alias)
{
    Name name = context.name(id);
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
            .add_symbol_attributes(context, aliased(alias));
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
    /* [ext:gnu_attributes] [impl.clang] each declaration's alignment is
       the name's, the strictest; a class's or enumeration's own name takes
       it too (an elaborated-type-specifier does not) */
    AliasAlignment before = previous->symbol_attributes().alias();
    if (alias.dependent || before.dependent)
        return context.not_yet(id, "ext:gnu_attributes",
                               "a second declaration of a typedef-name of a "
                               "dependent alignment");
    if (alias.bytes > before.bytes)
        previous->add_symbol_attributes(context, aliased(alias));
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
        if (specialization_heads == 0)
            if (Checked counted = template_headers(target, false, qualified_id);
                !counted)
                return counted;
    }
    EnteredScope entered(context, target);
    Restore<bool> qualified(qualified_declarator,
                            static_cast<bool>(qualified_id));
    /* [ext:clang_vla] what the declarator writes is evaluated where a
       variable is declared */
    Restore<bool> consteval_(immediate_arguments, specifiers.constexpr_.kind ==
                                                      ConstexprKind::Consteval);
    BoundsCollector bounds(context);
    auto meaning = declarator(parts.declarator, type);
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
    meaning = through_function_type(*meaning);
    if (meaning->function) {
        meaning = constrained(requires_clause, *meaning);
        if (!meaning)
            return meaning.failure();
        return function_declarator(*meaning, parts, specifiers);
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
    /* [ext:gnu_attributes]: the destructor is not used */
    Restore<bool> omitted(destruction_omitted, meaning->effects.symbol.asks(
                                                   SymbolRequest::NoDestroy));
    Restore<bool> imports(imported_declaration, meaning->effects.symbol.asks(
                                                    SymbolRequest::Imported));
    Analysed<Variable> defined =
        variable_definition(meaning->id, type, specifiers, parts.initializer);
    if (!defined)
        return defined.failure();
    if (auto written_bounds = bounds.take(context.location(meaning->id)))
        context.set_written_bounds(*defined, *written_bounds);
    if (Checked same = same_abi_tag(context, *defined, meaning->effects.symbol,
                                    context.location(meaning->id));
        !same)
        return same;
    if (Checked checked = variable_effects(*defined, meaning->effects);
        !checked)
        return checked;
    defined->add_pragma_visibility(context, context.location(meaning->id));
    SymbolPragmaRules(context).declared(*defined);
    return done;
}

/* [ext:gnu_attributes] [impl.clang] auto deduced from a name declared
   through an aligned typedef-name keeps the typedef-name */
Checked DeclarationRules::alias_not_kept(Location at, Type deduced,
                                         Expression initial)
{
    deduced = deduced.without_reference();
    if (!context.has_realigned(deduced))
        return done;
    auto alias = expression_alias(context, initial);
    if (alias && !*alias)
        return done;
    return context.not_yet(at, "ext:gnu_attributes",
                           "a type deduced from an expression that may be of "
                           "a typedef-name of another alignment");
}

Checked DeclarationRules::deduced_alias(Variable variable)
{
    auto initializer = variable.initializer();
    if (!initializer)
        return done;
    Expression source = *initializer;
    while (source.kind() == ExpressionKind::LvalueToRvalue)
        source = source.operand();
    Type type = variable.type().without_reference();
    auto pointer = type.as_pointer();
    if (pointer)
        type = pointer->pointee();
    if (!context.has_realigned(type))
        return done;
    Optional<AliasAlignment> alias;
    if (pointer && source.kind() == ExpressionKind::AddressOf) {
        alias = expression_alias(context, source.operand());
    } else if (pointer) {
        if (source.kind() == ExpressionKind::Name &&
            source.named().as_variable())
            alias = source.named().symbol_attributes().alias();
        if (alias && !*alias)
            alias = none_value;
    } else if (!type.as_array()) {
        alias = expression_alias(context, source);
    }
    /* (what is reached through a pointer is accessed as the least aligned
       of its type: only a later deduction from it needs to know) */
    if (!alias && pointer) {
        context.carry_alignment(type, Context::Carried::Pointee);
        return done;
    }
    if (!alias)
        return context.not_yet(variable.where(), "ext:gnu_attributes",
                               "a type deduced from an expression that may "
                               "be of a typedef-name of another alignment");
    if (!alias->bytes)
        return done;
    SymbolAttributes of_type;
    of_type.alias_alignment = alias->bytes;
    if (!pointer && !variable.type().as_reference())
        if (auto natural = context.layout(type);
            natural && alias->bytes > natural->alignment)
            of_type.alignment = alias->bytes;
    if (pointer)
        context.carry_alignment(type, Context::Carried::Pointee);
    variable.add_symbol_attributes(context, of_type);
    return done;
}

/* [ext:gnu_attributes]: what the attributes ask of a variable's symbol
   (clang ignores nothrow on one, and gives constructor, target and
   gnu_inline to functions only) */
Checked DeclarationRules::variable_effects(Variable variable,
                                           const AttributeEffects &effects)
{
    const SymbolAttributes &asked = effects.symbol;
    if (effects.locks && effects.returns_lock &&
        !variable.scope().is_templated() &&
        variable.scope().kind() != ScopeKind::Class)
        if (Checked checked = lock_names(context, effects.locks); !checked)
            return checked;
    if (asked.before_main || asked.after_main || asked.target ||
        asked.gnu_inline || asked.nothrow || asked.no_specializations ||
        (asked.requests & function_requests))
        return no_effects(context, effects);
    if (asked.tls_model != ThreadModel::Unsaid && !variable.is_thread_local())
        return context.ill_formed(effects.at, "ext:gnu_attributes",
                                  "'tls_model' attribute only applies to "
                                  "thread-local variables");
    /* (an automatic variable has no symbol; register's asm label names a
       machine register) */
    bool automatic = variable.storage_duration() != StorageDuration::Static;
    if (effects.cleanup) {
        if (!automatic || !variable.scope().is_block())
            context.warning(context.location(effects.at), "ignored-attributes",
                            "'cleanup' attribute only applies to local "
                            "variables");
        else if (Checked checked = cleanup_of(variable, effects.cleanup);
                 !checked)
            return checked;
    }
    if (asked.asks(SymbolRequest::NoDestroy) &&
        variable.storage_duration() == StorageDuration::Automatic)
        return context.ill_formed(effects.at, "ext:gnu_attributes",
                                  "no_destroy attribute can only be applied to "
                                  "a variable with static or thread storage "
                                  "duration");
    if (asked.asks(SymbolRequest::ConstantInitialization)) {
        if (automatic)
            return context.ill_formed(
                effects.at, "ext:clang_require_constant_initialization",
                "'require_constant_initialization' attribute only applies "
                "to global variables");
        /* (checked here where the declaration has its initializer, else
           where it is defined, as constinit) */
        context.declared_constinit(variable);
        if (auto initializer = variable.initializer()) {
            InitializationRules initialization(
                context, {.kind = InitializedEntity::Kind::Variable,
                          .written = SyntaxElement()});
            if (Checked checked = initialization.check_constinit(
                    context.location(effects.at), variable, *initializer,
                    variable.where());
                !checked)
                return checked;
        }
    }
    if (asked.init_priority) {
        Type object = variable.type().element_type();
        /* ([temp.dep]: a specialization's is checked there) */
        bool file_scope = !variable.scope().is_block();
        if (!file_scope || variable.is_thread_local() ||
            (!object.as_class() && !object.is_dependent()))
            return context.ill_formed(effects.at, "ext:gnu_attributes",
                                      "can only use 'init_priority' attribute "
                                      "on file-scope definitions of objects of "
                                      "class type");
    }
    SymbolAttributes of_symbol = asked.without_alignment();
    if (automatic && asked.asks(SymbolRequest::InternalLinkage)) {
        context.warning(context.location(effects.at), "ignored-attributes",
                        "'internal_linkage' attribute on a non-static local "
                        "variable is ignored");
        of_symbol.take_back(SymbolRequest::InternalLinkage);
    }
    if (automatic)
        of_symbol.take_back(SymbolRequest::Uninitialized);
    else if (asked.asks(SymbolRequest::Uninitialized))
        context.warning(context.location(effects.at), "ignored-attributes",
                        "'uninitialized' attribute only applies to local "
                        "variables");
    if (automatic && asked.asm_label &&
        !context.names_register(*asked.asm_label))
        return context.ill_formed(effects.at, "ext:gnu_asm_labels",
                                  "unknown register name '{}' in asm",
                                  *asked.asm_label);
    /* (its register, where it is an operand of an asm) */
    if (automatic)
        of_symbol.asm_label = none_value;
    if (automatic && !(of_symbol == SymbolAttributes()))
        return no_effects(context, effects);
    if (asked.asks_alignment()) {
        /* (a variably sized array's alignment is its element's) */
        Type aligned = variable.type();
        while (aligned.is_variably_sized())
            aligned = aligned.as_array()->element();
        if (Checked checked = strict_enough(
                context, context.location(effects.at), asked, aligned);
            !checked)
            return checked;
    }
    /* [dcl.align]/6: "if any declaration of an entity has an
       alignment-specifier, every defining declaration of that entity shall
       specify an equivalent alignment" */
    SymbolAttributes before = variable.symbol_attributes();
    if (before.alignas_ && !asked.alignas_ && variable.is_defined())
        return context.not_yet(variable.where(), "dcl.align",
                               "a variable declared with and without an "
                               "alignment-specifier");
    if (before.alignas_ && asked.alignas_ &&
        before.alignment != asked.alignment)
        return context.ill_formed(
            effects.at, "dcl.align",
            "redeclaration has different alignment requirement ({} vs {})",
            ModelInteger{.value = asked.alignment},
            ModelInteger{.value = before.alignment});
    variable.add_symbol_attributes(context, asked);
    return done;
}

/* [dcl.fct]/12: a declarator that is no function declarator but gives its
   declarator-id a function type (a typedef-name's, `int (f)(int)`), as the
   function declarator of that type, its parameters unnamed */
DeclaratorMeaning
DeclarationRules::through_function_type(const DeclaratorMeaning &meaning)
{
    auto function = meaning.type.as_function_type();
    if (meaning.function || !function)
        return meaning;
    DeclaratorMeaning made = meaning;
    made.type = function->return_type();
    made.function = true;
    made.parameters =
        context.parameters_of(*function, context.location(meaning.id));
    return made;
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

/* [dcl.ref]/5: a reference's declaration has an initializer, where the
   declaration is not one of those excepted */
Checked DeclarationRules::reference_initialized(SyntaxElement id, Type type,
                                                bool initialized)
{
    if (!type.as_reference() || initialized)
        return done;
    return context.ill_formed(id, "dcl.ref",
                              "a reference without an initializer");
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

/* a function declarator's declaration */
Checked
DeclarationRules::function_declarator(const DeclaratorMeaning &meaning,
                                      const syntax::InitDeclaratorParts &parts,
                                      const DeclSpecifiers &specifiers)
{
    if (Checked checked = not_constinit(specifiers); !checked)
        return checked.failure();
    /* [dcl.fct]: no initializer is grammatical for a function, but the
       parse may still give one (= 0, = delete, = default) */
    if (parts.initializer) {
        return context.not_yet(parts.initializer, "dcl.fct.def",
                               "an initializer of a function declarator");
    }
    Analysed<Function> declared =
        function_declaration(meaning, meaning.type, specifiers);
    if (!declared)
        return declared.failure();
    context.used_by.entity = *declared;
    if (qualified_declarator &&
        declared->where() == context.location(meaning.id))
        return no_previous_declaration(meaning, true, false);
    /* [class.mfct]/1, but for an explicit specialization's declaration */
    if (qualified_declarator && !specialization_heads &&
        declared->scope().kind() == ScopeKind::Class)
        return context.ill_formed(meaning.id, "class.mfct",
                                  "out-of-line declaration of a member must "
                                  "be a definition");
    /* (its first declaration: where it was declared) */
    return noreturn_declared(meaning, specifiers.attributes,
                             Function(*declared),
                             declared->where() == context.location(meaning.id));
}

Checked DeclarationRules::noreturn_declared(const DeclaratorMeaning &meaning,
                                            SyntaxElement leading,
                                            Function function, bool first)
{
    /* [dcl.attr.noreturn]/1: "The first declaration of a function shall
       specify the noreturn attribute if any declaration of that function
       specifies the noreturn attribute." */
    SymbolAttributes asked = meaning.effects.symbol;
    /* ([impl.clang]: the first declaration's alone) */
    if (!first)
        asked.no_specializations = false;
    /* [impl.clang]: written at a definition outside the class template
       alone, a member function's instances do not have it */
    if (auto owner = function.member_of();
        owner && owner->is_pattern() && function.is_declared_outside() &&
        function.scope().kind() == ScopeKind::Class)
        asked = asked.without_visibility();
    if (Checked same = same_abi_tag(context, function, asked,
                                    context.location(meaning.id));
        !same)
        return same;
    function.add_symbol_attributes(context, asked);
    function.add_pragma_visibility(context, context.location(meaning.id));
    SymbolPragmaRules(context).declared(function);
    if (has_nonnull(context, leading) ||
        has_nonnull(context, meaning.attributes))
        function.mark_nonnull(context);
    NoreturnAttribute before = noreturn_attribute(context, leading);
    NoreturnAttribute after = noreturn_attribute(context, meaning.attributes);
    if (before.vendor || after.vendor)
        function.mark_noreturn(context);
    if (!before.standard && !after.standard)
        return done;
    if (first)
        function.mark_noreturn(context);
    else if (!function.is_noreturn())
        return context.ill_formed(meaning.id, "dcl.attr.noreturn",
                                  "function declared '[[noreturn]]' after "
                                  "its first declaration");
    return done;
}

/* [dcl.inline]/2: "A function declaration ... with an inline specifier
   declares an inline function" */
Analysed<Function>
DeclarationRules::function_declaration(const DeclaratorMeaning &meaning,
                                       Type returns,
                                       const DeclSpecifiers &specifiers)
{
    auto declared = function_entity(meaning, returns, specifiers);
    if (declared && declared->member_of())
        Function(*declared).mark_declared_outside(context);
    if (!declared || !specifiers.inline_)
        return declared;
    /* [dcl.inline]/5: "If a definition of a function or variable is
       reachable at the point of its first declaration as inline, the
       program is ill-formed" */
    if (declared->is_defined() && !declared->is_inline())
        return context.ill_formed(meaning.id, "dcl.inline",
                                  "inline declaration of '{}' follows "
                                  "non-inline definition",
                                  declared->name());
    if (declared->object_class())
        Function(*declared).mark_inline_out_of_class(context);
    else
        Function(*declared).mark_inline(context);
    return declared;
}

/* [over.load]/1, [temp.over.link]/5: one parameter-type-list; a dependent
   expression written again (`W<L>`, `int (&)[L]` in a member's definition
   outside its class) is another node, so the types are compared as written
   alike */
static bool same_parameter_list(Context &context, ParameterList earlier,
                                ParameterList later)
{
    if (earlier == later)
        return true;
    /* (lists of no dependent type differ by more than their types:
       [ext:gnu_attributes]'s pass_object_size) */
    bool dependent = false;
    for (Parameter parameter : later)
        dependent = dependent || parameter.type.is_dependent();
    if (!dependent)
        return false;
    Type nothing = Type::fundamental(FundamentalType::Void);
    return TemplateRules(context).equivalent(
               FunctionSignature{.returns = nothing,
                                 .parameters = earlier,
                                 .constraints = {}},
               FunctionSignature{.returns = nothing,
                                 .parameters = later,
                                 .constraints = {}}) == Equivalence::Same;
}

/* a function a declarator declares, with what its declaration says of it */
struct DeclarationRules::WrittenFunction {
    const DeclaratorMeaning &meaning;
    const DeclSpecifiers &specifiers;
    Type returns;
    ParameterList parameters;
    Name name;
    /* (not a class member's, whose static is another) */
    bool static_ = false;
};

/* [dcl.fct]/6: "A function type with a cv-qualifier-seq or a
   ref-qualifier (including a type named by typedef-name ([dcl.typedef],
   [temp.param])) shall appear only as: the function type for a
   non-static member function, ..." */
Checked DeclarationRules::no_object_qualifiers(const DeclaratorMeaning &meaning,
                                               Type returns)
{
    SyntaxElement id = meaning.id;
    if (meaning.parameters.of_object() && !meaning.object_cv_written) {
        auto function = function_type(id, returns, meaning.parameters);
        if (!function)
            return function.failure();
        return unqualified_function(id, *function,
                                    "non-member function of type")
            .failure();
    }
    if (meaning.parameters.of_object())
        return context.ill_formed(meaning.object_cv_written, "dcl.fct",
                                  "non-member function cannot have '{}' "
                                  "qualifier",
                                  meaning.parameters.object_qualifiers());
    return done;
}

/* [basic.start.main]: whether the function is main, declared as it may be */
Analysed<bool> DeclarationRules::declares_main(const WrittenFunction &written)
{
    SyntaxElement id = written.meaning.id;
    MainFunction main(context);
    if (!main.names(id))
        return false;
    if (Checked checked =
            main.check_return_type(context.location(id), written.returns);
        !checked)
        return checked.failure();
    /* [basic.start.main]/3: "A program that ... declares main to be
       inline, static, or constexpr is ill-formed" (consteval too: an
       immediate function cannot be called at run time) */
    if (written.specifiers.constexpr_.kind != ConstexprKind::None)
        return context.ill_formed(written.specifiers.constexpr_.at,
                                  "basic.start.main",
                                  "main declared constexpr or consteval");
    if (written.static_)
        return context.ill_formed(written.specifiers.storage.at,
                                  "basic.start.main", "main declared static");
    if (written.specifiers.inline_)
        return context.ill_formed(written.specifiers.inline_,
                                  "basic.start.main",
                                  "'main' is not allowed to be declared "
                                  "inline");
    if (Checked checked =
            main.check_parameters(context.location(id), written.parameters);
        !checked)
        return checked.failure();
    return true;
}

/* [over.dcl]/1: the function that `previous`, found by `entry` in the same
   region, and `written` both declare; none: they are overloads, or the
   function hides it */
Analysed<Optional<Function>>
DeclarationRules::same_function(const WrittenFunction &written,
                                Declaration previous, LookupEntry entry)
{
    SyntaxElement id = written.meaning.id;
    const Optional<Function> different = none_value;
    /* [namespace.udecl]/14: a function a using-declaration introduced
       is overloaded by one of another parameter-type-list; of the same
       the program is ill-formed (clang's words) */
    bool introduced = entry.is_using();
    if (introduced) {
        auto function = previous.as_function();
        auto t = previous.as_template();
        if ((function && !(function->parameters() == written.parameters)) ||
            (t && t->templated() == DeclarationKind::Function))
            return different;
        /* [dcl.link]/6: one function with C language linkage, whatever
           the namespaces */
        bool c_function = function && context.c_linkage() &&
                          function->has_c_language_linkage();
        if (!c_function && !previous.as_class() && !previous.as_enumeration())
            return using_conflict(context, context.location(id), entry);
    }
    /* [basic.scope.declarative]/4: declarations of one name in one
       declarative region "shall all refer to the same entity, or all
       refer to functions and function templates" */
    /* [basic.scope.hiding]/2: the function's name hides a class's or
       enumeration's */
    if (previous.as_class() || previous.as_enumeration())
        return different;
    /* [temp.over.link]/1: a function and a function template of one
       name are always two, overloads of each other */
    if (auto earlier = previous.as_template())
        if (earlier->templated() == DeclarationKind::Function)
            return different;
    auto function = previous.as_function();
    if (!function)
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    /* [over.load]/1: another parameter-type-list, an overload;
       [class.conv.fct]/1: another type, another conversion function */
    if (!same_parameter_list(context, function->parameters(),
                             written.parameters) ||
        (written.name.is_conversion() &&
         !(function->declared_return_type() == written.returns))) {
        /* [dcl.link]/6: one function has the name with C language
           linkage */
        if (context.c_linkage() && !written.static_ && !introduced &&
            !written.meaning.effects.symbol.overloadable &&
            !Declaration(*function).symbol_attributes().overloadable &&
            function->has_c_language_linkage() &&
            !Declaration(*function).has_internal_linkage()) {
            Failed failed = context.ill_formed(
                id, "dcl.link", "conflicting types for '{}'", written.name);
            context.note(function->where(), "previous declaration is here");
            return failed;
        }
        return different;
    }
    auto same_constraints = same_constraint(*function, written.meaning);
    if (!same_constraints)
        return same_constraints.failure();
    if (!*same_constraints)
        return different;
    return function;
}

/* [basic.link]/11: `written` declares `earlier` again: what the two shall
   agree on */
Checked DeclarationRules::redeclared_function(const WrittenFunction &written,
                                              Function earlier)
{
    SyntaxElement id = written.meaning.id;
    if (!written.static_)
        if (Checked same = LinkageRules(context).redeclared(id, earlier); !same)
            return same;
    /* [temp.over.link]/5: a return type written alike is the same one,
       whose dependent expressions are not the same nodes (a member of a
       class template, declared out of it) */
    bool same_return = earlier.declared_return_type() == written.returns;
    if (!(earlier.return_type() == written.returns) &&
        earlier.return_type().is_dependent() &&
        written.returns.is_dependent()) {
        Equivalence alike = TemplateRules(context).equivalent(
            earlier.return_type(), written.returns);
        if (alike == Equivalence::Unknown)
            return context.not_yet(id, "temp.over.link",
                                   "a redeclaration whose return type has "
                                   "this dependent expression");
        same_return = same_return || alike == Equivalence::Same;
    }
    /* [over.load]/2.1: "Function declarations that differ only in the
       return type ... cannot be overloaded" */
    if (!same_return && !return_unknown)
        return context.ill_formed(id, "over.load",
                                  "functions that differ only in their "
                                  "return type cannot be overloaded");
    if (Checked same = same_constexpr(context, id, earlier,
                                      written.specifiers.constexpr_.kind);
        !same)
        return same;
    /* [dcl.fct]/8: "the exception specification ... are part of the
       function type"; [basic.link]/11: "the types specified by all
       declarations referring to a given variable or function shall be
       identical" */
    if (Checked same = same_exception_specification(
            id, earlier, written.parameters,
            written.meaning.effects.symbol.nothrow);
        !same)
        return same;
    /* [ext:gnu_attributes]: a later declaration may leave the calling
       convention out, the type being the first one's, but add none */
    if (CallingConvention asked = written.parameters.declared().convention;
        asked != CallingConvention::Standard &&
        asked != earlier.parameters().declared().convention) {
        Failed failed = context.ill_formed(
            id, "ext:gnu_attributes",
            "function declared '{}' here was previously declared without "
            "calling convention",
            convention_attribute(asked));
        context.note(earlier.where(), "previous declaration is here");
        return failed;
    }
    /* [dcl.stc]/6: "each declaration declaring ... the same
       overloading of a function name shall imply the same linkage"
       (one without static keeps the earlier's: [basic.link]/3.1) */
    if (written.static_ && !earlier.has_internal_linkage())
        return context.ill_formed(id, "dcl.stc",
                                  "a static declaration after a "
                                  "non-static one");
    /* [basic.def]/1: a redeclaration of the function (its parameters
       are kept: a definition's names are its own) */
    if (Checked merged = merge_default_arguments(context, earlier,
                                                 written.meaning.parameters);
        !merged)
        return merged;
    if (Checked again = redeclared_in_module(context, id, earlier); !again)
        return again;
    return done;
}

/* [namespace.memdef]/3: `written` introduces the name of `hidden`, a function
   a friend declaration first declared */
Checked DeclarationRules::revealed_friend(const WrittenFunction &written,
                                          Function hidden)
{
    SyntaxElement id = written.meaning.id;
    if (Checked same = LinkageRules(context).redeclared(id, hidden); !same)
        return same;
    /* [dcl.fct.default]/4: "that declaration shall be a definition and
       shall be the only declaration of the function ... in the
       translation unit" (clang's words) */
    bool defaulted = false;
    for (Parameter parameter : hidden.parameters())
        defaulted = defaulted || parameter.has_default;
    if (defaulted && hidden.is_defined()) {
        Failed failed = context.ill_formed(
            id, "dcl.fct.default",
            "friend declaration specifying a default argument must be the "
            "only declaration");
        context.note(hidden.where(), "previous declaration is here");
        return failed;
    }
    if (!(hidden.declared_return_type() == written.returns) && !return_unknown)
        return context.ill_formed(id, "over.load",
                                  "functions that differ only in their "
                                  "return type cannot be overloaded");
    if (Checked same = same_constexpr(context, id, hidden,
                                      written.specifiers.constexpr_.kind);
        !same)
        return same;
    if (written.static_)
        return context.ill_formed(id, "dcl.stc",
                                  "a static declaration after a "
                                  "non-static one");
    if (Checked same = same_exception_specification(
            id, hidden, written.parameters,
            written.meaning.effects.symbol.nothrow);
        !same)
        return same;
    if (Checked merged = merge_default_arguments(context, hidden,
                                                 written.meaning.parameters);
        !merged)
        return merged;
    context.reveal(hidden);
    return done;
}

/* `written` declares a function the region has none of */
Analysed<Function>
DeclarationRules::first_declared_function(const WrittenFunction &written,
                                          bool is_main)
{
    SyntaxElement id = written.meaning.id;
    /* [dcl.meaning]/3: a qualified one that redeclares none is in error (the
       caller says so): no overload beside those there are */
    if (qualified_declarator && context.declarations_here(written.name).first())
        return context.declare_hidden_function(
            context.scope(), context.location(id), written.name,
            written.returns, written.meaning.parameters,
            written.specifiers.constexpr_.kind);
    if (!written.static_)
        if (Checked checked =
                LinkageRules(context).c_conflict(id, written.name, true);
            !checked)
            return checked.failure();
    Function declared = context.declare_function(
        context.location(id), written.name, written.returns,
        written.meaning.parameters, is_main, written.specifiers.constexpr_.kind,
        written.static_);
    if (!written.static_) {
        LinkageRules(context).declared(declared);
        LinkageRules(context).c_declared(declared);
    }
    AllocationRules(context).recognize(declared);
    if (context.c_linkage()) {
        size_t length = 0;
        const char *spelled = context.spelling(written.name, &length);
        declared.mark_header_instruction(
            context, x86_header_operation({spelled, length}, declared));
        if (std::string_view(spelled, length) == "memcpy" &&
            context.builtin_memcpy() && is_memcpy(context, declared))
            declared.mark_library_builtin(context, BuiltinId::MemCpy);
    }
    if (Checked merged = merge_default_arguments(context, declared,
                                                 written.meaning.parameters);
        !merged)
        return merged.failure();
    return declared;
}

Analysed<Function>
DeclarationRules::function_entity(const DeclaratorMeaning &meaning,
                                  Type returns,
                                  const DeclSpecifiers &specifiers)
{
    SyntaxElement id = meaning.id;
    if (specifiers.auto_storage)
        return context.ill_formed(specifiers.auto_storage, "dcl.stc",
                                  "illegal storage class on function");
    bool static_ = specifiers.storage.kind == StorageClass::Static;
    if (Checked checked = not_thread_local(specifiers); !checked)
        return checked.failure();
    /* [dcl.stc]/8: mutable only on a non-static data member */
    if (specifiers.storage.kind == StorageClass::Mutable)
        return context.ill_formed(specifiers.storage.at, "dcl.stc",
                                  "a mutable function");
    /* [dcl.stc]/4: "There can be no static function declarations within a
       block" */
    if (static_ && context.scope().is_block())
        return context.ill_formed(specifiers.storage.at, "dcl.stc",
                                  "a static function declared in a block");
    if (context.scope().is_block())
        return block_function(meaning, returns, specifiers);
    Optional<Declaration> owner = context.scope().owner();
    bool member = owner && owner->as_class();
    /* [class.static.mfct]/... (clang: "'static' can only be specified
       inside the class definition"): a member declared out of its class
       ([dcl.stc]/4 has static on class members alone) */
    if (member) {
        storage_outside_class(specifiers, *owner->as_class(),
                              DeclarationKind::Function);
        static_ = false;
    } else if (Checked checked = no_object_qualifiers(meaning, returns);
               !checked)
        return checked.failure();
    Name name = declared_name(meaning);
    ParameterList parameters = context.parameter_list(meaning.parameters);
    WrittenFunction written{.meaning = meaning,
                            .specifiers = specifiers,
                            .returns = returns,
                            .parameters = parameters,
                            .name = name,
                            .static_ = static_};
    auto is_main = declares_main(written);
    if (!is_main)
        return is_main.failure();
    if (name.is_allocation() && !member)
        if (Checked checked = AllocationRules(context).declaration(
                id, name, returns, parameters, static_, specifiers.inline_);
            !checked)
            return checked.failure();
    bool refused = false;
    if (name.is_operator() || name.is_literal_operator())
        /* (one ill-formed is declared too: [impl.clang], the calls of it are
           no errors of their own) */
        if (Checked checked = operator_function(context.location(id), name,
                                                parameters, member, false);
            !checked) {
            if (checked.failure().why != Failure::Diagnosed)
                return checked.failure();
            refused = true;
        }
    LookupResult here = context.declarations_here(name);
    for (auto entry = here.begin(); entry != here.end(); ++entry) {
        auto same = same_function(written, *entry, entry.entry());
        if (!same)
            return same.failure();
        if (!*same)
            continue;
        if (Checked checked = redeclared_function(written, **same); !checked)
            return checked.failure();
        return **same;
    }
    if (auto hidden =
            context.hidden_friend(context.scope(), name, parameters)) {
        if (Checked checked = revealed_friend(written, *hidden); !checked)
            return checked.failure();
        return *hidden;
    }
    auto first = first_declared_function(written, *is_main);
    if (first && refused) {
        Function ill_formed = *first;
        ill_formed.mark_refused(context);
    }
    return first;
}

/* [ext:gnu_library_builtins]: of the C library's signature, void
   *(void *, const void *, size_t) */
static bool is_memcpy(Context &context, Function declared)
{
    ParameterList parameters = declared.parameters();
    if (parameters.size() != 3 || parameters.variadic())
        return false;
    Type pointer = context.pointer_to(Type::fundamental(FundamentalType::Void));
    Type source = context.pointer_to(context.qualified(
        Type::fundamental(FundamentalType::Void), {.const_ = true}));
    const std::array<Type, 3> wanted = {pointer, source,
                                        Type::fundamental(context.size_type())};
    uint32_t i = 0;
    bool same = declared.return_type() == pointer;
    for (Parameter parameter : parameters)
        same = parameter.type.unqualified() == wanted[i++] && same;
    return same;
}

Checked defaults_to_the_end(Context &context, ParameterList parameters)
{
    Failures failed;
    /* /4: "In a given function declaration, each parameter subsequent to a
       parameter with a default argument shall have a default argument
       supplied in this or a previous declaration, unless the parameter was
       expanded from a parameter pack, or shall be a function parameter
       pack." */
    bool defaulted = false;
    for (Parameter parameter : parameters) {
        if (defaulted && !parameter.has_default &&
            !parameter.type.as_pack_expansion())
            failed.add(
                context.ill_formed(parameter.where, "dcl.fct.default",
                                   "missing default argument on parameter"));
        defaulted = defaulted || parameter.has_default;
    }
    if (failed)
        return failed.failed();
    return done;
}

Checked merge_default_arguments(Context &context, Function function,
                                FunctionParameters redeclared)
{
    Failures failed;
    if (Checked added = add_default_arguments(context, function, redeclared);
        !added)
        failed.add(added.failure());
    if (Checked all = defaults_to_the_end(context, function.parameters()); !all)
        failed.add(all.failure());
    if (failed)
        return failed.failed();
    return done;
}

Checked add_default_arguments(Context &context, Function function,
                              FunctionParameters redeclared)
{
    ParameterList kept = function.parameters();
    ParameterList added = context.parameter_list(redeclared);
    auto given = added.begin();
    uint32_t i = 0;
    /* (each parameter's errors are its own) */
    Failures failed;
    for (Parameter parameter : kept) {
        Parameter later = *given;
        ++given;
        uint32_t at = i++;
        /* (the function's own list: nothing to add) */
        if (!later.has_default ||
            later.default_argument == parameter.default_argument)
            continue;
        if (parameter.has_default) {
            failed.add(context.ill_formed(later.where, "dcl.fct.default",
                                          "redefinition of default argument"));
            continue;
        }
        /* /6: "Default arguments for a member function of a class template
           shall be specified on the initial declaration of the member
           function within the class template." */
        if (context.nesting.member_defined &&
            Declaration(function).is_pattern()) {
            failed.add(context.ill_formed(later.where, "dcl.fct.default",
                                          "a default argument added outside "
                                          "the class template"));
            continue;
        }
        context.set_default_argument(function, at, later.default_argument);
    }
    if (failed)
        return failed.failed();
    return done;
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

Checked DeclarationRules::same_exception_specification(SyntaxElement id,
                                                       Function earlier,
                                                       ParameterList later,
                                                       bool nothrow)
{
    TemplateRules templates(context);
    /* (a friend's, which waits for the class it is in) */
    if (later.exception_state() == ExceptionState::Unparsed &&
        deferred_members &&
        deferred_members->redeclares(id, earlier, later.declared()))
        return done;
    if (Checked known = templates.exception_needed(earlier); !known)
        return known.failure();
    ParameterList first = earlier.parameters();
    bool known = first.exception_state() == ExceptionState::Known;
    bool later_known = later.exception_state() == ExceptionState::Known;
    if (known && later_known) {
        /* [impl.clang]: <mm_malloc.h> declares glibc's posix_memalign again
           without its noexcept: a function of C a system header declared, or
           a builtin, keeps its specification */
        if (first.non_throwing() && !later.non_throwing() &&
            Declaration(earlier).has_c_language_linkage() &&
            (context.in_system_header(earlier.where()) ||
             is_library_function(context, earlier.name())))
            return done;
        /* (a defaulted one's is what it calls: [except.spec]/8) */
        bool non_throwing = first.non_throwing();
        if (earlier.is_defaulted())
            non_throwing = sema2::non_throwing(earlier);
        /* ([ext:gnu_attributes]: the attribute says it as noexcept does, and
           a later declaration may leave it out) */
        if (!later.non_throwing() && !nothrow &&
            earlier.symbol_attributes().nothrow && !non_throwing) {
            context.extension_warning(context.location(id),
                                      "missing-exception-spec",
                                      "'{}' is missing exception specification "
                                      "'__attribute__((nothrow))'",
                                      Declaration(earlier));
            context.note(earlier.where(), "previous declaration is here");
            return done;
        }
        non_throwing = non_throwing || earlier.symbol_attributes().nothrow;
        if (non_throwing != (later.non_throwing() || nothrow))
            return exception_specification_mismatch(context, id, earlier);
        return done;
    }
    if (first.exception_state() == ExceptionState::Dependent &&
        later.exception_state() == ExceptionState::Dependent) {
        /* [temp.over.link]/5: equivalent expressions */
        switch (templates.equivalent(first.dependent_exception(),
                                     later.dependent_exception())) {
        case Equivalence::Same:
            return done;
        case Equivalence::Different:
            return exception_specification_mismatch(context, id, earlier);
        case Equivalence::Unknown:
            return context.not_yet(id, "except.spec",
                                   "a redeclaration with this dependent "
                                   "exception specification");
        }
    }
    if ((known && later.exception_state() == ExceptionState::Dependent) ||
        (later_known && first.exception_state() == ExceptionState::Dependent))
        return exception_specification_mismatch(context, id, earlier);
    return ExpressionRules(context).exception_unknown(context.location(id),
                                                      earlier);
}

/* clang's messages of a redeclaration whose exception specification is
   not the earlier one's */
static Failed exception_specification_mismatch(Context &context,
                                               SyntaxElement id,
                                               Function earlier)
{
    Failed failed = Failed();
    if (earlier.parameters().exception_state() == ExceptionState::Known &&
        earlier.parameters().non_throwing())
        failed = context.ill_formed(
            id, "except.spec",
            "'{}' is missing exception specification 'noexcept'",
            Declaration(earlier));
    else
        failed = context.ill_formed(id, "except.spec",
                                    "exception specification in declaration "
                                    "does not match previous {}",
                                    "declaration");
    context.note(earlier.where(), "previous declaration is here");
    return failed;
}

/* [dcl.init]/7: "If a program calls for the default-initialization
   of an object of a const-qualified type T, T shall be a const-default-
   constructible class type or array thereof" */
Checked DeclarationRules::const_initialized(Context &context, Location at,
                                            Type type,
                                            ConstexprKind constexpr_kind)
{
    if (!type.is_const() || type.is_dependent())
        return done;
    auto class_ = type.element_type().as_class();
    /* (clang names the missing constructor for a class object, not for an
       array of them) */
    /* (one without any is the initialization's to report) */
    if (class_ && type.as_class() &&
        !class_->default_constructor_is_implicit() &&
        !class_->is_const_default_constructible())
        return done;
    if (class_ && type.as_class() && !class_->is_const_default_constructible())
        return context.ill_formed(
            at, "dcl.init",
            "default initialization of an object of const type '{}' "
            "without a user-provided default constructor",
            type);
    /* ([dcl.constexpr]/10 has a constexpr one) */
    if ((!class_ && constexpr_kind != ConstexprKind::Constexpr) ||
        (class_ && !class_->is_const_default_constructible()))
        return context.ill_formed(at, "dcl.init",
                                  "default initialization of an object of "
                                  "const type '{}'",
                                  type);
    return done;
}

Checked DeclarationRules::constexpr_variable(SyntaxElement id, Type type,
                                             ConstexprSpecifier constexpr_,
                                             bool initialized)
{
    /* [dcl.constexpr]/1: "The consteval specifier shall be applied only
       to the declaration of a function or function template." */
    if (constexpr_.kind == ConstexprKind::Consteval) {
        return context.ill_formed(constexpr_.at, "dcl.constexpr",
                                  "a consteval variable");
    }
    /* [dcl.constexpr]/10: "Such an object shall have literal type and
       shall be initialized" */
    if (constexpr_.kind == ConstexprKind::Constexpr)
        if (Checked literal = InitializationRules(context).literal_type(
                context.location(id), type);
            !literal)
            return literal;
    /* (an object of class type is initialized by its default constructor,
       [dcl.init]/7) */
    Type element = type.element_type();
    if (constexpr_.kind == ConstexprKind::Constexpr && !initialized &&
        !element.as_class() && !type.is_dependent()) {
        return context.ill_formed(
            id, "dcl.constexpr",
            "constexpr variable '{}' must be initialized by a constant "
            "expression",
            context.name(id));
    }
    return done;
}

Analysed<Variable>
DeclarationRules::variable_definition(SyntaxElement id, Type type,
                                      const DeclSpecifiers &specifiers,
                                      SyntaxElement initializer)
{
    Analysed<Variable> defined =
        variable_defined(id, type, specifiers, initializer);
    if (defined && specifiers.placeholder)
        if (Checked kept = deduced_alias(*defined); !kept)
            return kept.failure();
    return defined;
}

/* [basic.def.odr]/1: `id` defined again in its block (clang's words) */
static Failed redefinition(Context &context, SyntaxElement id,
                           Location previous)
{
    Failed failed = context.ill_formed(
        id, "basic.def.odr", "redefinition of '{}'", context.name(id));
    context.note(previous, "previous definition is here");
    return failed;
}

/* [dcl.stc]/1: "If thread_local appears in any declaration of a variable it
   shall be present in all declarations of that entity" (clang's words) */
Checked DeclarationRules::thread_redeclared(const DeclSpecifiers &specifiers,
                                            SyntaxElement id, Variable earlier)
{
    Name name = context.name(id);
    if (earlier.is_thread_local() && !specifiers.thread_)
        return context.ill_formed(id, "dcl.stc",
                                  "non-thread-local declaration of '{}' "
                                  "follows thread-local declaration",
                                  name);
    if (!earlier.is_thread_local() && specifiers.thread_)
        return context.ill_formed(id, "dcl.stc",
                                  "thread-local declaration of '{}' "
                                  "follows non-thread-local declaration",
                                  name);
    if (specifiers.thread_storage() == earlier.thread_storage())
        return done;
    /* [ext:gnu_thread_local]: nor another kind (clang's words) */
    const char *own = "static";
    const char *before = "dynamic";
    if (specifiers.thread_storage() == ThreadStorage::Dynamic)
        std::swap(own, before);
    return context.ill_formed(
        id, "ext:gnu_thread_local",
        "thread-local declaration of '{}' with {} initialization "
        "follows declaration with {} initialization",
        name, own, before);
}

Analysed<Variable>
DeclarationRules::variable_defined(SyntaxElement id, Type type,
                                   const DeclSpecifiers &specifiers,
                                   SyntaxElement initializer)
{
    ClosureIndex closures = context.next_closure();
    DeducedVariable deduced{.type = type};
    if (type.as_deduced_class() || type.has_placeholder()) {
        auto known = deduced_variable(id, type, specifiers, initializer);
        if (!known)
            return known.failure();
        deduced = *known;
        type = deduced.type;
    }
    const ObjectDeclaration object =
        object_declaration(id, specifiers, initializer);
    if (Checked checked = object_specifiers(object); !checked)
        return checked.failure();
    /* [basic.link]/6: a block-scope extern declaration names a member of
       the innermost enclosing namespace */
    if (object.block && object.extern_) {
        /* (clang's words) */
        if (initializer)
            return context.ill_formed(id, "dcl.init",
                                      "declaration of block scope identifier "
                                      "with linkage cannot have an "
                                      "initializer");
        return block_variable(id, type);
    }
    /* [basic.start.main]/3: "A program that declares a variable main at
       global scope ... is ill-formed" */
    MainFunction main(context);
    if (main.names(id))
        return context.ill_formed(id, "basic.start.main",
                                  "a variable named 'main' at global scope");
    auto bounded = variable_bound(object, type);
    if (!bounded)
        return bounded.failure();
    type = *bounded;
    if (Checked checked = object_type(object, type); !checked)
        return checked.failure();
    auto redundant = redundant_redeclaration(object, type);
    if (!redundant)
        return redundant.failure();
    if (*redundant)
        return **redundant;
    /* (a constexpr object is const, [dcl.constexpr]/10) */
    if (object.is_constexpr() && !type.as_reference())
        type = context.qualified(type, {.const_ = true});
    if (Checked checked = initializer_required(object, type); !checked)
        return checked.failure();
    if (Checked checked = parameter_not_redeclared(id); !checked)
        return checked.failure();
    if (Checked checked = controlling_not_redeclared(id); !checked)
        return checked.failure();
    auto earlier = earlier_variable(object);
    if (!earlier)
        return earlier.failure();
    Analysed<Variable> declared = Failed();
    if (*earlier)
        declared = redeclared_variable(object, type, **earlier);
    else
        declared = first_declared(object, type);
    if (!declared || (*earlier && !object.defines))
        return declared;
    if (deduced.later) {
        if (Checked checked = expanded(context, *deduced.initial,
                                       deduced.initial->where(), "initializer");
            !checked)
            return checked.failure();
        context.deduced_when_instantiated(*declared, *deduced.later);
        context.initialize_variable(*declared, *deduced.initial);
        return declared;
    }
    if (!initializer)
        return default_initialized(object, type, *declared);
    auto initialized =
        initialized_variable(object, type, *declared, deduced.initial);
    /* [abi:closure-types]: "the initializers of inline or templated
       variables" */
    bool constexpr_member =
        declared->is_constexpr() && context.scope().kind() == ScopeKind::Class;
    if (initialized && (declared->is_inline() || constexpr_member))
        context.closures_written_in(closures, *declared, 0);
    if (!initialized)
        return initialized.failure();
    return destroyed(id, *declared);
}

/* [dcl.type.auto.deduct]/2.1: a variable's placeholder is replaced by the
   type deduced from its initializer, analysed once, here */
Analysed<DeclarationRules::DeducedVariable>
DeclarationRules::deduced_variable(SyntaxElement id, Type type,
                                   const DeclSpecifiers &specifiers,
                                   SyntaxElement initializer)
{
    if (type.as_deduced_class()) {
        auto deduced =
            deduced_class_variable(id, type, specifiers, initializer);
        if (!deduced)
            return deduced.failure();
        DeducedVariable known{.type = deduced->replacement,
                              .initial = deduced->initial};
        if (known.type.is_dependent())
            known.later = type;
        return known;
    }
    Restore<Optional<Context::Deducing>> deducing(
        context.deducing,
        Context::Deducing{.name = context.name(id), .scope = context.scope()});
    EnteredScope in_head(context, member_head.value_or(context.scope()));
    auto initial =
        placeholder_initializer(id, specifiers.placeholder, initializer);
    if (!initial)
        return initial.failure();
    auto deduced = deduced_type(id, type, *initial);
    if (!deduced)
        return deduced.failure();
    /* [dcl.spec.auto]/7: "if the type that replaces the
       placeholder type is not the same in each deduction, the program
       is ill-formed": U, not the variables' types */
    /* ([temp.dep.type]: a dependent one is compared at
       instantiation) */
    if (specifiers.first_deduced && !specifiers.first_deduced->is_dependent() &&
        !deduced->replacement.is_dependent() &&
        !(*specifiers.first_deduced == deduced->replacement))
        return context.ill_formed(
            specifiers.placeholder, "dcl.spec.auto",
            "'auto' deduced as '{}' in declaration of '{}' and deduced "
            "as '{}' in declaration of '{}'",
            *specifiers.first_deduced, context.name(specifiers.first_id),
            deduced->replacement, context.name(id));
    specifiers.first_deduced = deduced->replacement;
    specifiers.first_id = id;
    DeducedVariable known{.type = deduced->completed, .initial = *initial};
    /* [temp.dep.expr]/3: the variable of a type-dependent initializer is
       deduced by each instantiation, from the initializer as it is */
    if (known.type.is_dependent())
        known.later = type;
    return known;
}

DeclarationRules::ObjectDeclaration
DeclarationRules::object_declaration(SyntaxElement id,
                                     const DeclSpecifiers &specifiers,
                                     SyntaxElement initializer)
{
    Optional<Declaration> owner = context.scope().owner();
    ObjectDeclaration object{
        .id = id,
        .name = context.name(id),
        .initializer = initializer,
        .specifiers = specifiers,
        .block = context.scope().is_block(),
        .static_ = specifiers.storage.kind == StorageClass::Static,
        /* [dcl.link]/8: "A declaration directly contained in a
           linkage-specification is treated as if it contains the extern
           specifier" */
        .extern_ = specifiers.storage.kind == StorageClass::Extern ||
                   (context.linkage_directly() &&
                    context.scope().kind() == ScopeKind::Namespace),
        .inline_ = static_cast<bool>(specifiers.inline_),
        .class_member = owner && owner->as_class(),
        .in_class = initialized_in_class(id)};
    /* [ext:microsoft_declspec]: a dllimport variable without an
       initializer is declared, not defined */
    if (imported_declaration && !initializer && !object.static_)
        object.extern_ = true;
    /* [dcl.pre]/11: "An object declaration, however, is also a definition
       unless it contains the extern specifier and has no initializer";
       [class.static.data]/3: "The declaration of a non-inline static data
       member in its class definition is not a definition" (a constexpr
       one is inline, [dcl.constexpr]/1) */
    object.defines = !object.extern_ || initializer;
    if (static_member_declaration)
        object.defines = object.has_constexpr() || object.inline_;
    return object;
}

/* the specifiers a variable of this scope may not have */
Checked DeclarationRules::object_specifiers(const ObjectDeclaration &object)
{
    const DeclSpecifiers &specifiers = object.specifiers;
    /* [dcl.constexpr]/1: "The constexpr specifier shall be applied only to
       the definition of a variable or variable template" */
    if (object.has_constexpr() && !object.defines)
        return context.ill_formed(object.id, "dcl.constexpr",
                                  "constexpr variable declaration must be a "
                                  "definition");
    if (!object.block)
        return done;
    /* [dcl.inline]/4: "The inline specifier shall not appear on a block
       scope declaration" */
    if (object.inline_)
        return context.ill_formed(specifiers.inline_, "dcl.inline",
                                  "inline declaration of '{}' not allowed "
                                  "in block scope",
                                  object.name);
    /* [dcl.constinit]/1: "The constinit specifier shall be applied only to a
       declaration of a variable with static or thread storage duration" */
    if (!object.static_ && !object.extern_ && !specifiers.thread_ &&
        specifiers.constinit_)
        return context.ill_formed(specifiers.constinit_, "dcl.constinit",
                                  "local variable cannot be declared "
                                  "'constinit'");
    return done;
}

/* the type with the array bound the declaration gives it: a variable one
   that folds, an earlier declaration's */
Analysed<Type> DeclarationRules::variable_bound(const ObjectDeclaration &object,
                                                Type type)
{
    SyntaxElement id = object.id;
    /* [ext:clang_vla] a variably sized array is an automatic variable's,
       never initialized (but for a bound that folds): clang's errors */
    if (type.is_variably_sized()) {
        if (!object.block)
            return context.ill_formed(id, "ext:clang_vla",
                                      "variable length array declaration not "
                                      "allowed at file scope");
        if (object.static_)
            return context.ill_formed(id, "ext:clang_vla",
                                      "variable length array declaration "
                                      "cannot have 'static' storage duration");
        if (object.has_constexpr())
            return context.not_yet(id, "ext:clang_vla",
                                   "a constexpr variable length array");
        if (object.initializer) {
            auto array = type.as_array();
            Optional<uint32_t> folded;
            if (array->is_variable() && !array->element().is_variably_sized())
                folded =
                    folded_bound(context.expression(array->variable_bound()));
            if (!folded)
                return context.ill_formed(
                    bound_of(context, type).where(), "ext:clang_vla",
                    "variable-sized object may not be initialized");
            context.extension_warning(
                context.location(id), "gnu-folding-constant",
                "variable length array folded to constant array "
                "as an extension");
            type = context.array_of(array->element(), folded);
        }
    }
    if (object.block && !object.static_ && !object.extern_ &&
        type.element_type().qualifiers().space)
        return context.ill_formed(id, "ext:clang_address_space",
                                  "automatic variable qualified with an "
                                  "address space");
    /* (a name with linkage of such a type) */
    if ((!object.block || object.extern_) && type.is_variably_modified())
        return context.not_yet(id, "ext:clang_vla",
                               "a declaration with linkage of a variably "
                               "modified type");
    /* [dcl.array]/3: "the bound ... can also be omitted ... if the
       declaration is preceded by a declaration of the same entity that
       specifies the bound ... the omitted bound is taken to be the same
       as in that earlier declaration" */
    if (!object.block && type.as_array())
        return earlier_bound(context, id, type, object.is_constexpr());
    return type;
}

/* whether the declaration may be of an object or reference of `type`: what
   its storage class does not allow is reported, and a class `type` is
   instantiated, whose object this defines */
Checked DeclarationRules::object_type(const ObjectDeclaration &object,
                                      Type type)
{
    SyntaxElement id = object.id;
    if (object.class_member && !static_member_declaration)
        storage_outside_class(object.specifiers,
                              *context.scope().owner()->as_class(),
                              DeclarationKind::Variable);
    /* [class.static.data]/4: "An inline static data member may be defined
       in the class definition and may specify a
       brace-or-equal-initializer" */
    if (!object.inline_)
        if (Checked checked = in_class_initializer(
                id, type, object.specifiers.constexpr_, object.initializer);
            !checked)
            return checked;
    /* [temp.inst]/2: only a definition needs the class complete (an
       extern declaration of a specialization's object instantiates
       nothing: an explicit specialization may still follow) */
    if (object.defines)
        if (Checked made =
                TemplateRules(context).complete(type, context.location(id));
            !made)
            return made;
    /* [basic.def]/5: "In the definition of an object, the type of that
       object shall not be an incomplete type" */
    /* (an array's bound may come from its initializer, [dcl.array]/7:
       the initialization decides) */
    /* (clang constructs one by constructors declared for that space alone) */
    if (auto c = type.element_type().as_class();
        object.defines && c && type.element_type().qualifiers().space &&
        !c->is_aggregate() && !type.is_instantiation_dependent())
        return context.not_yet(id, "ext:clang_address_space",
                               "an object of a class with constructors in an "
                               "address space");
    bool bound_to_come = object.initializer &&
                         type.is_array_of_unknown_bound() &&
                         type.element_type().is_complete();
    /* ([impl.clang]: of void in a declaration too, which no definition can
       complete) */
    if ((object.defines || type.is_void()) && !type.is_complete() &&
        !type.is_instantiation_dependent() && !bound_to_come)
        return incomplete_variable(id, type);
    /* [basic.types]/8: void is no object type, of a declaration either */
    if (type.is_void())
        return incomplete_variable(id, type);
    if (Checked checked = not_abstract(context, context.location(id), type,
                                       AbstractUse::Variable);
        !checked)
        return checked;
    /* [dcl.ref]/5: "The declaration of a reference shall contain an
       initializer ... except when the declaration contains an explicit
       extern specifier ..., is a class member ... declaration within a
       class definition" */
    bool excepted = object.extern_ ||
                    (static_member_declaration && !object.has_constexpr());
    return reference_initialized(id, type, object.initializer || excepted);
}

/* [depr.static.constexpr]/1: "For compatibility with prior C++
   International Standards, a constexpr static data member may be
   redundantly redeclared outside the class with no initializer": the
   member, when the declaration is one, defined outside its class from here on
   (unless `inline`) */
Analysed<Optional<Variable>>
DeclarationRules::redundant_redeclaration(const ObjectDeclaration &object,
                                          Type type)
{
    if (!object.class_member || static_member_declaration || object.initializer)
        return Optional<Variable>();
    auto previous = context.scope().find(object.name);
    if (!previous)
        return Optional<Variable>();
    auto earlier = previous->as_variable();
    if (!earlier || !earlier->is_constexpr() ||
        !(type.is_const() || object.is_constexpr()))
        return Optional<Variable>();
    if (Checked checked = constinit_redeclared(
            context, object.specifiers.constinit_, object.id, *earlier, false);
        !checked)
        return checked.failure();
    if (!object.inline_)
        context.define_outside(*earlier, false);
    return earlier;
}

/* [dcl.init]/7, [dcl.constexpr]/10, [class.static.data]/4: whether the
   declaration has the initializer it needs, and none beside its class's */
Checked DeclarationRules::initializer_required(const ObjectDeclaration &object,
                                               Type type)
{
    SyntaxElement id = object.id;
    /* [class.static.data]/4: a member initialized in its class "shall
       still be defined in a namespace scope if it is odr-used in the
       program and the namespace scope definition shall not contain an
       initializer" (a constexpr one is defined in its class) */
    if (object.in_class && object.initializer) {
        Variable earlier = *context.scope().find(object.name)->as_variable();
        if (!earlier.is_defined()) {
            Failed failed = context.ill_formed(
                id, "class.static.data",
                "static data member '{}' already has an initializer",
                earlier.name());
            context.note(earlier.initializer()->where(),
                         "previous initialization is here");
            return failed;
        }
    }
    /* (a dependent type's is judged at instantiation; a static data member
       defined after its initializer in the class has that one) */
    ConstexprSpecifier constexpr_ = object.specifiers.constexpr_;
    bool initialized = object.initializer || object.in_class;
    if (object.defines && !initialized)
        if (Checked checked = const_initialized(context, context.location(id),
                                                type, constexpr_.kind);
            !checked)
            return checked;
    return constexpr_variable(id, type, constexpr_, initialized);
}

/* [basic.link], [basic.scope.declarative]/4: the variable the declaration
   declares again, made visible here when only a block-scope declaration has
   named it, or none when it introduces its name */
Analysed<Optional<Variable>>
DeclarationRules::earlier_variable(const ObjectDeclaration &object)
{
    SyntaxElement id = object.id;
    auto introduced = context.scope().introduction(object.name);
    auto previous = context.scope().find(object.name);
    /* [basic.scope.hiding]/2: the variable's name hides a class's or
       enumeration's */
    if (previous && (previous->as_class() || previous->as_enumeration())) {
        introduced = none_value;
        previous = none_value;
    }
    if (introduced && introduced->kind() == DeclarationKind::Using &&
        !LookupEntry(*introduced).target().as_data_member()) {
        if (object.block && LookupEntry(*introduced).is_block_declaration())
            return redefinition(context, id, introduced->where());
        return using_conflict(context, context.location(id),
                              LookupEntry(*introduced));
    }
    /* [basic.link]/6: a variable a block-scope declaration first
       declared: this declaration introduces its name */
    if (!previous && !object.block && !object.class_member)
        if (auto hidden =
                context.hidden_variable(context.scope(), object.name)) {
            context.reveal(*hidden);
            previous = *hidden;
        }
    if (!previous)
        return Optional<Variable>();
    auto earlier = previous->as_variable();
    /* [basic.scope.declarative]/4 */
    if (!earlier)
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    /* (a block's variable is declared once: [basic.def.odr]/1) */
    if (object.block)
        return redefinition(context, id, earlier->where());
    /* [class.static.data]/3: a static data member is declared once in
       its class ([class.mem]/5), defined once out of it */
    if (static_member_declaration)
        return context.ill_formed(id, "class.mem", "a member declared twice");
    return earlier;
}

/* `earlier` declared again (it keeps the first declaration's linkage:
   [basic.link]/3.2's "not ... previously declared to have external
   linkage") */
Analysed<Variable>
DeclarationRules::redeclared_variable(const ObjectDeclaration &object,
                                      Type type, Variable earlier)
{
    SyntaxElement id = object.id;
    /* [dcl.inline]/5: "If a definition of a function or variable is
       reachable at the point of its first declaration as inline, the
       program is ill-formed" */
    if (object.inline_ && !earlier.is_inline() && earlier.is_defined())
        return context.ill_formed(id, "dcl.inline",
                                  "inline declaration of '{}' follows "
                                  "non-inline definition",
                                  Declaration(earlier));
    if (Checked checked = constinit_redeclared(
            context, object.specifiers.constinit_, id, earlier, object.defines);
        !checked)
        return checked.failure();
    if (Checked checked = thread_redeclared(object.specifiers, id, earlier);
        !checked)
        return checked.failure();
    auto again = variable_redeclaration(id, earlier, type,
                                        object.static_ && !object.class_member,
                                        object.defines, object.has_constexpr());
    if (!again)
        return again;
    if (object.inline_)
        context.declare_inline(*again, true);
    if (!object.defines)
        return again;
    if (object.is_constexpr())
        context.declare_constexpr(*again);
    if (object.class_member && !object.inline_ && again->is_constexpr())
        context.define_outside(*again, static_cast<bool>(object.initializer));
    return again;
}

/* [basic.scope.pdecl]/1: "The point of declaration for a name is
   immediately after its complete declarator and before its initializer":
   the initializer may name the variable */
Analysed<Variable>
DeclarationRules::first_declared(const ObjectDeclaration &object, Type type)
{
    const DeclSpecifiers &specifiers = object.specifiers;
    bool automatic = object.block && !object.static_;
    /* [ext:gnu_thread_local]: __thread implies nothing */
    if (automatic && specifiers.thread_storage() == ThreadStorage::Static)
        return context.ill_formed(specifiers.thread_, "ext:gnu_thread_local",
                                  "'{}' variables must have global storage",
                                  thread_word(specifiers.thread_));
    /* [basic.stc.static]/1: a variable of namespace scope, or one
       declared static, has static storage duration; [basic.stc.auto]/1:
       another of block scope, automatic; [dcl.stc]/3: "When thread_local is
       applied to a variable of block scope the storage-class-specifier
       static is implied if no other storage-class-specifier appears in the
       decl-specifier-seq" */
    StorageDuration duration = StorageDuration::Static;
    if (automatic && !specifiers.thread_)
        duration = StorageDuration::Automatic;
    /* [basic.link]/3.2: "a non-template variable of non-volatile
       const-qualified type" has internal linkage, unless declared extern,
       inline or in a module interface unit; a static data member is of its
       class's linkage, not of static's: [basic.link]/5, in its class or
       defined out of it */
    bool const_internal = type.is_const() && !type.is_volatile() &&
                          !object.extern_ && !object.inline_ &&
                          context.const_is_internal();
    bool shared = !object.block && !object.class_member && !object.static_ &&
                  !const_internal;
    if (shared)
        if (Checked checked =
                LinkageRules(context).c_conflict(object.id, object.name, false);
            !checked)
            return checked.failure();
    Variable made = context.declare_variable(
        context.location(object.id), object.name, type,
        {.duration = duration,
         .constexpr_ = object.is_constexpr(),
         .internal = (object.static_ || const_internal) && !object.block &&
                     !object.class_member,
         .defined = object.defines,
         .inline_ = object.inline_,
         .constinit_ = static_cast<bool>(specifiers.constinit_),
         .thread_ = specifiers.thread_storage()});
    if (shared) {
        /* (reported: the variable is declared all the same) */
        if (object.defines)
            (void)LinkageRules(context).c_redefinition(object.id, made);
        LinkageRules(context).c_declared(made);
    }
    return made;
}

/* [dcl.constexpr]/10, [dcl.constinit]/2: `value` is as constant as the
   variable it initializes asks */
Checked DeclarationRules::constant_enough(InitializationRules &initialization,
                                          const ObjectDeclaration &object,
                                          Variable variable, Expression value)
{
    if (Checked checked = initialization.check_constexpr(
            context.location(object.id), variable, value);
        !checked)
        return checked;
    Location required = variable.where();
    if (object.specifiers.constinit_)
        required = context.location(object.specifiers.constinit_);
    return initialization.check_constinit(required, variable, value);
}

/* [dcl.init]/12: "If no initializer is specified for an object, the
   object is default-initialized." (/7: an object of class type by its
   default constructor) */
Analysed<Variable>
DeclarationRules::default_initialized(const ObjectDeclaration &object,
                                      Type type, Variable variable)
{
    SyntaxElement id = object.id;
    if (!object.defines || object.extern_ || object.in_class ||
        type.is_dependent() || type.as_reference())
        return variable;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .written = id});
    auto made =
        initialization.default_initialize(id, context.location(id), type);
    /* (a recovery point: the variable is declared all the same) */
    if (made.diagnosed())
        return variable;
    if (!made)
        return made.failure();
    /* (a constexpr or constinit one without anything to do but its
       members' implicit construction, which has to be constant: the
       rest have their value from its zero-initialization, which it is
       given in static storage and no member is without in automatic) */
    Optional<Expression> value = *made;
    if (!value && type.element_type().as_class() &&
        (variable.is_constexpr() || variable.is_constinit()))
        value = Expression(new (context) ValueInitialized(id, type));
    if (value) {
        if (Checked checked =
                constant_enough(initialization, object, variable, *value);
            !checked)
            return checked.failure();
        context.initialize_variable(variable, *value);
    }
    return destroyed(id, variable);
}

/* [dcl.init]: the variable initialized by its initializer, or by `deduced`,
   the initializer its type was deduced from */
Checked DeclarationRules::initialized_variable(const ObjectDeclaration &object,
                                               Type type, Variable variable,
                                               Optional<Expression> deduced)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable,
                  .written = object.id,
                  .constant_context = object.is_constexpr() && !object.block &&
                                      !object.class_member});
    if (type.as_class() &&
        variable.storage_duration() != StorageDuration::Automatic &&
        !type.is_dependent())
        initialization.fills_flexible_array();
    uint32_t binaries = context.binary_count();
    /* (a deduced variable's initializer is analysed already: the forms
       deduction takes, = E and (E), copy-initialize it here) */
    Analysed<Expression> value = [&] {
        EnteredScope in_head(context, member_head.value_or(context.scope()));
        return initial_value(initialization, type, deduced, object.initializer);
    }();
    if (!value) {
        /* (uses of an array left without a bound are no errors) */
        if (type.as_array() && !type.is_complete())
            context.declarator_refused(object.id);
        if (value.diagnosed() && !type.as_reference() &&
            initialization.refused_conversion())
            context.refuse_constant(variable);
        return value.failure();
    }
    if (Checked checked =
            expanded(context, *value, value->where(), "initializer");
        !checked)
        return checked.failure();
    /* [dcl.array]/7, [dcl.init.string]/1, [dcl.init.aggr]/9: an array of
       unknown bound has the bound its initializer gives it */
    if (auto array = type.as_array();
        array && !array->has_bound() && value->type().as_array())
        context.complete_variable_type(
            variable, context.qualified(value->type(), type.qualifiers()));
    /* [dcl.constexpr]/10: "the full-expression of the initialization shall
       be a constant expression" */
    if (Checked checked =
            constant_enough(initialization, object, variable, *value);
        !checked)
        return checked;
    if (!variable.is_constexpr() && context.binary_count() != binaries)
        initialization.check_full_expression(*value);
    context.initialize_variable(variable, *value);
    return initialization.fold_static_member(variable, *value);
}

/* [class.dtor]/15: a variable's definition potentially invokes its
   destructor (clang: checked after its initialization) */
Analysed<Variable> DeclarationRules::destroyed(SyntaxElement id,
                                               Variable defined)
{
    Type element = defined.type().element_type();
    /* [ext:gnu_thread_local] (clang's words) */
    if (auto c = element.as_class();
        c && c->has_nontrivial_destructor() &&
        defined.thread_storage() == ThreadStorage::Static)
        return context.ill_formed(id, "ext:gnu_thread_local",
                                  "type of thread-local variable has "
                                  "non-trivial destruction");
    bool omitted =
        destruction_omitted || defined.asks(SymbolRequest::NoDestroy);
    if (auto c = element.as_class(); c && !omitted)
        if (Checked checked = AccessRules(context).destructor_accessible(
                id, *c, AccessRules::Destroyed::Variable);
            !checked && checked.failure().why != Failure::Diagnosed)
            return checked.failure();
    /* (a recovery point: it is reported, the variable declared) */
    return defined;
}

/* [class.static.data]/4: whether `id` is a static data member whose
   declaration in its class has the initializer */
bool DeclarationRules::initialized_in_class(SyntaxElement id)
{
    Optional<Declaration> owner = context.scope().owner();
    if (!owner || !owner->as_class() || static_member_declaration)
        return false;
    auto previous = context.scope().find(context.name(id));
    if (!previous)
        return false;
    auto earlier = previous->as_variable();
    return earlier && earlier->initializer();
}

/* [class.static.data]/4: "If a non-volatile non-inline const static data
   member is of integral or enumeration type, its declaration in the class
   definition can specify a brace-or-equal-initializer"; /3: an inline
   (constexpr) one may have one too; another is initialized out of line */
Checked DeclarationRules::in_class_initializer(SyntaxElement id, Type type,
                                               ConstexprSpecifier constexpr_,
                                               SyntaxElement initializer)
{
    if (!static_member_declaration || !initializer ||
        constexpr_.kind != ConstexprKind::None)
        return done;
    return initialized_in_its_class(context.location(id), type);
}

/* ... of `type`, a dependent one judged at instantiation ([temp.res]/8) */
Checked DeclarationRules::initialized_in_its_class(Location at, Type type)
{
    if (type.is_dependent())
        return done;
    if (!type.is_const())
        return context.ill_formed(at, "class.static.data",
                                  "non-const static data member must be "
                                  "initialized out of line");
    /* (before C++11 any const one of integral type, and by
       [ext:gnu_static_float_init] of floating-point type) */
    if (!context.has(LanguageFeature::GeneralizedConstantExpressions) &&
        type.is_arithmetic())
        return done;
    if (type.is_volatile())
        return context.ill_formed(at, "class.static.data",
                                  "static const volatile data member must be "
                                  "initialized out of line");
    if (!type.is_integral() && !type.is_enumeration())
        return context.ill_formed(at, "class.static.data",
                                  "in-class initializer for static data "
                                  "member of type '{}' requires 'constexpr' "
                                  "specifier",
                                  type);
    return done;
}

/* the initialization of a variable: of a deduced one, its initializer
   analysed already */
static Analysed<Expression> initial_value(InitializationRules &initialization,
                                          Type type,
                                          Optional<Expression> analysed,
                                          SyntaxElement initializer)
{
    /* (as written, for the instantiation that deduces the type again) */
    if (analysed && analysed->is_type_dependent())
        return *analysed;
    if (analysed)
        return initialization.copy_initialize(type, *analysed);
    return initialization.initialize(type, initializer);
}

/* [dcl.array]/3: `type`, a namespace-scope array, or the earlier
   declaration's when `type` is of unknown bound of the same element (another element is left
   to variable_redeclaration's [basic.link]/11) */
static Type earlier_bound(Context &context, SyntaxElement id, Type type,
                          bool constexpr_)
{
    auto array = type.as_array();
    if (array->states_bound())
        return type;
    auto previous = context.scope().find(context.name(id));
    if (!previous)
        return type;
    auto earlier = previous->as_variable();
    if (!earlier)
        return type;
    auto earlier_array = earlier->type().as_array();
    if (!earlier_array || !earlier_array->states_bound())
        return type;
    Type element = array->element();
    /* ([depr.static.constexpr]/1: its const is the specifier's,
       [dcl.constexpr]/6, not yet in the type) */
    if (constexpr_ && earlier->is_constexpr())
        element = context.qualified(element, {.const_ = true});
    if (!same_declared_type(context, earlier_array->element(), element))
        return type;
    return earlier->type();
}

/* [dcl.constinit]/1: "If the specifier is applied to any declaration of a
   variable, it shall be applied to the initializing declaration."  (The
   other way round clang only warns, as the constinit one is reachable) */
static Checked constinit_redeclared(Context &context, SyntaxElement constinit_,
                                    SyntaxElement id, Variable earlier,
                                    bool defines)
{
    if (constinit_ && !earlier.is_constinit()) {
        if (earlier.is_defined() || earlier.initializer()) {
            Failed failed = context.ill_formed(
                constinit_, "dcl.constinit",
                "'constinit' specifier added after initialization of variable");
            context.note(earlier.where(), "add the 'constinit' specifier to "
                                          "the initializing declaration here");
            return failed;
        }
        context.declared_constinit(earlier);
    } else if (!constinit_ && defines && earlier.is_constinit()) {
        context.extension_warning(
            context.location(id), "missing-constinit",
            "'constinit' specifier missing on initializing "
            "declaration of '{}'",
            earlier.name());
        context.note(earlier.where(), "variable declared constinit here");
    }
    return done;
}

/* [basic.link]/11, [temp.over.link]/5: one type; a dependent expression in
   it written again (a static data member's definition outside its class
   template) is another node */
static bool same_declared_type(Context &context, Type earlier, Type later)
{
    if (earlier == later)
        return true;
    return later.is_dependent() && TemplateRules(context).equivalent(
                                       earlier, later) == Equivalence::Same;
}

/* [basic.link]/11: "declarations for an array object can specify array types
   that differ by the presence or absence of a major array bound" */
bool DeclarationRules::differ_in_bound(Type earlier, Type later)
{
    auto before = earlier.as_array();
    auto now = later.as_array();
    return before && now && before->states_bound() != now->states_bound() &&
           same_declared_type(context, before->element(), now->element());
}

/* [basic.def]/2: a declaration of a namespace-scope variable declared
   before, as the same variable (the one declared first) */
Analysed<Variable>
DeclarationRules::variable_redeclaration(SyntaxElement id, Variable earlier,
                                         Type type, bool static_, bool defines,
                                         bool constexpr_)
{
    /* [dcl.stc]/6: "each declaration declaring the same variable name ...
       shall imply the same linkage": static after one that is not, or none
       after static but for extern ([basic.link]/3.1, /4) */
    /* (an unnamed namespace's has internal linkage all the same) */
    if (static_ && !earlier.has_internal_linkage())
        return context.ill_formed(id, "dcl.stc",
                                  "a static declaration after a non-static "
                                  "one");
    /* (a const one implies internal linkage itself: [basic.link]/3.2) */
    bool implies_internal = static_ || (type.is_const() && !type.is_volatile());
    if (earlier.declared_internal() && !implies_internal && defines)
        return context.ill_formed(id, "dcl.stc",
                                  "a non-static declaration after a static "
                                  "one");
    /* [basic.link]/11: "the types specified by all declarations referring
       to a given variable or function shall be identical, except that
       declarations for an array object can specify array types that
       differ by the presence or absence of a major array bound" */
    if (!same_declared_type(context, earlier.type(), type)) {
        if (!differ_in_bound(earlier.type(), type))
            return context.ill_formed(id, "basic.link",
                                      "a variable redeclared with another "
                                      "type");
        if (type.as_array()->states_bound())
            context.complete_variable_type(earlier, type);
    }
    if (Checked again = redeclared_in_module(context, id, earlier); !again)
        return again.failure();
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any variable" */
    if (defines && earlier.is_defined())
        return context.ill_formed(id, "basic.def.odr",
                                  "redefinition of a variable");
    if (defines) {
        /* [dcl.constexpr]/1: a static data member any declaration of which
           is constexpr is inline, since C++17 */
        bool member = context.has(LanguageFeature::InlineVariables) &&
                      earlier.scope().owner() &&
                      earlier.scope().owner()->as_class();
        context.define_variable(earlier, context.location(id),
                                member && constexpr_);
    }
    return earlier;
}
} // namespace cplusplus::sema2
