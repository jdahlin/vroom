/*
 * codegen-options.cpp: the defaults of code generation (codegen_options_resolve).
 * They are clang 23's, as its -### shows them for each target.
 */
#include <array>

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
    return request.unwind_tables.value_or(!request.settings.freestanding);
}

/* The level that turns each optimization on; every one has a row */
struct OptimizationDefault {
    Optimization optimization;
    OptimizationLevel level;
};
static constexpr auto optimization_defaults = std::to_array<
    OptimizationDefault>({
    {.optimization = Optimization::Inlining, .level = OptimizationLevel::O1},
    {.optimization = Optimization::InlineFunctions,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::RotateLoops, .level = OptimizationLevel::O1},
    {.optimization = Optimization::ReorderBlocks,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::ShrinkWrap, .level = OptimizationLevel::O1},
    {.optimization = Optimization::Vectorize, .level = OptimizationLevel::O2},
    {.optimization = Optimization::SlpVectorize,
     .level = OptimizationLevel::O2},
    {.optimization = Optimization::UnrollLoops, .level = OptimizationLevel::O2},
    {.optimization = Optimization::HoistLoopConstants,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::AddressClone,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::CarryFlags, .level = OptimizationLevel::O1},
    {.optimization = Optimization::RedundantExtensions,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::SinkIncrements,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::HoistLoopLoads,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::HoistLoopValues,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::HoistLoopAddresses,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::DeleteNullPointerChecks,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::SortedTables,
     .level = OptimizationLevel::O2},
    {.optimization = Optimization::StrictAliasing,
     .level = OptimizationLevel::O1},
    {.optimization = Optimization::SiblingCalls,
     .level = OptimizationLevel::O1},
});
static_assert(optimization_defaults.size() == optimization_count);

static OptimizationSet optimizations_resolve(const CodegenRequest &request,
                                             const Target &target)
{
    const OptimizationLevel level = request.settings.level;
    const OptimizationSet on = request.optimizations_on;
    const OptimizationSet off = request.optimizations_off;
    OptimizationSet result;
    /* (the two levels for size are O2 with exceptions: they stand behind O3,
       so the comparison holds for them) */
    for (const OptimizationDefault &row : optimization_defaults)
        result.set(row.optimization, level >= row.level);
    if (level == OptimizationLevel::MinimumSize)
        result.set(Optimization::Vectorize, false);
    if (level >= OptimizationLevel::Size)
        result.set(Optimization::UnrollLoops, false);
    /* (Microsoft's compiler does not reason from types) */
    if (target.abi == Abi::Microsoft)
        result.set(Optimization::StrictAliasing, false);
    result.bits = (result.bits | on.bits) & ~off.bits;
    if (!on.has(Optimization::Inlining) && !off.has(Optimization::Inlining))
        result.set(Optimization::Inlining,
                   result.has(Optimization::InlineFunctions));
    return result;
}

/* the C and C++ standards say so since 2011 */
static bool finite_loops_default(const LanguageOptions &language)
{
    if (const auto *c = std::get_if<COptions>(&language))
        return c->standard >= CStandard::C11;
    if (const auto *cxx = std::get_if<CxxOptions>(&language))
        return cxx->standard >= CxxStandard::Cxx11;
    return false;
}

/* what needs more than one choice to be allowed */
static CodegenSettings settings_resolve(const CodegenRequest &request)
{
    CodegenSettings settings = request.settings;
    FloatOptions &floating = settings.floating;
    /* another order gives other zeros and other exceptions */
    floating.reassociates =
        floating.reassociates && !floating.signed_zeros &&
        request.float_exceptions == FloatExceptions::Ignored;
    return settings;
}

CodegenOptions codegen_options_resolve(const CodegenRequest &request,
                                       const Target &target,
                                       const LanguageOptions &language)
{
    /* Microsoft's compiler has always let it wrap, and programs rely on it */
    const SignedOverflow overflow_default = target.abi == Abi::Microsoft
                                                ? SignedOverflow::Wraps
                                                : SignedOverflow::Undefined;
    const bool is_darwin = target.system == System::Darwin;
    /* these C libraries' functions leave errno alone */
    const bool errno_untouched =
        is_darwin || is_wasm(target) ||
        (target.system == System::Linux && target.c_library == CLibrary::Musl);
    const bool stack_protected = is_darwin && !request.settings.freestanding;
    return {.settings = settings_resolve(request),
            .optimizations = optimizations_resolve(request, target),
            .relocation = relocation_resolve(request, target),
            .signed_overflow =
                request.signed_overflow.value_or(overflow_default),
            .float_exceptions =
                request.float_exceptions.value_or(FloatExceptions::Ignored),
            .stack_protector = request.stack_protector.value_or(
                stack_protected ? StackProtector::Basic : StackProtector::None),
            .math_errno = request.math_errno.value_or(!errno_untouched),
            .finite_loops =
                request.finite_loops.value_or(finite_loops_default(language)),
            .frame_pointer = request.frame_pointer.value_or(
                frame_pointer_default(target, request.settings.level)),
            .unwind_tables = unwind_tables_resolve(request, target, language)};
}

static bool has_code_model(Architecture architecture, CodeModel model)
{
    if (model == CodeModel::Small)
        return true;
    if (architecture == Architecture::X64)
        return model != CodeModel::Tiny;
    return architecture == Architecture::A64 &&
           (model == CodeModel::Tiny || model == CodeModel::Large);
}

ProcessorChoices choices_unsupported(const CodegenSettings &settings,
                                     const Target &target)
{
    const Architecture architecture = target.architecture;
    ProcessorChoices unsupported;
    if (!has_code_model(architecture, settings.code_model))
        unsupported.add(ProcessorChoice::CodeModel);
    if (settings.strict_alignment && architecture != Architecture::A64)
        unsupported.add(ProcessorChoice::StrictAlignment);
    if (settings.branches.call_thunks && architecture != Architecture::X64)
        unsupported.add(ProcessorChoice::CallThunks);
    for (const std::string_view word : target.features) {
        std::string_view name = word;
        name.remove_prefix(!name.empty());
        if (!processor_feature_known(architecture, name))
            unsupported.add(ProcessorChoice::CpuFeatures);
    }
    return unsupported;
}

} // namespace vroom
