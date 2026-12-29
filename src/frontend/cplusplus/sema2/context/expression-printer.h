/*
 * expression-printer.h: [impl.clang] an expression and a value as clang
 * prints them in a diagnostic, for the rules' failures (the
 * static_assert-declaration's failed requirement and its operands'
 * values); formatting only, no language decision.
 */
#pragma once

#include "context.h"
#include "diagnostic-text.h"

namespace cplusplus::sema2
{

/* [impl.clang] an expression as clang prints one in a diagnostic: the
   implicit conversions left out, a literal in its canonical spelling, an
   operand in parentheses where the operator's precedence needs them */
class ExpressionPrinter
{
  public:
    ExpressionPrinter(Context &context, DiagnosticText &out)
        : context(context), out(out)
    {
    }
    void print(Expression e, unsigned allowed = 99);
    void designator(Expression e);
    void print_written(Expression e, unsigned allowed);
    /* a pointer, a pointer to member, std::nullptr_t or a function: of its
       values only the null one has a spelling */
    static bool holds_address(Type type);
    /* a value of the model of `type`, as clang prints an APValue */
    void value(ConstantValue v, Type type);
    /* the values of a binary operator's operands, `l op r` */
    void operation(ConstantValue l, Type left, BinaryOperator op,
                   ConstantValue r, Type right);

  private:
    void literal(Expression e);
    void named(Expression e);
    void string_literal(Expression e);
    void floating(double d, bool written);
    Context &context;
    DiagnosticText &out;
};

/* the expression without the implicit conversions around it */
Expression written_expression(Expression e);
/* where the expression begins */
Location beginning(Expression e);

} // namespace cplusplus::sema2
