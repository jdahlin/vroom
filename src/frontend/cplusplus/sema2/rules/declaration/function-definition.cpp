/*
 * function-definition.cpp: [dcl.fct.def.general] Function definitions.
 *
 *     function-definition:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator virt-specifier-seq_opt function-body
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator requires-clause function-body
 *     function-body:
 *         ctor-initializer_opt compound-statement
 *         function-try-block
 *         = default ;
 *         = delete ;
 */
#include "declarations.h"
#include "../statement/statements.h"

namespace cplusplus::sema2
{

Analysed<Function>
DeclarationRules::function_definition(syntax::FunctionDefinition written)
{
    if (written.attribute_specifier_seq())
        return context.not_yet(written.attribute_specifier_seq(),
                               "dcl.attr.grammar", "an attribute");
    if (written.virt_specifier_seq())
        return context.not_yet(written.virt_specifier_seq(), "class.mem",
                               "a virt-specifier-seq");
    if (written.requires_clause())
        return context.not_yet(written.requires_clause(), "temp.pre",
                               "a requires-clause");
    if (!written.decl_specifier_seq())
        return context.not_yet(written, "class.ctor",
                               "a function definition without "
                               "decl-specifiers");

    DeclSpecifiers specifiers;
    auto return_type =
        decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
    auto meaning = declarator(written.declarator());
    if (!return_type || !meaning)
        return none_value;
    /* [dcl.typedef]/1: not "in the decl-specifier-seq of a
       function-definition" */
    if (specifiers.typedef_)
        return context.ill_formed(written.decl_specifier_seq(), "dcl.typedef",
                                  "typedef in a function definition");
    if (!meaning->function)
        return context.not_yet(written.declarator(), "dcl.fct.def.general",
                               "a function definition whose declarator "
                               "declares no function");

    /* the function, perhaps declared before */
    auto function =
        function_declaration(*meaning, *return_type, specifiers.constexpr_);
    if (!function || !parameters_complete(*function))
        return none_value;
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any ... function" */
    if (function->is_defined())
        return context.ill_formed(meaning->id, "basic.def.odr",
                                  "redefinition of a function");

    if (!function_body(written.function_body(), *return_type,
                       meaning->parameters, function))
        return none_value;
    return function;
}

/* [dcl.fct.def.general]/2: "The type of a parameter or the return type for
   a function definition shall not be a (possibly cv-qualified) class type
   that is incomplete or abstract within the function body unless the
   function is deleted" */
bool DeclarationRules::parameters_complete(Function function)
{
    for (Parameter parameter : function.parameters()) {
        if (parameter.type.is_complete())
            continue;
        context.ill_formed(parameter.where, "dcl.fct.def.general",
                           "a parameter of an incomplete type");
        return false;
    }
    return true;
}

/* [basic.scope.block]/2: "A parameter name shall not be redeclared in the
   outermost block of the function definition" */
bool DeclarationRules::redeclares_parameter(SyntaxElement id)
{
    Scope block = context.scope();
    if (block.kind() != ScopeKind::Block)
        return false;
    Scope around = *block.enclosing();
    if (around.kind() != ScopeKind::FunctionParameters ||
        !around.find(context.name(id)))
        return false;
    context.ill_formed(id, "basic.scope.block",
                       "a parameter redeclared in the function's outermost "
                       "block");
    return true;
}

Analysed<Statement>
DeclarationRules::function_body(syntax::FunctionBody written, Type return_type,
                                FunctionParameters parameters,
                                Optional<Function> defined)
{
    if (written.defaulted())
        return context.not_yet(written, "dcl.fct.def.default",
                               "an explicitly-defaulted definition");
    if (written.deleted())
        return context.not_yet(written, "dcl.fct.def.delete",
                               "a deleted definition");
    if (written.unparsed())
        return context.not_yet(written, "class.mem",
                               "a member function's body");
    if (written.try_handlers())
        return context.not_yet(written, "except.pre", "a function-try-block");
    if (written.ctor_initializer())
        return context.not_yet(written.ctor_initializer(), "class.base.init",
                               "a ctor-initializer");

    /* [basic.scope.param]/1: the body is in the function parameter scope */
    FunctionScope scope(context, return_type,
                        context.parameter_list(parameters));
    Scope parameter_scope = context.scope();
    StatementRules statements(context);
    auto body = statements.compound_statement(
        syntax::CompoundStatement(written.compound_statement()));
    /* [dcl.fct.def.general]: the definition gives the function its body,
       and its parameters' names */
    if (body && defined)
        context.define_function(*defined, *body, parameters, parameter_scope);
    return body;
}

} // namespace cplusplus::sema2
