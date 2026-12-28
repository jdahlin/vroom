/*
 * static-assert.h: [dcl.pre]/6 static_assert-declarations.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class StaticAssertRules
{
  public:
    explicit StaticAssertRules(Context &context) : context(context)
    {
    }
    /* [dcl.pre]/6: a static_assert-declaration */
    Checked static_assert_declaration(StaticAssertDeclaration written);
    Analysed<Optional<Expression>>
    static_assert_kept(StaticAssertDeclaration written);
    /* a kept one's condition with an instantiation's arguments (`written`
       0: constrained aliases' checks, [temp.names]/7) */
    Checked instantiated_assertion(uint32_t written, Expression condition,
                                   Location at);
    /* a message's string-literal, its text without its quotes appended to
       `message`; false for one with a prefix or an escape other than a simple one */
    static bool message_text(Context &context, SyntaxElement literal,
                             common::Buffer *message);

  private:
    Checked static_assert_holds(StaticAssertDeclaration written,
                                Expression analysed);
    [[gnu::cold, gnu::noinline]] Failed
    static_assert_failed(StaticAssertDeclaration written, Expression condition);
    Context &context;
};

} // namespace cplusplus::sema2
