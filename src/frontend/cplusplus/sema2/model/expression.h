/*
 * expression.h: [expr] the semantic model's expressions (doc/PLAN-sema2.md).
 */
#pragma once

#include "handle.h"
#include "location.h"
#include "type.h"

namespace cplusplus::sema2
{

class Function;

/* [basic.lval]/1: "Every expression belongs to exactly one of the
   fundamental classifications in this taxonomy: lvalue, xvalue, or
   prvalue." */
enum class ValueCategory : uint8_t { Lvalue, Xvalue, Prvalue };

/* the expressions the model has, by their form */
enum class ExpressionKind : uint8_t {
    Literal,        /* [expr.prim.literal] */
    Name,           /* [expr.prim.id.unqual]: an id-expression naming a
                       variable or a function, an lvalue */
    LvalueToRvalue, /* [conv.lval]: a glvalue's value, a prvalue */
    Call,           /* [expr.call]: a call of a named function */
    Conversion,     /* [conv]: a prvalue converted to another type, a
                       prvalue */
    AddressOf,      /* [expr.unary.op]/3: & of an lvalue, a prvalue */
    Indirection,    /* [expr.unary.op]/1: * of a pointer, an lvalue */
};

/* [conv]: the standard conversions the model has, besides [conv.lval] */
enum class ConversionKind : uint8_t {
    NullPointer,       /* [conv.ptr]/1: a null pointer constant to a pointer */
    PointerToVoid,     /* [conv.ptr]/2: "pointer to cv T" to "pointer to cv
                      void", with [conv.qual] after it */
    Qualification,     /* [conv.qual]: cv-qualifiers added below the top */
    ArrayToPointer,    /* [conv.array]: an array glvalue to a pointer to its
                       first element */
    FunctionToPointer, /* [conv.func]: a function lvalue to a pointer to
                          it */
    IntegralPromotion, /* [conv.prom]: an integer type of lower rank to the
                          type it promotes to */
    Integral,          /* [conv.integral]: an integer type to another */
    Boolean,           /* [conv.bool]: an integer or pointer to bool, zero
                          false */
};

class Expression : public Handle<ExpressionIndex>
{
    SEMA2_HANDLE_OPTIONAL(Expression)
    Expression(const Storage &storage, ExpressionIndex record)
        : Handle<ExpressionIndex>(storage, record)
    {
    }
    /* [expr.type]: the expression's type */
    Type type() const;
    /* [basic.lval]/1 */
    ValueCategory category() const;
    bool is_prvalue() const
    {
        return category() == ValueCategory::Prvalue;
    }
    ExpressionKind kind() const;
    /* where it was written */
    Location where() const;
    /* [expr.prim.literal]: an integer literal's value */
    uint64_t value() const;
    /* [expr.prim.id.unqual]/2: the variable a Name designates */
    Declaration named() const;
    /* [conv.lval]: the glvalue an LvalueToRvalue converts; [conv]: the
       operand a Conversion converts; [expr.unary.op]: the operand of & or
       * */
    Expression operand() const;
    /* [conv]: a Conversion's conversion */
    ConversionKind conversion() const;
    /* [expr.call]/1: the function a Call calls */
    Function called() const;
    /* [expr.call]/7: a Call's arguments, each converted to its parameter's
       type (or passed through the ellipsis, /12), in order */
    class Arguments;
    Arguments arguments() const;

  private:
    uint32_t argument_count() const;
    Expression argument(uint32_t i) const;
};

/* a call's arguments, for a range-for */
class Expression::Arguments
{
  public:
    class Iterator
    {
      public:
        Iterator(Expression call, uint32_t at) : call(call), at(at)
        {
        }
        Expression operator*() const
        {
            return call.argument(at);
        }
        Iterator &operator++()
        {
            at++;
            return *this;
        }
        /* (iterators of one range: the same call) */
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.call == b.call && a.at == b.at;
        }

      private:
        Expression call;
        uint32_t at;
    };
    explicit Arguments(Expression call) : call(call)
    {
    }
    Iterator begin() const
    {
        return {call, 0};
    }
    Iterator end() const
    {
        return {call, call.argument_count()};
    }
    [[nodiscard]] uint32_t size() const
    {
        return call.argument_count();
    }
    [[nodiscard]] bool empty() const
    {
        return size() == 0;
    }

  private:
    Expression call;
};

inline Expression::Arguments Expression::arguments() const
{
    return Arguments(*this);
}

} // namespace cplusplus::sema2
