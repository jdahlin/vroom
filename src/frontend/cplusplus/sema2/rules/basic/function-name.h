/*
 * function-name.h: [ext:clang_predefined_names] the name of a function as
 * __func__ and __builtin_FUNCTION() give it, and as __PRETTY_FUNCTION__ and
 * std::source_location::function_name() do.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* (of an implicit constructor: `in` is its class) */
void append_function_name(Context &context, DiagnosticText &out,
                          Declaration in);
/* false: a spelling which is not analysed yet (a template's, a lambda's, a
   local class's or an inline namespace's member's) */
bool append_pretty_function_name(Context &context, DiagnosticText &out,
                                 Declaration in);

} // namespace cplusplus::sema2
