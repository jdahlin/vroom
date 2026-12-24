/*
 * symbol-pragmas.h: [ext:gnu_pragmas] #pragma weak and redefine_extname.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class SymbolPragmaRules
{
  public:
    explicit SymbolPragmaRules(Context &context) : context(context)
    {
    }
    /* the pragmas written before `written` */
    void before(SyntaxRef written);
    /* a function or variable is declared: the pragmas that waited for it */
    void declared(Declaration entity);
    /* the end of the translation unit: a weak one never declared is
       reported */
    void finish();

  private:
    void apply_first(size_t count);

    Context &context;
};

} // namespace cplusplus::sema2
