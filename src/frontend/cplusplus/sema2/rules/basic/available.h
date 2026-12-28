/*
 * available.h: whether a declaration may be used where it is named: the
 * attributes deprecated and unavailable.
 */
#pragma once

#include "../../context/context.h"
#include "../../context/restore.h"

namespace cplusplus::sema2
{

/* [ext:gnu_attributes] unavailable: a use of `used`, a function, variable
   or data member, is ill-formed, but in another unavailable declaration */
Checked available(Context &context, Location at, Declaration used);

/* [dcl.attr.deprecated]: while a declaration is analysed, whose attributes may
   come after the names it uses: those deprecated are warned of at the end,
   unless it is deprecated.  In a function's body (not `waits`) they are at
   once */
class DeprecatedUses
{
  public:
    explicit DeprecatedUses(Context &context, bool waits = true);
    ~DeprecatedUses();
    DeprecatedUses(const DeprecatedUses &) = delete;
    DeprecatedUses &operator=(const DeprecatedUses &) = delete;

  private:
    Context &context;
    Restore<Context::DeprecatedPlace> place;
    uint32_t from;
};

} // namespace cplusplus::sema2
