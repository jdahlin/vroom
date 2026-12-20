/*
 * simple-declaration.cpp: [dcl.pre] simple-declarations, [dcl.decl]
 * init-declarators.
 *
 *     simple-declaration:
 *         decl-specifier-seq init-declarator-list_opt ;
 *         attribute-specifier-seq decl-specifier-seq init-declarator-list ;
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ] initializer ;
 */
#include "declarations.h"
#include "../basic/main-function.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

void DeclarationRules::simple_declaration(syntax::SimpleDeclaration written)
{
    if (written.attribute_specifier_seq()) {
        context.not_yet(written.attribute_specifier_seq(), "dcl.attr.grammar",
                        "an attribute");
        return;
    }
    /* [dcl.pre]/8: "A simple-declaration with an identifier-list is called a
       structured binding declaration" */
    if (written.identifier_list()) {
        context.not_yet(written, "dcl.struct.bind",
                        "a structured binding declaration");
        return;
    }
    SyntaxElement list = syntax::init_declarator_list(written);
    /* (first: an enumeration it declares is refused as such) */
    DeclSpecifiers specifiers;
    auto type = decl_specifier_seq(written.decl_specifier_seq(), bool(list),
                                   specifiers);
    if (!type)
        return;
    /* [dcl.pre]/5: a class it declares is the whole declaration */
    if (!list && type->as_class())
        return;
    /* [dcl.pre]/5: "the optional init-declarator-list can be omitted only
       when declaring a class or enumeration" (clang warns, as an extension:
       sema2 has no warnings yet) */
    if (!list) {
        context.not_yet(written, "dcl.pre",
                        "a declaration without declarators");
        return;
    }
    /* [dcl.decl]/3: "Each init-declarator in a declaration is analyzed
       separately as if it was in a declaration by itself." */
    OwnedArray<SyntaxElement> declarators;
    syntax::init_declarators(list, &declarators);
    for (SyntaxElement written_declarator : declarators) {
        if (specifiers.typedef_)
            typedef_name(written_declarator, *type);
        else
            init_declarator(*type, written_declarator, specifiers.constexpr_);
    }
}

/* [dcl.typedef]/1: "Declarations containing the decl-specifier typedef
   declare identifiers that can be used later for naming fundamental or
   compound types" */
void DeclarationRules::typedef_name(SyntaxElement written, Type type)
{
    syntax::InitDeclaratorParts parts = syntax::init_declarator_parts(written);
    if (parts.requires_clause || parts.initializer) {
        context.not_yet(written, "dcl.typedef",
                        "a typedef declarator with an initializer or a "
                        "requires-clause");
        return;
    }
    auto meaning = declarator(parts.declarator);
    if (!meaning || redeclares_parameter(meaning->id))
        return;
    if (meaning->function) {
        context.not_yet(meaning->id, "dcl.typedef",
                        "a typedef-name of a function type");
        return;
    }
    Name name = context.name(meaning->id);
    auto previous = context.scope().find(name);
    if (!previous) {
        context.declare_type_alias(context.location(meaning->id), name, type);
        return;
    }
    Optional<Type> earlier = previous->as_type_alias();
    if (previous->as_class())
        earlier = Type::of_class(*previous);
    /* [basic.scope.declarative]/4: a variable, function, namespace or
       template of the name */
    if (!earlier) {
        context.ill_formed(meaning->id, "basic.scope.declarative",
                           "redefinition as a different kind of entity");
        return;
    }
    /* [dcl.typedef]/6: "a typedef specifier shall not be used to redeclare
       the name of any type declared in that scope to refer to a different
       type" */
    if (!(*earlier == type)) {
        context.ill_formed(meaning->id, "dcl.typedef",
                           "a typedef-name redeclared as another type");
        return;
    }
    /* [dcl.typedef]/4: "In a given class scope, a typedef specifier can be
       used to redeclare any class-name declared in that scope that is not
       also a typedef-name"; /3: in a non-class scope, any type's name */
    auto owner = context.scope().owner();
    if (owner && owner->as_class() && previous->as_type_alias())
        context.ill_formed(meaning->id, "class.mem", "a member declared twice");
}

void DeclarationRules::init_declarator(Type type, SyntaxElement written,
                                       ConstexprSpecifier constexpr_)
{
    syntax::InitDeclaratorParts parts = syntax::init_declarator_parts(written);
    if (parts.requires_clause) {
        context.not_yet(parts.requires_clause, "temp.pre", "a requires-clause");
        return;
    }
    auto meaning = declarator(parts.declarator);
    if (!meaning)
        return;
    if (meaning->function) {
        /* [dcl.fct]: no initializer is grammatical for a function, but the
           parse may still give one (= 0, = delete, = default) */
        if (parts.initializer) {
            context.not_yet(parts.initializer, "dcl.fct.def",
                            "an initializer of a function declarator");
            return;
        }
        function_declaration(*meaning, type, constexpr_);
        return;
    }
    variable_definition(meaning->id, type, constexpr_, parts.initializer);
}

