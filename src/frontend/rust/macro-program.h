/* macro-program.h: a crate of procedural macros as a program */
#ifndef VCC_FRONTEND_RUST_MACRO_PROGRAM_H
#define VCC_FRONTEND_RUST_MACRO_PROGRAM_H

#include <string_view>

#include "unit.h"

namespace rust
{

/* what the program does, for proc_macro's own module `bridge` */
std::string_view macro_serving_source();
/* its `main`, for a module of the crate */
std::string_view macro_program_source(Unit &unit);

} // namespace rust
#endif
