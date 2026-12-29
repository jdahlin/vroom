/*
 * thread-safety.h: clang's -Wthread-safety ([impl.clang]): which locks a
 * function holds where, by the attributes that say what a class, a function
 * and a variable have to do with them.
 */
#pragma once

#include "../../context/context.h"
#include "../declaration/attributes.h"

namespace cplusplus::sema2
{

class ThreadSafetyRules
{
  public:
    explicit ThreadSafetyRules(Context &context) : context(context)
    {
    }
    /* an attribute of a declaration's: kept, if it is one of these, for the
       functions analysed later.  The locks it names may not be declared
       yet, and are looked up when they are asked for */
    void declared(const syntax::SyntaxAttribute &a,
                  const SourceReader::AttributeToken &token,
                  AttributeEffects &effects);
    /* the body of `f`, which is defined */
    void body(Function f);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
