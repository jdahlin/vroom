/*
 * translation-unit.h: [basic.link] Program and linkage: the steps of a
 * translation unit's analysis (sema2.cpp calls them).
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* what waits for all of a translation unit's declarations:
   [temp.point]/8's definitions at its end, the uses that needed a
   definition */
void end_of_translation_unit(Context &context);

} // namespace cplusplus::sema2
