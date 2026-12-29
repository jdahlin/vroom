/*
 * translation-unit.h: [basic.link] Program and linkage: the steps of a
 * translation unit's analysis (sema2.cpp calls them).
 */
#pragma once

namespace cplusplus::sema2
{

/* the declarations parsed so far, in order, of a translation unit the
   parser has not finished: the nodes of its first top-level declarations */
void analyse_leading_declarations(Context &context,
                                  const OwnedArray<NodeIndex> &parsed);

/* the units that the module- and import-declarations `parsed` import, for a
   translation unit that is going to have these declarations.  false: one
   is not found */
bool analyse_units_ahead(Context &context, const OwnedArray<NodeIndex> &parsed);

/* its declarations, in order, after the first `leading` ones (analysed
   already), and what its end decides */
void analyse_translation_unit(Context &context, syntax::TranslationUnit written,
                              uint32_t leading);
/* one module unit's declarations: the translation unit's own, after the first
   `leading` ones, or an imported one's */
void analyse_module_unit(Context &context, syntax::TranslationUnit written,
                         uint32_t leading = 0);

/* what waits for all of a translation unit's declarations:
   [temp.point]/7's definitions at its end, the uses that needed a
   definition */
void end_of_translation_unit(Context &context);

} // namespace cplusplus::sema2
