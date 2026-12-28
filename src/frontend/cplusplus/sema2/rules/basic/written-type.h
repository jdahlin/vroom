/*
 * written-type.h: [impl.clang] a type as the program wrote it, for a
 * diagnostic: 'PT' (aka 'std::packaged_task<int ()>'), 'ex::nonesuch'.  It is
 * read from the tokens when an error needs it: nothing is kept for it.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class WrittenType
{
  public:
    /* the class `c` of the object being initialized (Context::initialized),
       else as types are named */
    WrittenType(Context &context, Class c);
    /* in quotes: 'PT' (aka 'N::P<int>') */
    const char *text() const
    {
        return out.text();
    }

  private:
    DiagnosticText out;
};

} // namespace cplusplus::sema2
