/*
 * diagnostic-collect.h: what the layers said during a job, as the library's
 * diagnostics.
 *
 * Purpose: the engine's records with their locations looked up, and the lines
 * that a layer wrote as text because it has no engine.
 * Boundary: reads and changes nothing of either; which messages there are was
 * decided before.
 */
#ifndef VCC_VROOM_DIAGNOSTIC_COLLECT_H
#define VCC_VROOM_DIAGNOSTIC_COLLECT_H

#include <string_view>

#include "diag/diag.h"
#include "vroom/diagnostic.h"

namespace vroom
{

/* the engine must still be open: the locations are its unit's */
void records_collect(const diag::Engine &engine, Diagnostics &diagnostics);

/* "vcc: error: ..." and "FILE:LINE:COLUMN: error: ..." with the source line
   under it, as the layers write them; any other line is a remark */
void text_collect(std::string_view text, Diagnostics &diagnostics);

/* The same for a linker's: "PROGRAM: error: ..." starts a message, and the
   lines up to the next one are its notes */
void linker_text_collect(std::string_view text, Diagnostics &diagnostics);

} // namespace vroom
#endif
