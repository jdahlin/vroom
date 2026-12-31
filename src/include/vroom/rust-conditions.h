/*
 * rust-conditions.h: what #[cfg] says of a target, for who asks without a
 * source (rustc's --print=cfg).
 */
#ifndef VCC_VROOM_RUST_CONDITIONS_H
#define VCC_VROOM_RUST_CONDITIONS_H

#include "common/buffer.h"
#include "vroom/diagnostic.h"
#include "vroom/options.h"

namespace vroom
{

/* adds each as `name="value"` or `name` and a newline, sorted.  `options`: as
   the command has them; what it left open follows from `codegen` */
[[nodiscard]] Status rust_conditions_print(const RustOptions &options,
                                           const CodegenRequest &codegen,
                                           const Target &target,
                                           Diagnostics &diagnostics,
                                           common::Buffer &text);

} // namespace vroom
#endif
