/*
 * name.h: [basic.pre] names (doc/PLAN-sema2.md).
 *
 * [basic.pre]/4: "A name is a use of an identifier, operator-function-id,
 * literal-operator-id, or conversion-function-id": an identifier alone so
 * far, the preprocessor's number for it (equal spellings, equal numbers).
 */
#pragma once

#include <stdint.h>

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
    /* the class name a constructor's or destructor's name is made from,
       or itself */
    constexpr Name identifier_name() const
    {
        return Name(identifier & ~(constructor_bit | destructor_bit));
    }
    friend constexpr bool operator==(Name a, Name b)
    {
        return a.identifier == b.identifier;
    }

  private:
    friend class SourceReader;
    friend class NameIndex;
    template <typename T> friend class cplusplus::Optional;
    Name() = default;
    static constexpr uint32_t constructor_bit = 0x80000000U;
    static constexpr uint32_t destructor_bit = 0x40000000U;
    uint32_t identifier = 0;
};

} // namespace cplusplus::sema2
