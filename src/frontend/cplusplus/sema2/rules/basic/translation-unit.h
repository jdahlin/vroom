/*
 * translation-unit.h: [basic.link]/1 the analysis of a translation unit.
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* its declarations, in order, and what its end decides */
void analyse_translation_unit(Context &context,
                              syntax::TranslationUnit written);

} // namespace cplusplus::sema2