Analysed<Function>
DeclarationRules::function_declaration(const DeclaratorMeaning &meaning,
                                       Type returns,
                                       ConstexprSpecifier constexpr_)
{
    SyntaxElement id = meaning.id;
    /* [basic.link]/6: a block-scope function declaration declares a
       member of the innermost enclosing namespace */
    if (context.scope().is_block())
        return context.not_yet(id, "basic.link",
                               "a block-scope function declaration");
    ParameterList parameters = context.parameter_list(meaning.parameters);
    MainFunction main(context);
    bool is_main = main.names(id);
    if (is_main && !main.check_return_type(context.location(id), returns))
        return none_value;
    /* [basic.start.main]/3: "A program that ... declares main to be
       inline, static, or constexpr is ill-formed" (consteval too: an
       immediate function cannot be called at run time) */
    if (is_main && constexpr_.kind != ConstexprKind::None)
        return context.ill_formed(constexpr_.at, "basic.start.main",
                                  "main declared constexpr or consteval");
    /* [basic.start.main]/2: main's two forms, () and (int, char **) */
    if (is_main && (!parameters.empty() || parameters.variadic()))
        return context.not_yet(id, "basic.start.main", "main's parameters");
    Name name = context.name(id);
    for (Declaration previous : context.scope()) {
        if (!(previous.name() == name))
            continue;
        /* [basic.scope.declarative]/4: declarations of one name in one
           declarative region "shall all refer to the same entity, or all
           refer to functions and function templates" */
        if (previous.as_class())
            return context.not_yet(id, "class.name",
                                   "a class and a variable or function of "
                                   "one name");
        if (auto earlier = previous.as_template())
            if (earlier->templated() == DeclarationKind::Function)
                return context.not_yet(id, "over.load",
                                       "a function and a function template "
                                       "of one name");
        auto function = previous.as_function();
        if (!function)
            return context.ill_formed(id, "basic.scope.declarative",
                                      "redefinition as a different kind of "
                                      "entity");
        /* [over.load]/1: another parameter-type-list, an overload */
        if (!(function->parameters() == parameters))
            continue;
        /* [over.load]/2.1: "Function declarations that differ only in the
           return type ... cannot be overloaded" */
        if (!(function->return_type() == returns))
            return context.ill_formed(id, "over.load",
                                      "functions that differ only in their "
                                      "return type cannot be overloaded");
        /* [dcl.constexpr]/1: "If any declaration of a function or function
           template has a constexpr or consteval specifier, then all its
           declarations shall contain the same specifier." */
        if (function->constexpr_kind() != constexpr_.kind)
            return context.ill_formed(id, "dcl.constexpr",
                                      "a redeclaration that differs in "
                                      "constexpr or consteval");
        /* [basic.def]/1: a redeclaration of the function (its parameters
           are kept: a definition's names are its own) */
        return function;
    }
    return context.declare_function(context.location(id), name, returns,
                                    meaning.parameters, is_main,
                                    constexpr_.kind);
}

bool DeclarationRules::constexpr_variable(SyntaxElement id,
                                          ConstexprSpecifier constexpr_,
                                          bool initialized)
{
    /* [dcl.constexpr]/1: "The consteval specifier shall be applied only
       to the declaration of a function or function template." */
    if (constexpr_.kind == ConstexprKind::Consteval) {
        context.ill_formed(constexpr_.at, "dcl.constexpr",
                           "a consteval variable");
        return false;
    }
    /* [dcl.constexpr]/10: "Such an object shall have literal type and
       shall be initialized" (every type of the model but void, refused
       before, is a literal type) */
    if (constexpr_.kind == ConstexprKind::Constexpr && !initialized) {
        context.ill_formed(id, "dcl.constexpr",
                           "a constexpr variable without an initializer");
        return false;
    }
    return true;
}

Analysed<Variable>
DeclarationRules::variable_definition(SyntaxElement id, Type type,
                                      ConstexprSpecifier constexpr_,
                                      SyntaxElement initializer)
{
    /* [basic.start.main]/3: "A program that declares a variable main at
       global scope ... is ill-formed" */
    MainFunction main(context);
    if (main.names(id))
        return context.ill_formed(id, "basic.start.main",
                                  "a variable named 'main' at global scope");
    /* [basic.def]/5: "In the definition of an object, the type of that
       object shall not be an incomplete type" */
    if (!type.is_complete())
        return context.ill_formed(id, "basic.def",
                                  "a variable of an incomplete type");
    if (!constexpr_variable(id, constexpr_, bool(initializer)) ||
        redeclares_parameter(id))
        return none_value;
    Name name = context.name(id);
    if (auto previous = context.scope().find(name)) {
        /* [basic.def.odr]/1: "No translation unit shall contain more than
           one definition of any variable" */
        if (previous->as_class())
            return context.not_yet(id, "class.name",
                                   "a class and a variable or function of "
                                   "one name");
        if (previous->as_variable())
            return context.ill_formed(id, "basic.def.odr",
                                      "redefinition of a variable");
        /* [basic.scope.declarative]/4 */
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    }
    /* [dcl.pre]/11: "An object declaration, however, is also a definition
       unless it contains the extern specifier and has no initializer"
       (extern is not analysed yet).  [basic.scope.pdecl]/1: "The point of
       declaration for a name is immediately after its complete declarator
       and before its initializer": the initializer may name it */
    Variable defined =
        context.define_variable(context.location(id), name, type, none_value,
                                constexpr_.kind == ConstexprKind::Constexpr);
    /* [dcl.init]/12: "If no initializer is specified for an object, the
       object is default-initialized." */
    if (!initializer)
        return defined;
    InitializationRules initialization(context);
    auto value = initialization.initialize(type, initializer);
    if (!value)
        return none_value;
    /* [dcl.constexpr]/10: "the full-expression of the initialization shall
       be a constant expression" */
    if (defined.is_constexpr()) {
        auto constant = initialization.is_constant(*value);
        if (!constant)
            return none_value;
        if (!*constant)
            return context.ill_formed(id, "dcl.constexpr",
                                      "a constexpr variable initialized by an "
                                      "expression that is not a constant "
                                      "expression");
    }
    context.initialize_variable(defined, *value);
    return defined;
}

} // namespace cplusplus::sema2
