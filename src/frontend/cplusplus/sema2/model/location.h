/*
 * location.h: where in the source an entity, expression or statement was
 * written (doc/PLAN-sema2.md).  Opaque to rules and the model: only the
 * context makes one, from syntax, and reads it, to report a diagnostic.
 */
#pragma once

#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/parse.h"

namespace cplusplus::sema2
{

class Location
{
  private:
    friend class SourceReader;
    template <typename T> friend class cplusplus::Optional;
    Location() = default;
    explicit Location(TokenIndex token) : token(token)
    {
    }
    TokenIndex token;

  public:
    /* its token's among the translation unit's */
    uint32_t token_number() const
    {
        return token.index();
    }
    friend bool operator==(const Location &a, const Location &b) = default;
};

} // namespace cplusplus::sema2
