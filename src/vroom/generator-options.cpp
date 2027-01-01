/* generator-options.cpp: a job as the code generator's options (compile-options.h). */
#include <string.h>

#include "arch/a64/features.h"
#include "arch/wasm/features.h"
#include "compile-options.h"
#include "obj/obj.h"
#include "predefined-macros.h"

namespace vroom
{

static int level_number(OptimizationLevel level)
{
    switch (level) {
    case OptimizationLevel::O0:
        return 0;
    case OptimizationLevel::O1:
        return 1;
    case OptimizationLevel::O3:
        return 3;
    case OptimizationLevel::O2:
    case OptimizationLevel::Size:
    case OptimizationLevel::MinimumSize:
        break;
    }
    return 2;
}

/* WebAssembly without simd128 has no vectors: each operation on one would be
   several on its lanes, larger and slower than the loop as it is written */
static bool has_vectors(const CompileTarget &target)
{
    return !target.is_wasm() ||
           (target.wasm_features & wasm::FeatureSimd128) != 0;
}

static cc::Optimizations optimizations_of(OptimizationSet set,
                                          const CompileTarget &target)
{
    using enum Optimization;
    static_assert(cc::CcOptimizationCount + 1 == optimization_count,
                  "each has its line here (SiblingCalls has its own field)");
    return {.inlining = set.has(Inlining),
            .inline_functions = set.has(InlineFunctions),
            .rotate_loops = set.has(RotateLoops),
            .reorder_blocks = set.has(ReorderBlocks),
            .shrink_wrap = set.has(ShrinkWrap),
            .vectorize = set.has(Vectorize) && has_vectors(target),
            .slp_vectorize = set.has(SlpVectorize),
            .unroll_loops = set.has(UnrollLoops),
            .hoist_loop_constants = set.has(HoistLoopConstants),
            .address_clone = set.has(AddressClone),
            .carry_flags = set.has(CarryFlags),
            .redundant_extensions = set.has(RedundantExtensions),
            .sink_increments = set.has(SinkIncrements),
            .hoist_loop_loads = set.has(HoistLoopLoads),
            .hoist_loop_values = set.has(HoistLoopValues),
            .hoist_loop_addresses = set.has(HoistLoopAddresses),
            .delete_null_pointer_checks = set.has(DeleteNullPointerChecks),
            .sorted_tables = set.has(SortedTables),
            .strict_aliasing = set.has(StrictAliasing)};
}

/* empty: null, which is "none" to the code generator */
static const char *c_text(std::string_view text, Storage &storage)
{
    return text.empty() ? nullptr : storage.text_copy(text).data();
}

static cc::VirAids vir_aids(const VirInspection &asked, int listing,
                            Storage &storage)
{
    cc::CompareMerge compares = cc::CompareMerge::Select;
    if (asked.compares == CompareMerging::All)
        compares = cc::CompareMerge::All;
    else if (asked.compares == CompareMerging::None)
        compares = cc::CompareMerge::None;
    return {.verify = asked.verified,
            .reread = asked.reread,
            .dump = asked.dumped,
            .report = asked.functions_reported,
            .no_check = !asked.allocation_checked,
            .stats = asked.statistics,
            .vectorize_report = asked.loops_reported,
            .ccmp = compares,
            .probe = asked.probes,
            .map = asked.edits_mapped,
            .map_function = c_text(asked.mapped_function, storage),
            .passes = c_text(asked.passes, storage),
            .bisect = asked.pass_limit.has_value(),
            .bisect_limit = asked.pass_limit.value_or(0),
            .bisect_print = asked.limited_things_listed,
            .bisect_function = c_text(asked.limited_function, storage),
            .dump_after = c_text(asked.dumped_after, storage),
            .dump_only = asked.stops_after_dump,
            .dump_fd = listing + 1};
}

static int visibility_of(Visibility visibility, const CompileTarget &target)
{
    switch (visibility) {
    case Visibility::Default:
        /* a wasm module shows only what it says it does */
        return target.is_wasm() ? obj::StvHidden : obj::StvDefault;
    case Visibility::Hidden:
        return obj::StvHidden;
    case Visibility::Protected:
        break;
    }
    return obj::StvProtected;
}

static cc::TlsModel thread_local_model_of(ThreadLocalModel model)
{
    switch (model) {
    case ThreadLocalModel::GlobalDynamic:
        return cc::TlsModel::
            None; /* the default: a better one where it holds */
    case ThreadLocalModel::LocalDynamic:
        return cc::TlsModel::LocalDynamic;
    case ThreadLocalModel::InitialExec:
        return cc::TlsModel::InitialExec;
    case ThreadLocalModel::LocalExec:
        break;
    }
    return cc::TlsModel::LocalExec;
}

/* only ELF code differs by it */
static int position_of(const CompileJob &job, const CompileTarget &target)
{
    if (target.is_windows() || target.is_darwin())
        return 0;
    switch (job.codegen.relocation) {
    case Relocation::Static:
        return 0;
    case Relocation::PositionIndependentExecutable:
        return 1;
    case Relocation::PositionIndependent:
        break;
    }
    return 2;
}

/* C's errors that a command makes warnings of, or nothing: the bits of
   cc::Options::conv_warn, and the implicit declarations of C89 */
static void c_errors_allow(const CompileJob &job, cc::Options &options)
{
    for (const WarningChoice &choice : job.diagnostics.warnings) {
        if (choice.state != WarningState::Off &&
            choice.state != WarningState::NotError)
            continue;
        if (choice.group == "implicit-int")
            options.implicit_int = 1;
        else if (choice.group == "implicit-function-declaration")
            options.implicit_fn = 1;
        else if (choice.group == "int-conversion")
            options.conv_warn |= 1;
        else if (choice.group == "incompatible-pointer-types")
            options.conv_warn |= 2 | 4;
        else if (choice.group == "incompatible-function-pointer-types")
            options.conv_warn |= 4;
    }
}

bool is_kernel(const CompileJob &job)
{
    for (const MacroAction &action : job.preprocessor.actions)
        if (action.kind == MacroActionKind::Define &&
            (action.text == "__KERNEL__" ||
             action.text.starts_with("__KERNEL__=")))
            return true;
    return false;
}

static void language_set(const CompileJob &job, const CompileTarget &target,
                         cc::Options &options)
{
    const CFamilyOptions *family = nullptr;
    bool has_exceptions = false;
    bool ignores_exceptions =
        target.is_wasm() && !job.codegen.settings.wasm_exceptions;
    options.rtti = 1;
    if (const auto *c = std::get_if<COptions>(&job.source.language)) {
        family = &c->family;
        has_exceptions = c->exceptions;
        options.std = c_standard_number(c->standard);
        options.implicit_int = options.implicit_fn = options.std == 89;
        options.gnu89_inline = *c->gnu_inline;
        options.c2y = c->standard == CStandard::C2y;
        options.strict_std = !c->gnu_extensions;
        options.ms_anon = *c->anonymous_tagged_records;
        options.vcc_kernel = is_kernel(job);
        c_errors_allow(job, options);
    } else if (const auto *cxx =
                   std::get_if<CxxOptions>(&job.source.language)) {
        family = &cxx->family;
        has_exceptions = cxx->exceptions;
        ignores_exceptions = ignores_exceptions || cxx->handlers_ignored;
        options.strict_std = !cxx->gnu_extensions;
        options.ms_anon = *cxx->family.microsoft_extensions;
        options.rtti = cxx->rtti;
        options.no_exceptions = !cxx->exceptions;
    }
    if (family) {
        options.ms_extensions = *family->microsoft_extensions;
        options.ms_bitfields = *family->microsoft_bitfields;
        options.short_wchar = *family->short_wchar;
        options.strict_flex_arrays = family->flexible_array_strictness;
        options.vector_conversions = family->vector_conversions;
        options.short_enums = family->short_enumerations;
        options.packing = family->packing;
    }
    const bool handles = has_exceptions && !ignores_exceptions;
    options.ignore_exceptions = ignores_exceptions;
    options.eh =
        handles && !target.is_windows() && (target.is_wasm() || options.cfi);
    options.ms_eh = handles && target.is_windows();
    options.no_seh =
        target.is_windows() && !job.codegen.unwind_tables && !has_exceptions;
}

static void protection_set(const CodegenOptions &codegen,
                           const CompileTarget &target, Storage &storage,
                           cc::Options &options)
{
    const CodegenSettings &settings = codegen.settings;
    const StackGuard &guard = settings.stack_guard;
    static_assert(static_cast<int>(StackProtector::All) == 3);
    options.sprot = static_cast<int>(codegen.stack_protector);
    options.sp_gs = target.is_x64() && guard.register_name == "gs";
    options.sp_sym = c_text(guard.symbol, storage);
    options.sp_sysreg = guard.place == StackGuardPlace::SystemRegister;
    options.sp_off = guard.offset.value_or(0);
    if (!target.is_x64())
        options.sp_reg = c_text(guard.register_name, storage);
    options.pfe_m = static_cast<int>(settings.patchable_entry.before);
    options.autozero = settings.variables_zeroed;
    if (!target.is_x64())
        return;
    const BranchProtection &branches = settings.branches;
    options.pfe_n = static_cast<int>(settings.patchable_entry.count);
    options.xcf =
        (branches.targets_marked ? 1 : 0) | (branches.return_thunks ? 2 : 0) |
        (branches.call_thunks ? 4 : 0) | (branches.thunk_calls_padded ? 8 : 0);
}

/* a path as the debug information has it */
static std::string_view debug_path(const DebugOptions &debug,
                                   std::string_view path, Storage &storage)
{
    const auto [start, rest] = common::path_shown(debug.prefixes, path);
    return storage.text_join({start, rest});
}

cc::Options generator_options(const CompileJob &job,
                              const CompileTarget &target,
                              const PreprocessorSetup &setup,
                              const LayerOutputs &outputs, int emit,
                              Storage &storage)
{
    const CodegenOptions &codegen = job.codegen;
    const CodegenSettings &settings = codegen.settings;
    const FloatOptions &floating = settings.floating;
    const bool has_debug = settings.debug.level != DebugInfo::None;
    cc::Options options = {};

    options.target = target.preprocessor_target;
    options.microsoft_abi = target.is_microsoft();
    options.unsigned_char = setup.options.unsigned_char;
    options.emscripten = target.target.system == System::Emscripten;
    options.wasm_features = target.wasm_features;
    options.lse = target.a64_features & a64::FeatureAtomics;
    options.x86_features = target.features;
    options.x86_disabled = target.disabled;
    options.x86_raw = target.raw;
    options.x86_override_on = target.on;
    options.x86_override_off = target.off;
    options.x86_tuning = target.tuning;
    options.x86_features_set = target.is_x64();
    options.general_regs_only =
        target.is_x64()
            ? !target.has(X86_FEATURE_SSE2)
            : target.is_a64() && !(target.a64_features & a64::FeatureFp);

    options.emit = emit;
    options.opt = level_number(settings.level);
    options.minimum_size = settings.level == OptimizationLevel::MinimumSize;
    options.for_size = settings.level == OptimizationLevel::Size ||
                       settings.level == OptimizationLevel::MinimumSize;
    options.optimize = optimizations_of(codegen.optimizations, target);
    options.sibling_calls =
        codegen.optimizations.has(Optimization::SiblingCalls) ? 1 : -1;
    options.omit_frame_pointer = target.is_x64() && !codegen.frame_pointer;
    options.wrapv = codegen.signed_overflow == SignedOverflow::Wraps;
    options.pointers_wrap = options.wrapv || codegen.settings.pointers_wrap;
    options.finite_loops = codegen.finite_loops;
    options.fast_math = is_fast_math(codegen);
    options.fp_environment =
        floating.rounding_mode_varies ||
        codegen.float_exceptions != FloatExceptions::Ignored;
    options.no_math_errno = !codegen.math_errno;
    options.no_fp_contract = floating.contraction == FloatContraction::Off;
    options.no_jump_tables = !settings.jump_tables;
    options.no_builtin = settings.freestanding || !settings.builtins;
    for (const std::string_view name : settings.builtins_disabled)
        cc::builtin_disable(&options.disabled_builtins[0],
                            storage.text_copy(name).data());
    options.strict_align = settings.strict_alignment;
    options.no_red_zone = !settings.red_zone;
    options.trap_array_bounds =
        settings.array_bounds_checked && settings.failed_check_traps;
    options.frame_size_limited = settings.frame_size_limit.has_value();
    options.frame_size_limit = settings.frame_size_limit.value_or(0);
    options.instrument = settings.functions_instrumented;
    options.function_alignment = settings.function_alignment;
    options.sections =
        (settings.function_sections ? 1 : 0) | (settings.data_sections ? 2 : 0);
    options.pic = position_of(job, target);
    options.tlsmodel = thread_local_model_of(settings.thread_local_model);
    options.default_visibility = visibility_of(settings.visibility, target);
    options.inlines_hidden = settings.inline_members_hidden;
    options.interposition_respected =
        settings.interposition == Interposition::Respected;
    options.interposition_none = settings.interposition == Interposition::None;
    options.external_data_direct =
        settings.external_data == ExternalData::Direct ||
        (settings.external_data == ExternalData::Usual && !options.pic);
    options.merge_constants = settings.constants_merged;
    options.cfi = codegen.unwind_tables && !target.is_windows();

    options.debug = has_debug;
    options.dbg_version = settings.debug.dwarf_version;
    options.dbg_prefixes = settings.debug.prefixes.begin();
    options.dbg_prefix_count = settings.debug.prefixes.size();
    options.dbg_name =
        debug_path(settings.debug, setup.options.main, storage).data();
    if (has_debug)
        options.dbg_dir = debug_path(settings.debug,
                                     settings.debug.directory.empty()
                                         ? std::string_view(setup.options.cwd)
                                         : settings.debug.directory,
                                     storage)
                              .data();
    language_set(job, target, options);
    protection_set(codegen, target, storage, options);

    options.outfd = outputs.assembly;
    options.lint = job.inspection.style_checked;
    options.dump_layouts = job.inspection.layouts_listed;
    options.fail_walk = c_text(job.inspection.failing_function, storage);
    options.vir_aid = vir_aids(job.inspection.vir, outputs.listing, storage);
    return options;
}

} // namespace vroom
