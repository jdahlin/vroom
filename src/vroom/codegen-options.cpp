/*
 * codegen-options.cpp: the defaults of code generation (codegen_options_resolve).
 * They are clang 23's, as its -### shows them for each target.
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

static bool is_wasm(const Target &target)
{
    return target.architecture == Architecture::Wasm32 ||
           target.architecture == Architecture::Wasm64;
}

static Relocation relocation_resolve(const CodegenRequest &request,
                                     const Target &target)
{
    /* these systems have no other code, also when a command asks */
    if (target.system == System::Darwin || target.system == System::Windows)
        return Relocation::PositionIndependent;
    if (request.relocation)
        return *request.relocation;
    if (target.system == System::Linux)
        return Relocation::PositionIndependentExecutable;
    return Relocation::Static;
}

static bool frame_pointer_default(const Target &target, OptimizationLevel level)
{
    if (is_wasm(target) || target.system == System::Windows)
        return false;
    if (target.system == System::Darwin ||
        target.architecture == Architecture::A64)
        return true;
    /* x86-64 has the register to spare for once it optimizes */
    return level == OptimizationLevel::O0;
}

static bool unwind_tables_resolve(const CodegenRequest &request,
                                  const Target &target,
                                  const LanguageOptions &language)
{
    if (is_wasm(target))
        return false;
    /* an exception finds its way by them, whatever was said */
    if (language_has_exceptions(language))
        return true;
    return request.unwind_tables.value_or(!request.freestanding);
}

CodegenOptions codegen_options_resolve(const CodegenRequest &request,
                                       const Target &target,
                                       const LanguageOptions &language)
{
    /* Microsoft's compiler has always let it wrap, and programs rely on it */
    const SignedOverflow overflow_default = target.abi == Abi::Microsoft
                                                ? SignedOverflow::Wraps
                                                : SignedOverflow::Undefined;
    return {.level = request.level,
            .relocation = relocation_resolve(request, target),
            .signed_overflow =
                request.signed_overflow.value_or(overflow_default),
            .visibility = request.visibility,
            .debug = request.debug,
            .frame_pointer = request.frame_pointer.value_or(
                frame_pointer_default(target, request.level)),
            .unwind_tables = unwind_tables_resolve(request, target, language),
            .freestanding = request.freestanding,
            .function_sections = request.function_sections,
            .data_sections = request.data_sections};
}

} // namespace vroom
