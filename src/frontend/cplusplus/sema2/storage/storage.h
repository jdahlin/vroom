/*
 * storage.h: where sema2's model lives (doc/PLAN-sema2.md).  Only the model's
 * handles and the context read and write it; a rule never names it.
 */
#pragma once

#include "../model/function.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus::sema2
{

class Storage
{
  public:
    struct ExpressionRecord {
        Type type;
        ValueCategory category;
        TokenIndex at;
        /* [lex.icon]: an integer literal's value */
        uint64_t value;
    };
    struct StatementRecord {
        StatementKind kind;
        TokenIndex at;
        /* Return */
        Optional<uint32_t> operand;
        /* Compound: its statements, statement_lists[first, first + count) */
        uint32_t first, count;
    };
    struct DeclarationRecord {
        DeclarationKind kind;
        TokenIndex name;
        bool definition;
        /* Function: its record in functions */
        uint32_t detail;
    };
    struct FunctionRecord {
        Type return_type;
        uint32_t body;
        bool main;
    };
    OwnedArray<ExpressionRecord> expressions;
    OwnedArray<StatementRecord> statements;
    OwnedArray<uint32_t> statement_lists;
    OwnedArray<DeclarationRecord> declarations;
    OwnedArray<FunctionRecord> functions;
};

} // namespace cplusplus::sema2
