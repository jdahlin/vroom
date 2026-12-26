/*
 * translation-unit.h: [basic.link] Program and linkage: the steps of a
 * translation unit's analysis (sema2.cpp calls them).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* the declarations parsed so far, in order, of a translation unit the
   parser has not finished: the nodes of its first top-level declarations */
void analyse_leading_declarations(Context &context,
                                  const OwnedArray<NodeIndex> &parsed);

/* its declarations, in order, after the first `leading` ones (analysed
   already), and what its end decides */
void analyse_translation_unit(Context &context, syntax::TranslationUnit written,
                              uint32_t leading);

/* what waits for all of a translation unit's declarations:
   [temp.point]/7's definitions at its end, the uses that needed a
   definition */
void end_of_translation_unit(Context &context);

} // namespace cplusplus::sema2
