/*
 * name.h: [basic.pre] names (doc/PLAN-sema2.md).
 *
 * [basic.pre]/4: "A name is a use of an identifier, operator-function-id,
 * literal-operator-id, or conversion-function-id": an identifier, the
 * preprocessor's number for it (equal spellings, equal numbers), or an
 * operator-function-id's operator; the names of constructors and
 * destructors are made from their class's; the conversion functions of a
 * class share one, told apart by their types.
 */
#pragma once

#include <stdint.h>

#include "common/hash.h"
#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/optional.h"

namespace cplusplus::sema2
{

class Name
{
  public:
    explicit constexpr Name(uint32_t identifier) : identifier(identifier)
    {
    }
    /* [class.ctor]/1: "Constructors do not have names": the name the
       constructors of the class named `class_name` are declared and
       looked up by in its scope, which no identifier is */
    static constexpr Name constructor_of(Name class_name)
    {
        return Name(class_name.identifier | constructor_bit);
    }
    constexpr bool is_constructor() const
    {
        return (identifier & constructor_bit) != 0;
    }
    /* [class.dtor]/1: the destructor of the class named `class_name`,
       declared by ~ class-name, its name in the class's scope (no
       identifier's either) */
    static constexpr Name destructor_of(Name class_name)
    {
        return Name(class_name.identifier | destructor_bit);
    }
    constexpr bool is_destructor() const
    {
        return (identifier & destructor_bit) != 0;
    }
    /* [over.oper]/1: the name of the operator functions of `op` (its
       primary spelling; `(` names operator(), `[` operator[]), unary or
       binary alike */
    static constexpr Name operator_of(PreprocessingOpOrPunc op)
    {
        return Name(operator_bit | static_cast<uint32_t>(op));
    }
    /* operator co_await, whose operator is a keyword: the operator Count */
    static constexpr Name operator_co_await()
    {
        return operator_of(PreprocessingOpOrPunc::Count);
    }
    /* [over.literal]/1: the name of the literal operators of a suffix,
       `spelled` the identifier operator""X (no program's) */
    static constexpr Name literal_operator(Name spelled)
    {
        return Name(spelled.identifier | literal_bit);
    }
    constexpr bool is_literal_operator() const
    {
        return (identifier & literal_bit) != 0;
    }
    constexpr bool is_operator() const
    {
        return (identifier & operator_bit) != 0;
    }
    /* the operator of an operator function's name */
    constexpr PreprocessingOpOrPunc operator_token() const
    {
        return static_cast<PreprocessingOpOrPunc>(identifier & 0xff);
    }
    /* an identifier's own: of no special member or operator function */
    constexpr bool is_identifier() const
    {
        return (identifier & (constructor_bit | destructor_bit | operator_bit |
                              conversion_bit | allocation_bit | literal_bit)) ==
               0;
    }
    /* [basic.stc.dynamic]/2: the names of the allocation and deallocation
       functions, operator new and operator delete, and of the arrays'
       operator new[] and operator delete[] */
    static constexpr Name allocation(bool delete_, bool array)
    {
        return Name(allocation_bit |
                    (static_cast<uint32_t>(delete_) * delete_bit) |
                    static_cast<uint32_t>(array));
    }
    constexpr bool is_allocation() const
    {
        return (identifier & allocation_bit) != 0;
    }
    constexpr bool is_deallocation() const
    {
        return is_allocation() && (identifier & delete_bit) != 0;
    }
    constexpr bool is_array_allocation() const
    {
        return is_allocation() && (identifier & 1) != 0;
    }
    /* [class.conv.fct]/1: the name the conversion functions of a class are
       declared and looked up by in its scope, of whatever type each
       converts to: that is its return type */
    static constexpr Name conversion_function()
    {
        return Name(conversion_bit);
    }
    constexpr bool is_conversion() const
    {
        return identifier == conversion_bit;
    }
    /* the class name a constructor's or destructor's name is made from,
       or itself */
    constexpr Name identifier_name() const
    {
        return Name(identifier &
                    ~(constructor_bit | destructor_bit | literal_bit));
    }
    friend constexpr bool operator==(Name a, Name b)
    {
        return a.identifier == b.identifier;
    }
    /* (as a record keeps it: Name(packed()) is the name again) */
    constexpr uint32_t packed() const
    {
        return identifier;
    }

    /* what a hash takes of it */
    constexpr uint32_t hashed() const
    {
        return identifier;
    }
    /* its bit in a scope's set of the names it may have */
    constexpr uint32_t bit() const
    {
        return uint32_t{1} << (common::hash_u64(identifier) >> 27);
    }

  private:
    friend class SourceReader;
    template <typename T> friend class cplusplus::Optional;
    Name() = default;
    static constexpr uint32_t constructor_bit = 0x80000000U;
    static constexpr uint32_t destructor_bit = 0x40000000U;
    static constexpr uint32_t operator_bit = 0x20000000U;
    static constexpr uint32_t allocation_bit = 0x10000000U;
    static constexpr uint32_t conversion_bit = 0x08000000U;
    static constexpr uint32_t literal_bit = 0x04000000U;
    static constexpr uint32_t delete_bit = 2;
    uint32_t identifier = 0;
};

} // namespace cplusplus::sema2
