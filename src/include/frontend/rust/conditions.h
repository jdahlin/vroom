/*
 * conditions.h: what holds of a target in #[cfg] and in `--print=cfg`
 * (reference.cfg.options).
 *
 * One table for both: a build script goes by the list, and the crate that it is
 * for by #[cfg].
 */
#ifndef VCC_FRONTEND_RUST_CONDITIONS_H
#define VCC_FRONTEND_RUST_CONDITIONS_H

#include <string_view>

#include "common/buffer.h"
#include "frontend/rust/compile.h"

namespace rust
{

struct ConditionTarget {
    int target = 0; /* pp::PpLinuxX8664 and the others */
    bool is_msvc = false;
    bool unwinds = true;
    DebugFormat debug_format = DebugFormat::Full;
};

/* cfg(name = "value") */
bool condition_holds(const ConditionTarget &target, std::string_view name,
                     std::string_view value);

/* adds those that hold, each `name="value"` or `name` and a newline, sorted.
   What only a nightly rustc says is not among them */
void conditions_print(const ConditionTarget &target, bool has_debug_assertions,
                      common::Buffer &text);

} // namespace rust
#endif
