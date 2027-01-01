/* rust-conditions.cpp: a target's #[cfg] conditions (vroom/rust-conditions.h).
 */
#include "vroom/rust-conditions.h"

#include "compile-target.h"
#include "frontend/rust/conditions.h"

namespace vroom
{

Status rust_conditions_print(const RustOptions &options,
                             const CodegenRequest &codegen,
                             const Target &target, Diagnostics &diagnostics,
                             common::Buffer &text)
{
    CompileTarget found;
    const Status status = compile_target_find(
        target, codegen.settings.general_registers_only, found, diagnostics);
    if (status != Status::Ok)
        return status;
    const LanguageOptions resolved =
        language_options_resolve(options, codegen, target);
    const auto &rust = *std::get_if<RustOptions>(&resolved);
    rust::conditions_print(
        {.target = found.preprocessor_target,
         .is_msvc = found.is_microsoft(),
         .unwinds = !rust.panic_aborts,
         .debug_format = static_cast<rust::DebugFormat>(rust.debug_format)},
        *rust.debug_assertions, text);
    return Status::Ok;
}

} // namespace vroom
