/*
 * declaration-statement.cpp: [stmt.dcl] Declaration statement.
 *
 *     declaration-statement:
 *         block-declaration
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :context;
import :rules_statement;
import :rules_declaration;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema2
{

/* [stmt.dcl]/1: "A declaration statement introduces one or more new names
   into a block": the simple-declaration's rules, in the block scope; the
   statement holds the variables it declares, the other entities are the
   block's alone */
Analysed<Statement>
StatementRules::declaration_statement(syntax::SimpleDeclaration written)
{
    auto compared = comparison_statement(written);
    if (!compared)
        return compared.failure();
    if (*compared)
        return **compared;
    Scope block = context.scope();
    Optional<Declaration> before = block.last();
    DeclarationRules declarations(context);
    uint32_t refusals = context.refusals();
    uint32_t functions_before = context.block_functions.size();
    /* [ext:clang_vla] a typedef-name's bounds, which the variables' are
       not: evaluated where it is declared */
    BoundsCollector bounds(context);
    DeprecatedUses uses(context);
    if (Checked declared = declarations.simple_declaration(written);
        !declared) {
        /* (the names of one ill-formed too: the statements after it are
           analysed for their own errors, compound-statement.cpp) */
        if (context.refusals() != refusals ||
            declared.failure().why == Failure::Diagnosed)
            context.names_refused(written);
        return declared.failure();
    }
    Optional<Expression> typedef_bounds =
        bounds.take(context.location(written));
    ScratchFrame<Variable> declared(context.scratch);
    Optional<DeclarationIndex> type;
    for (Declaration member : block.members_after(before)) {
        if (auto variable = member.as_variable())
            declared.append(*variable);
        else if (!type && (member.as_class() || member.as_enumeration()))
            type = member.index();
        /* (as an alias-declaration's type, alias_statement) */
        else if (auto aliased = member.as_type_alias();
                 aliased && block.is_templated() && aliased->is_dependent())
            context.saved_checks.append({.type = *aliased, .default_of = {}});
    }
    /* (each specialization of a template declares its own) */
    bool functions = context.block_functions.size() != functions_before;
    if (functions &&
        (type || context.block_functions.size() != functions_before + 1))
        return context.not_yet(written, "temp.inst",
                               "a block-scope function declaration of a "
                               "dependent type with another declaration");
    if (functions)
        type = context.block_functions[functions_before];
    if (functions && !declared.empty())
        return context.not_yet(written, "temp.inst",
                               "a block-scope function declaration of a "
                               "dependent type with a variable");
    /* [dcl.constexpr]/3: the function-body shall not enclose "a definition
       of a variable of non-literal type" (clang's words) */
    bool editions = !context.has(LanguageFeature::NonLiteralConstexprVariables);
    for (Variable variable : declared) {
        if (!editions)
            break;
        /* ([ext:clang_later_edition_features]: "a variable of static or
           thread storage duration" is a warning) */
        if (variable.storage_duration() != StorageDuration::Automatic) {
            const char *duration = "static";
            if (variable.is_thread_local())
                duration = "thread_local";
            if (auto function = constexpr_function();
                function &&
                function->instantiation() == Instantiation::NotBegun)
                context.extension_warning(
                    variable.where(), "c++23-extensions",
                    "definition of a {} variable in a constexpr function is a "
                    "C++23 extension",
                    duration);
        }
        if (variable.type().is_dependent() || is_literal(variable.type()))
            continue;
        if (auto function = constexpr_function();
            function && !function->is_templated()) {
            Function(*function).mark_diagnosed_body(context);
            return context.ill_formed(
                variable.where(), "dcl.constexpr",
                "variable of non-literal type '{}' cannot be defined in "
                "a constexpr function before C++23",
                variable.type());
        }
    }
    if (typedef_bounds) {
        if (!declared.empty() || type)
            return context.not_yet(written, "ext:clang_vla",
                                   "a variably modified type declared with "
                                   "a class or a variable");
        return new (context)
            ExpressionStatementNode(context.location(written), *typedef_bounds);
    }
    return new (context)
        DeclarationNode(context.location(written), declared, type);
}

void StatementRules::instantiated_in_lambda(Variable variable)
{
    if (!context.has(LanguageFeature::NonLiteralConstexprVariables) &&
        !variable.type().is_dependent() && !is_literal(variable.type()))
        (void)constexpr_function();
}

Optional<Function> StatementRules::constexpr_function()
{
    auto function = context.enclosing_function();
    if (!function || function->constexpr_kind() == ConstexprKind::None)
        return none_value;
    Function analysed = *function;
    auto owner = analysed.member_of();
    auto lambda = context.active_lambda();
    if (!owner || !owner->is_closure() || (lambda && lambda->constexpr_))
        return analysed;
    if (analysed.constexpr_kind() == ConstexprKind::Constexpr)
        analysed.mark_not_constexpr(context);
    return none_value;
}

/* [stmt.dcl]/1: an alias-declaration in a block, its typedef-name the
   block's ([dcl.typedef]/2); it declares no variable */
Analysed<Statement>
StatementRules::alias_statement(syntax::AliasDeclaration written)
{
    DeclarationRules declarations(context);
    BoundsCollector bounds(context);
    Optional<Declaration> before = context.scope().last();
    if (Checked declared = declarations.alias_declaration(written); !declared)
        return declared.failure();
    /* [temp.res]/8: what the type needs to be valid is asked of each
       instantiation at the declaration, used or not */
    Optional<Declaration> made = context.scope().last();
    if (context.scope().is_templated() && !(made == before))
        if (auto aliased = made->as_type_alias();
            aliased && aliased->is_dependent())
            context.saved_checks.append({.type = *aliased, .default_of = {}});
    if (auto written_bounds = bounds.take(context.location(written)))
        return Statement(new (context) ExpressionStatementNode(
            context.location(written), *written_bounds));
    return declares_no_variable(written);
}

/* [stmt.dcl]/1: a block-declaration that introduces only names */
Statement StatementRules::declares_no_variable(SyntaxElement written)
{
    ScratchFrame<Variable> none(context.scratch);
    return new (context) DeclarationNode(context.location(written), none);
}

} // namespace cplusplus::sema2

} // extern "C++"
