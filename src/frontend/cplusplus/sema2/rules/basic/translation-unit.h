/*
 * translation-unit.h: [basic.link] Program and linkage: the steps of a
 * translation unit's analysis (sema2.cpp calls them).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* its declarations, in order, and what its end decides */
void analyse_translation_unit(Context &context,
                              syntax::TranslationUnit written);

/* what waits for all of a translation unit's declarations:
   [temp.point]/7's definitions at its end, the uses that needed a
   definition */
void end_of_translation_unit(Context &context);

} // namespace cplusplus::sema2
