/*
 * function-writer.h: what the analysis establishes of a function after
 * it is declared (Context::declare_function and its kin publish it): its
 * specifiers' effects, its role in its class, its definition.  Whether a
 * function may be any of these is the clause rules' to decide; this only
 * records it, in storage, and keeps the class's records that depend on
 * it (constructors, virtual table) in step.
 */
#pragma once

#include "context.h"

namespace cplusplus::sema2
{

class FunctionWriter
{
  public:
    FunctionWriter(Context &context, Function made)
        : context(context), made(made)
    {
    }
    /* [dcl.inline]/2: inline */
    void mark_inline();
    /* [class.static.mfct]: a static member */
    void static_member();
    /* [class.virtual]/1: virtual, a member of `of`, in slot `slot` of its
       virtual table (a new one past the last when none:
       [abi:vtable-components]); /4: final */
    void mark_virtual(Class of, Optional<uint32_t> slot, bool final_);
    /* [dcl.fct.def.general]: defined, with this body */
    void define(Statement body, FunctionParameters parameters,
                Scope parameter_scope);
    /* [dcl.fct.def.delete]/1: a deleted definition, one with no body */
    void deleted();
    /* [class.ctor]: a constructor of `of` */
    void constructor_of(Class of);
    /* [class.dtor]: the destructor of `of` */
    void destructor_of(Class of);
    /* [dcl.fct.def.default]/5: the default constructor or destructor of
       `of`, explicitly defaulted on its first declaration: trivial as the
       implicit one would be ([class.default.ctor]/3, [class.dtor]/8,
       decided with the class's subobjects) */
    void defaulted_in(Class of);
    /* [class.base.init]: a constructor's mem-initializers: the base
       classes and data members initialized, and their initializers */
    void member_initializers(CheckedSpan<const Declaration> initialized,
                             CheckedSpan<const Expression> initializers);

  private:
    Context &context;
    Function made;
};

} // namespace cplusplus::sema2
