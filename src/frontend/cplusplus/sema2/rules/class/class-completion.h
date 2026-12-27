/*
 * class-completion.h: [class.mem]/7: a class is complete at the closing
 * brace of its class-specifier, an instantiation's or a closure type's
 * where its members are made.  What [class] and [basic.types] say of it
 * then, from what its subobjects' classes are, is decided here once and
 * read through the model (Class::is_standard_layout, is_abstract,
 * is_literal, ...).
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* Class::has_undestroyable_subobject, of the members declared so far */
bool undestroyable_subobject(Class c);

class ClassCompletion
{
  public:
    explicit ClassCompletion(Context &context) : context(context)
    {
    }
    /* lays `defined` out and records its properties: its members and bases
       are all declared, their classes complete */
    void complete(Class defined);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
