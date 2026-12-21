/*
 * class-layout.h: [abi:class-types]: the layout of a class once it is
 * complete: its virtual table pointer, its bases' and non-static data
 * members' offsets (bit-fields' units and shifts), its size, alignment,
 * data size and whether it is a POD for the purpose of layout, recorded in
 * storage; read through the model (Class::size, alignment, data_size,
 * BaseClass offsets, DataMember::offset) and Context::layout.  What the
 * target decides (a pointer's and each fundamental type's size and
 * alignment) comes from the context.
 */
#pragma once

#include "context.h"

namespace cplusplus::sema2
{

class ClassLayout
{
  public:
    explicit ClassLayout(Context &context) : context(context)
    {
    }
    /* `c`'s layout, recorded (none recorded, its size 0, when the model
       does not lay it out: an empty base the ABI would move) */
    void lay_out(Class c);

  private:
    static bool overlaps_empty(const OwnedArray<Class> &empty_at_zero,
                               Class placed);
    Context &context;
};

} // namespace cplusplus::sema2
