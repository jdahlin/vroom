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
#include "table.h"

namespace cplusplus::sema2
{

/* a declaration's own record, in the table its kind says: a function's
   in functions, a variable's, data member's or type alias's in variables,
   a namespace's, class's or template's in theirs; a template parameter's
   kind.  The model reads the one its kind has, never another */
class DeclarationDetail
{
  public:
    DeclarationDetail() = default;
    DeclarationDetail(FunctionRecordIndex i) : position(i.position())
    {
    }
    DeclarationDetail(VariableRecordIndex i) : position(i.position())
    {
    }
    DeclarationDetail(NamespaceRecordIndex i) : position(i.position())
    {
    }
    DeclarationDetail(ClassRecordIndex i) : position(i.position())
    {
    }
    DeclarationDetail(TemplateRecordIndex i) : position(i.position())
    {
    }
    explicit DeclarationDetail(TemplateParameterKind kind)
        : position(static_cast<uint32_t>(kind))
    {
    }
    FunctionRecordIndex function() const
    {
        return FunctionRecordIndex::at(position);
    }
    VariableRecordIndex variable() const
    {
        return VariableRecordIndex::at(position);
    }
    // NOLINTNEXTLINE(readability-identifier-naming): `namespace` is a keyword
    NamespaceRecordIndex namespace_() const
    {
        return NamespaceRecordIndex::at(position);
    }
    // NOLINTNEXTLINE(readability-identifier-naming): `class` is a keyword
    ClassRecordIndex class_() const
    {
        return ClassRecordIndex::at(position);
    }
    // NOLINTNEXTLINE(readability-identifier-naming): `template` is a keyword
    TemplateRecordIndex template_() const
    {
        return TemplateRecordIndex::at(position);
    }
    TemplateParameterKind template_parameter() const
    {
        return static_cast<TemplateParameterKind>(position);
    }

  private:
    uint32_t position = 0;
};

/* [dcl.fct]/3: a parameter as the parameters' table holds it (the model's
   Parameter with its type bound) */
struct ParameterRecord {
    StoredType type;
    Location where;
    Optional<Name> name;
};

struct Storage {
    struct ExpressionRecord {
        StoredType type;
        ValueCategory category{};
        ExpressionKind kind{};
        Location where;
        /* Literal: [lex.icon] an integer literal's value */
        uint64_t value = 0;
        /* Name: the variable; Call: the function */
        Optional<DeclarationIndex> named;
        /* LvalueToRvalue: the glvalue */
        Optional<ExpressionIndex> operand;
        /* Call: its arguments */
        Run<ExpressionIndex> arguments;
    };
    struct StatementRecord {
        StatementKind kind{};
        Location where;
        /* Return, Expression */
        Optional<ExpressionIndex> operand;
        /* Compound: its statements */
        Run<StatementIndex> statements;
        /* Declaration: its variables */
        Run<DeclarationIndex> variables;
    };
    struct DeclarationRecord {
        DeclarationKind kind{};
        Name name;
        Location where;
        bool defined = false;
        /* [basic.link]/3: internal linkage (a function or variable) */
        bool internal = false;
        DeclarationDetail detail;
        /* the scope it is a member of, and the next member there */
        ScopeIndex scope;
        Optional<DeclarationIndex> next;
    };
    struct ScopeRecord {
        /* the namespace, class or function whose region it is, the scope
           that is in (none: the global namespace's) */
        Optional<DeclarationIndex> owner;
        Optional<ScopeIndex> enclosing;
        ScopeKind kind{};
        /* its members, a list through DeclarationRecord::next */
        Optional<DeclarationIndex> first, last;
    };
    struct NamespaceRecord {
        ScopeIndex members;
        bool inline_ = false;
    };
    struct ClassRecord {
        ScopeIndex members;
        ClassKey key{};
    };
    struct TemplateRecord {
        DeclarationKind templated{};
        /* its parameters, from first on */
        TemplateParameterIndex first;
        uint32_t count = 0;
    };
    struct FunctionRecord {
        StoredType return_type;
        FunctionParameters parameters, definition_parameters;
        Optional<ScopeIndex> parameter_scope;
        ConstexprKind constexpr_kind{};
        Optional<StatementIndex> body;
        bool main = false;
    };
    struct VariableRecord {
        StoredType type;
        Optional<ExpressionIndex> initializer;
        bool constexpr_ = false;
        StorageDuration duration{};
    };
    Table<ExpressionIndex, ExpressionRecord> expressions;
    Table<StatementIndex, StatementRecord> statements;
    List<StatementIndex> statement_lists;
    List<DeclarationIndex> variable_lists;
    List<ExpressionIndex> expression_lists;
    Table<DeclarationIndex, DeclarationRecord> declarations;
    Table<FunctionRecordIndex, FunctionRecord> functions;
    Table<ParameterIndex, ParameterRecord> parameters;
    Table<VariableRecordIndex, VariableRecord> variables;
    Table<ScopeIndex, ScopeRecord> scopes;
    Table<NamespaceRecordIndex, NamespaceRecord> namespaces;
    Table<TemplateRecordIndex, TemplateRecord> templates;
    Table<ClassRecordIndex, ClassRecord> classes;
    Table<TemplateParameterIndex, TemplateParameter> template_parameters;
};

/* the handle of an optional index */
template <typename H, typename I>
Optional<H> handle(const Storage &storage, Optional<I> index)
{
    if (!index)
        return none_value;
    return H(storage, *index);
}

} // namespace cplusplus::sema2
