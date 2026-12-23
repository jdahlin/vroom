/*
 * function-name.h: [ext:clang_predefined_names] the name of a function as
 * __func__ and __builtin_FUNCTION() give it, and as __PRETTY_FUNCTION__ and
 * std::source_location::function_name() do.
 */
#pragma once

#include "../../context/written-signature.h"

namespace cplusplus::sema2
{

/* (of an implicit constructor: `in` is its class) */
void append_function_name(Context &context, DiagnosticText &out,
                          Declaration in);
/* false: a spelling which is not analysed yet, or one too long to keep */
bool append_pretty_function_name(Context &context, DiagnosticText &out,
                                 Declaration in);

} // namespace cplusplus::sema2
