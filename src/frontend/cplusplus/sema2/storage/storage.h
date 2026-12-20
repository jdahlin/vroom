/*
 * storage.h: where sema2's model lives (doc/PLAN-sema2.md).  Only the model's
 * handles and the context read and write it; a rule never names it.
 */
#pragma once

#include "../model/function.h"
#include "../model/variable.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus::sema2
{

class Storage
{
  public:
    struct ExpressionRecord {
        Type type;
        ValueCategory category;
        Location where;
        /* [lex.icon]: an integer literal's value */
        uint64_t value;
    };
    struct StatementRecord {
        StatementKind kind;
        Location where;
        /* Return */
        Optional<uint32_t> operand;
        /* Compound: its statements, statement_lists[first, first + count) */
        uint32_t first, count;
    };
    struct DeclarationRecord {
        DeclarationKind kind;
        Name name;
        Location where;
        bool defined;
        /* its record in functions or variables */
        uint32_t detail;
    };
    struct FunctionRecord {
        Type return_type;
        Optional<uint32_t> body;
        bool main;
    };
    struct VariableRecord {
        Type type;
        Optional<uint32_t> initializer;
    };
    OwnedArray<ExpressionRecord> expressions;
    OwnedArray<StatementRecord> statements;
    OwnedArray<uint32_t> statement_lists;
    OwnedArray<DeclarationRecord> declarations;
    OwnedArray<FunctionRecord> functions;
    OwnedArray<VariableRecord> variables;
};

} // namespace cplusplus::sema2
