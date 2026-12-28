/*
 * codegen-options.cpp: the defaults of code generation (codegen_options_resolve).
 * They are clang's for each target; the old driver's same rules are
 * driver/job.cpp's job_defaults.
 */
#include "vroom/options.h"

namespace vroom
{

bool language_has_exceptions(const LanguageOptions &language)
{
    if (const auto *c = std::get_if<COptions>(&language))
        return c->exceptions;
    if (const auto *cxx = std::get_if<CxxOptions>(&language))
        return cxx->exceptions;
    return false;
}

static Relocation relocation_default(const Target &target)
{
    if (target.system == System::Linux)
        return Relocation::PositionIndependentExecutable;
    return Relocation::Static;
}

CodegenOptions codegen_options_resolve(const CodegenRequest &request,
                                       const Target &target,
                                       const LanguageOptions &language)
{
    const bool windows = target.system == System::Windows;
    CodegenOptions options = {
        .level = request.level,
        .relocation = request.relocation.value_or(relocation_default(target)),
        .signed_overflow = request.signed_overflow,
        .visibility = request.visibility,
        .debug = request.debug,
        /* x86-64 has the register to spare for once it optimizes */
        .frame_pointer = request.frame_pointer.value_or(
            target.architecture != Architecture::X64 ||
            request.level == OptimizationLevel::O0),
        .unwind_tables =
            request.unwind_tables.value_or(!windows && !request.freestanding),
        .freestanding = request.freestanding,
        .function_sections = request.function_sections,
        .data_sections = request.data_sections};
    /* an exception finds its way by them, whatever was said (clang) */
    if (!windows && language_has_exceptions(language))
        options.unwind_tables = true;
    return options;
}

} // namespace vroom
