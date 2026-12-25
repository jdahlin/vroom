/*
 * virtual-functions.h: [class.virtual] what a member function is as a
 * virtual one and what it overrides, as it is declared and once its class
 * is complete.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

struct VirtualSpecifiers;

class VirtualFunctionRules
{
  public:
    explicit VirtualFunctionRules(Context &context) : context(context)
    {
    }
    /* [class.mem]/1: the virt-specifier-seq `seq` (none: no change) */
    void virt_specifiers(SyntaxElement seq, VirtualSpecifiers &out) const;
    /* [class.virtual]/2, /5: the member function `f` of `of`, just declared
       by `id` */
    Checked declared(SyntaxElement id, Function f, Class of,
                     const VirtualSpecifiers &virtuals);
    /* ... of a class template specialization, as `pattern` is declared */
    Checked instantiated(Function f, Class of, Function pattern);
    /* [impl.clang] the static member function `f` of `of` would override a
       virtual function if it were not static */
    Checked static_overrides_none(Function f, Class of);
    /* [class.virtual]/2: whether `f`, a member of `of`, overrides one */
    static bool overrides_any(Function f, Class of);
    /* [class.virtual]/2, /4, /17: what the functions of `of` and of its
       bases override, once it is complete */
    void completed(Class of);
    /* [except.spec]/4: of the complete class `of`, whose members' exception
       specifications are known */
    Checked exceptions_no_laxer(Class of);
    /* ... and of the classes nested in it; each a recovery point */
    void nested_exceptions_no_laxer(Class of);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
