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
#include "common/fail.h"

namespace cplusplus::sema2
{

/* a declaration's kind and its own record, made together: a function's
   in functions; a variable's, data member's or type alias's in variables;
   a namespace's, class's or template's in theirs; a template parameter's
   kind.  Only the named constructors make one, so a kind never comes
   without the record its kind says; a read names the record it wants
   and fails a check when the kind has another */
class DeclarationDetail
{
  public:
    static DeclarationDetail function(FunctionRecordIndex i)
    {
        return {DeclarationKind::Function, i.position()};
    }
    static DeclarationDetail variable(VariableRecordIndex i)
    {
        return {DeclarationKind::Variable, i.position()};
    }
    static DeclarationDetail data_member(VariableRecordIndex i)
    {
        return {DeclarationKind::DataMember, i.position()};
    }
    static DeclarationDetail type_alias(VariableRecordIndex i)
    {
        return {DeclarationKind::TypeAlias, i.position()};
    }
    // NOLINTNEXTLINE(readability-identifier-naming): `namespace` is a keyword
    static DeclarationDetail namespace_(NamespaceRecordIndex i)
    {
        return {DeclarationKind::Namespace, i.position()};
    }
    static DeclarationDetail class_type(ClassRecordIndex i)
    {
        return {DeclarationKind::Class, i.position()};
    }
    // NOLINTNEXTLINE(readability-identifier-naming): `template` is a keyword
    static DeclarationDetail template_(TemplateRecordIndex i)
    {
        return {DeclarationKind::Template, i.position()};
    }
    static DeclarationDetail template_parameter(TemplateParameterKind kind)
    {
        return {DeclarationKind::TemplateParameter,
                static_cast<uint32_t>(kind)};
    }

    DeclarationKind kind() const
    {
        return kind_;
    }
    FunctionRecordIndex function_record() const
    {
        expect(kind_ == DeclarationKind::Function);
        return FunctionRecordIndex::at(position);
    }
    /* a variable's, a data member's or a type alias's */
    VariableRecordIndex variable_record() const
    {
        expect(kind_ == DeclarationKind::Variable ||
               kind_ == DeclarationKind::DataMember ||
               kind_ == DeclarationKind::TypeAlias);
        return VariableRecordIndex::at(position);
    }
    NamespaceRecordIndex namespace_record() const
    {
        expect(kind_ == DeclarationKind::Namespace);
        return NamespaceRecordIndex::at(position);
    }
    ClassRecordIndex class_record() const
    {
        expect(kind_ == DeclarationKind::Class);
        return ClassRecordIndex::at(position);
    }
    TemplateRecordIndex template_record() const
    {
        expect(kind_ == DeclarationKind::Template);
        return TemplateRecordIndex::at(position);
    }
    TemplateParameterKind template_parameter_kind() const
    {
        expect(kind_ == DeclarationKind::TemplateParameter);
        return static_cast<TemplateParameterKind>(position);
    }

  private:
    DeclarationDetail(DeclarationKind kind, uint32_t position)
        : position(position), kind_(kind)
    {
    }
    static void expect(bool right_kind)
    {
        if (!right_kind) [[unlikely]]
            VBUG("a declaration's record read as another kind's");
    }
    uint32_t position;
    DeclarationKind kind_;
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
    /* (no default: a record is made with its detail) */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    struct DeclarationRecord {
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
