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
    friend constexpr bool operator==(Name a, Name b)
    {
        return a.identifier == b.identifier;
    }

  private:
    friend class SourceReader;
    friend class NameIndex;
    template <typename T> friend class cplusplus::Optional;
    Name() = default;
    uint32_t identifier = 0;
};

} // namespace cplusplus::sema2
