/*
 * storage.h: where sema2's model lives (doc/PLAN-sema2.md).  Only the model's
 * handles and the context read and write it; a rule never names it.
 */
#pragma once

#include "../model/class.h"
#include "../model/function.h"
#include "../model/namespace.h"
#include "../model/template.h"
#include "../model/variable.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus::sema2
{

struct Storage {
    struct ExpressionRecord {
        Type type;
        ValueCategory category{};
        ExpressionKind kind{};
        Location where;
        /* Literal: [lex.icon] an integer literal's value; Name: the
           variable's declaration; LvalueToRvalue: the operand's record;
           Call: the function's declaration */
        uint64_t value = 0;
        /* Call: its arguments, expression_lists[first, first + count) */
        uint32_t first = 0, count = 0;
    };
    struct StatementRecord {
        StatementKind kind{};
        Location where;
        /* Return */
        Optional<uint32_t> operand;
        /* Compound: its statements, statement_lists[first, first + count) */
        uint32_t first = 0, count = 0;
    };
    struct DeclarationRecord {
        DeclarationKind kind{};
        Name name;
        Location where;
        bool defined = false;
        /* [basic.link]/3: internal linkage (a function or variable) */
        bool internal = false;
        /* its record in functions, variables or namespaces */
        uint32_t detail = 0;
        /* the scope it is a member of, and the next member there */
        uint32_t scope = 0;
        Optional<uint32_t> next;
    };
    struct ScopeRecord {
        /* the namespace whose region it is, the scope that is in (none:
           the global namespace's) */
        Optional<uint32_t> owner, enclosing;
        ScopeKind kind;
        /* its members, a list through DeclarationRecord::next */
        Optional<uint32_t> first, last;
    };
    struct NamespaceRecord {
        uint32_t members;
        bool inline_;
    };
    struct ClassRecord {
        uint32_t members;
        ClassKey key;
    };
    struct TemplateRecord {
        DeclarationKind templated;
        /* its parameters, template_parameters[first, first + count) */
        uint32_t first, count;
    };
    struct FunctionRecord {
        Type return_type;
        FunctionParameters parameters, definition_parameters;
        Optional<uint32_t> parameter_scope;
        ConstexprKind constexpr_kind;
        Optional<uint32_t> body;
        bool main = false;
    };
    struct VariableRecord {
        Type type;
        Optional<uint32_t> initializer;
        bool constexpr_ = false;
        StorageDuration duration{};
    };
    OwnedArray<ExpressionRecord> expressions;
    OwnedArray<StatementRecord> statements;
    OwnedArray<uint32_t> statement_lists;
    OwnedArray<uint32_t> expression_lists;
    OwnedArray<DeclarationRecord> declarations;
    OwnedArray<FunctionRecord> functions;
    OwnedArray<Parameter> parameters;
    OwnedArray<VariableRecord> variables;
    OwnedArray<ScopeRecord> scopes;
    OwnedArray<NamespaceRecord> namespaces;
    OwnedArray<TemplateRecord> templates;
    OwnedArray<ClassRecord> classes;
    OwnedArray<TemplateParameter> template_parameters;
};

} // namespace cplusplus::sema2
