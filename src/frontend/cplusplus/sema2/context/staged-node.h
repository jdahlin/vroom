/*
 * staged-node.h: what expression and statement nodes share.  A node is
 * made with `new (context)` into a slot of the context's ring (its header
 * holds the context), builds its record in its constructor, and is
 * appended to its table when it converts to its handle.  A node is never
 * kept: the slot is reused, so a node's operands may make their own in
 * its new-initializer.
 */
#pragma once

#include "context.h"

namespace cplusplus::sema2
{

class StagedNode
{
  public:
    static void *operator new(size_t size, Context &context);
    /* only `new (context)`: a node lives in its context's slot */
    static void *operator new(size_t size) = delete;
    /* (pairs with the above; the slot is the context's) */
    static void operator delete(void *, Context &)
    {
    }

  protected:
    /* the context operator new put in the slot's header, before the node */
    static Context *header_context(const void *node);
};

} // namespace cplusplus::sema2
