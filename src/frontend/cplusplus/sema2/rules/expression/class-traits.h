/*
 * class-traits.h: [ext:clang_type_traits] what more than one trait asks of
 * a class.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* [meta.unary.prop] a POD: trivial and standard-layout ([class.prop]), of
   an array its element; a scalar is */
bool is_pod(Context &context, Type type);

} // namespace cplusplus::sema2
