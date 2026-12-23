/*
 * class-traits.h: [ext:clang_type_traits] what more than one trait asks of
 * a class.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* [class.prop]/2: a trivial class "has one or more eligible default
   constructors ..., all of which are trivial" ([ext:clang_type_traits] a
   deleted one too) */
bool has_trivial_default(Class c);

/* [meta.unary.prop] a POD: trivial and standard-layout ([class.prop]), of
   an array its element; a scalar is */
bool is_pod(Context &context, Type type);

} // namespace cplusplus::sema2
