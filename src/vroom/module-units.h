/*
 * module-units.h: C++20's modules between compiles ([module.unit]).
 *
 * Purpose: the file that a module unit's compile leaves for those that import
 * it, and what a build has to know before it compiles anything: which modules
 * a source provides and which it needs.
 * Boundary: both are made of the unit's text after phase 4.  What the text
 * declares is cplusplus/module-file.h's to say.
 */
#ifndef VCC_VROOM_MODULE_UNITS_H
#define VCC_VROOM_MODULE_UNITS_H

#include "compile-options.h"

namespace vroom
{

/* the unit in a module file, as the source of a compile: its text, with the
   standard that it was written with, whatever the command says */
[[nodiscard]] Status module_file_open(CompileJob &job, SourceText &source,
                                      Diagnostics &diagnostics);

/* the module file of a unit with this text; false: it declares no module that
   another unit can import */
[[nodiscard]] bool module_file_write(const CompileJob &job,
                                     std::string_view text, List<uint8_t> &to);

/* the modules that `text` provides and needs, in the JSON of WG21's P1689, as
   clang-scan-deps writes it */
void module_dependencies_write(const CompileJob &job, std::string_view text,
                               List<uint8_t> &to);

} // namespace vroom
#endif
