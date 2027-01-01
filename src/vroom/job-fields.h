/*
 * job-fields.h: every field of a compile job, each with what follows from it.
 *
 * Purpose: the one list that writing a job and making its keys go by.
 * Boundary: names fields and their class; what is done with one is the
 * visitor's: visitor(Effect, field).
 * How it stays whole: each struct is taken apart with `auto &[a, b, ...]`,
 * which is an error when the struct has another number of members.  Give a new
 * field its class here; in doubt Effect::Everything, which is never wrong, only
 * slower.
 */
#ifndef VCC_VROOM_JOB_FIELDS_H
#define VCC_VROOM_JOB_FIELDS_H

#include <stdint.h>

#include "vroom/plan.h"

namespace vroom
{

/* What a field can change */
enum class Effect : uint8_t {
    Everything,   /* also what headers mean */
    AfterHeaders, /* the output, not what headers mean */
    Nothing       /* neither output nor diagnostics: where things go */
};

template <class V> void fields_visit(V &visitor, const Target &target)
{
    const auto &[architecture, system, abi, triple, c_library, cpu, tuning,
                 vector_bits, features, system_version] = target;
    visitor(Effect::Everything, architecture);
    visitor(Effect::Everything, system);
    visitor(Effect::Everything, abi);
    visitor(Effect::Everything, triple);
    visitor(Effect::Everything, c_library);
    visitor(Effect::Everything, cpu); /* predefines macros */
    visitor(Effect::AfterHeaders, tuning);
    visitor(Effect::AfterHeaders, vector_bits);
    visitor(Effect::Everything, features);
    visitor(Effect::Everything, system_version); /* availability */
}

template <class V> void fields_visit(V &visitor, const CFamilyOptions &options)
{
    const auto &[signed_char, short_wchar, trigraphs, extensions, compatibility,
                 bitfields, declspec, blocks, dollar, short_enumerations,
                 packing, flexible_arrays, vector_conversions] = options;
    visitor(Effect::Everything, signed_char);
    visitor(Effect::Everything, short_wchar);
    visitor(Effect::Everything, trigraphs);
    visitor(Effect::Everything, extensions);
    visitor(Effect::Everything, compatibility);
    visitor(Effect::Everything, bitfields);
    visitor(Effect::Everything, declspec);
    visitor(Effect::Everything, blocks);
    visitor(Effect::Everything, dollar);
    visitor(Effect::Everything, short_enumerations);
    visitor(Effect::Everything, packing);
    visitor(Effect::Everything, flexible_arrays);
    visitor(Effect::Everything, vector_conversions);
}

template <class V> void fields_visit(V &visitor, const COptions &options)
{
    const auto &[family, standard, gnu, exceptions, gnu_inline,
                 tagged_records] = options;
    visitor(Effect::Everything, family);
    visitor(Effect::Everything, standard);
    visitor(Effect::Everything, gnu);
    visitor(Effect::Everything, exceptions);
    visitor(Effect::Everything, gnu_inline);
    visitor(Effect::Everything, tagged_records);
}

template <class V> void fields_visit(V &visitor, const ModuleSource &source)
{
    const auto &[name, path] = source;
    visitor(Effect::Everything, name);
    visitor(Effect::Everything, path);
}

template <class V> void fields_visit(V &visitor, const CxxOptions &options)
{
    const auto &[family, standard, gnu, exceptions, handlers_ignored,
                 asynchronous_exceptions, rtti, char8_type, aligned_new,
                 sized_deallocation, objective, operator_names, matrix_types,
                 modules, uninstantiated, padding, new_checked, access_checked,
                 copies_elided, thread_safe, by_library, template_depth,
                 constexpr_depth, constexpr_steps] = options;
    visitor(Effect::Everything, family);
    visitor(Effect::Everything, standard);
    visitor(Effect::Everything, gnu);
    visitor(Effect::Everything, exceptions);
    visitor(Effect::Everything, handlers_ignored);
    visitor(Effect::Everything, asynchronous_exceptions);
    visitor(Effect::Everything, rtti);
    visitor(Effect::Everything, char8_type);
    visitor(Effect::Everything, aligned_new);
    visitor(Effect::Everything, sized_deallocation);
    visitor(Effect::Everything, objective);
    visitor(Effect::Everything, operator_names);
    visitor(Effect::Everything, matrix_types);
    visitor(Effect::Everything, modules);
    visitor(Effect::Everything, uninstantiated);
    visitor(Effect::Everything, padding);
    visitor(Effect::Everything, new_checked);
    visitor(Effect::Everything, access_checked);
    visitor(Effect::AfterHeaders, copies_elided);
    visitor(Effect::Everything, thread_safe); /* a macro tells */
    visitor(Effect::AfterHeaders, by_library);
    visitor(Effect::Everything, template_depth);
    visitor(Effect::Everything, constexpr_depth);
    visitor(Effect::Everything, constexpr_steps);
}

template <class V> void fields_visit(V &visitor, const RustExternal &external)
{
    const auto &[kind, crate, value] = external;
    visitor(Effect::Everything, kind);
    visitor(Effect::Everything, crate);
    visitor(Effect::Everything, value);
}

template <class V> void fields_visit(V &visitor, const RustLint &choice)
{
    const auto &[level, lint] = choice;
    visitor(Effect::Everything, level);
    visitor(Effect::Everything, lint);
}

template <class V> void fields_visit(V &visitor, const RustRemap &remap)
{
    const auto &[kind, value] = remap;
    visitor(Effect::Everything, kind);
    visitor(Effect::Everything, value);
}

template <class V> void fields_visit(V &visitor, const RustOptions &options)
{
    const auto &[edition, crate, tests, panic_aborts, contract_checks,
                 overflow_checks, debug_assertions, unsafe_checks, debug_format,
                 broken_pipe, conditions, attributes, externals, lints, remaps,
                 sysroot, library_image, crates_image, library_object,
                 crate_objects, part] = options;
    visitor(Effect::Everything, edition);
    visitor(Effect::Everything, crate);
    visitor(Effect::Everything, tests);
    visitor(Effect::Everything, panic_aborts);
    visitor(Effect::Everything, contract_checks);
    visitor(Effect::Everything, overflow_checks);
    visitor(Effect::Everything, debug_assertions);
    visitor(Effect::Everything, unsafe_checks);
    visitor(Effect::Everything, debug_format);
    visitor(Effect::Everything, broken_pipe);
    visitor(Effect::Everything, conditions);
    visitor(Effect::Everything, attributes);
    visitor(Effect::Everything, externals);
    visitor(Effect::Everything, lints);
    visitor(Effect::Everything, remaps);
    visitor(Effect::Everything, sysroot);
    /* (what is in it follows from the others) */
    visitor(Effect::Nothing, library_image);
    visitor(Effect::Nothing, crates_image);
    visitor(Effect::Everything, library_object);
    visitor(Effect::Everything, crate_objects);
    visitor(Effect::Everything, part);
}

template <class V>
void fields_visit(V &visitor, const AssemblerOptions &options)
{
    const auto &[executable_stack, dollar_in_identifiers, warnings_refused,
                 branch_targets_marked] = options;
    visitor(Effect::AfterHeaders, executable_stack);
    visitor(Effect::Everything, dollar_in_identifiers);
    visitor(Effect::AfterHeaders, warnings_refused);
    visitor(Effect::AfterHeaders, branch_targets_marked);
}

template <class V>
void fields_visit(V &visitor, const common::PathPrefix &prefix)
{
    const auto &[from, to] = prefix;
    visitor(Effect::Everything, from);
    visitor(Effect::Everything, to);
}

template <class V>
void fields_visit(V &visitor, const PrecompiledHeader &header)
{
    const auto &[path, replaced, validated, contents_compared] = header;
    visitor(Effect::Everything, path);
    visitor(Effect::Everything, replaced);
    visitor(Effect::Everything, validated);
    visitor(Effect::Everything, contents_compared);
}

template <class V> void fields_visit(V &visitor, const MacroAction &action)
{
    const auto &[kind, text] = action;
    visitor(Effect::Everything, kind);
    visitor(Effect::Everything, text);
}

template <class V>
void fields_visit(V &visitor, const IncludeDirectory &directory)
{
    const auto &[kind, path] = directory;
    visitor(Effect::Everything, kind);
    visitor(Effect::Everything, path);
}

template <class V>
void fields_visit(V &visitor, const PreprocessorOptions &options)
{
    const auto &[actions, directories, embed_directories, shown_prefixes,
                 precompiled, macro_listing, missing_taken, forgotten_included,
                 includes_listed, skipped_listed, predefined, threads, comments,
                 markers] = options;
    visitor(Effect::Everything, actions);
    visitor(Effect::Everything, directories);
    visitor(Effect::Everything, embed_directories);
    visitor(Effect::Everything, shown_prefixes);
    visitor(Effect::Everything, precompiled);
    visitor(Effect::AfterHeaders, macro_listing);
    visitor(Effect::Everything, missing_taken);
    visitor(Effect::Everything, forgotten_included);
    visitor(Effect::AfterHeaders, includes_listed);
    visitor(Effect::AfterHeaders, skipped_listed);
    visitor(Effect::Everything, predefined);
    visitor(Effect::Everything, threads);
    visitor(Effect::AfterHeaders, comments);
    visitor(Effect::AfterHeaders, markers);
}

template <class V> void fields_visit(V &visitor, const OptimizationSet &set)
{
    const auto &[bits] = set;
    visitor(Effect::AfterHeaders, bits);
}

template <class V> void fields_visit(V &visitor, const FloatOptions &options)
{
    const auto &[contraction, nans, infinities, signed_zeros, reassociates,
                 reciprocals, approximate_functions, rounding_mode_varies] =
        options;
    /* (constant evaluation and macros ask) */
    visitor(Effect::Everything, contraction);
    visitor(Effect::Everything, nans);
    visitor(Effect::Everything, infinities);
    visitor(Effect::Everything, signed_zeros);
    visitor(Effect::Everything, reassociates);
    visitor(Effect::Everything, reciprocals);
    visitor(Effect::Everything, approximate_functions);
    visitor(Effect::Everything, rounding_mode_varies);
}

template <class V> void fields_visit(V &visitor, const DebugOptions &options)
{
    const auto &[level, dwarf_version, directory, producer, prefixes] = options;
    visitor(Effect::AfterHeaders, level);
    visitor(Effect::AfterHeaders, dwarf_version);
    visitor(Effect::AfterHeaders, directory);
    visitor(Effect::AfterHeaders, producer);
    visitor(Effect::AfterHeaders, prefixes);
}

template <class V> void fields_visit(V &visitor, const StackGuard &guard)
{
    const auto &[place, register_name, symbol, offset] = guard;
    visitor(Effect::AfterHeaders, place);
    visitor(Effect::AfterHeaders, register_name);
    visitor(Effect::AfterHeaders, symbol);
    visitor(Effect::AfterHeaders, offset);
}

template <class V>
void fields_visit(V &visitor, const BranchProtection &options)
{
    const auto &[targets_marked, shadow_stack, return_thunks, call_thunks,
                 thunk_calls_padded] = options;
    /* __CET__ tells of the first two */
    visitor(Effect::Everything, targets_marked);
    visitor(Effect::Everything, shadow_stack);
    visitor(Effect::AfterHeaders, return_thunks);
    visitor(Effect::AfterHeaders, call_thunks);
    visitor(Effect::AfterHeaders, thunk_calls_padded);
}

template <class V> void fields_visit(V &visitor, const PatchableEntry &entry)
{
    const auto &[count, before] = entry;
    visitor(Effect::AfterHeaders, count);
    visitor(Effect::AfterHeaders, before);
}

template <class V>
void fields_visit(V &visitor, const CodegenSettings &settings)
{
    const auto &[level, visibility, small_offset_table, inline_members_hidden,
                 interposition, external_data, code_model, thread_local_model,
                 floating, debug, stack_guard, branches, patchable_entry,
                 frame_size_limit, freestanding, builtins, builtins_disabled,
                 function_alignment, function_sections, data_sections,
                 at_link_time, jump_tables, constants_merged, pointers_wrap,
                 functions_instrumented, variables_zeroed, strict_alignment,
                 general_registers_only, red_zone, array_bounds_checked,
                 failed_check_traps, wasm_exceptions] = settings;
    /* Everything: what a predefined macro or a builtin tells a header of, as
       __OPTIMIZE__ and __STDC_HOSTED__ do */
    visitor(Effect::Everything, level);
    visitor(Effect::Everything, visibility);
    visitor(Effect::Everything, small_offset_table);
    visitor(Effect::Everything, inline_members_hidden);
    visitor(Effect::AfterHeaders, interposition);
    visitor(Effect::AfterHeaders, external_data);
    visitor(Effect::Everything, code_model);
    visitor(Effect::AfterHeaders, thread_local_model);
    visitor(Effect::Everything, floating);
    visitor(Effect::Everything, debug);
    visitor(Effect::Everything, stack_guard);
    visitor(Effect::Everything, branches);
    visitor(Effect::Everything, patchable_entry);
    visitor(Effect::AfterHeaders, frame_size_limit);
    visitor(Effect::Everything, freestanding);
    visitor(Effect::Everything, builtins);
    visitor(Effect::Everything, builtins_disabled);
    visitor(Effect::AfterHeaders, function_alignment);
    visitor(Effect::AfterHeaders, function_sections);
    visitor(Effect::AfterHeaders, data_sections);
    visitor(Effect::AfterHeaders, at_link_time);
    visitor(Effect::AfterHeaders, jump_tables);
    visitor(Effect::AfterHeaders, constants_merged);
    visitor(Effect::AfterHeaders, pointers_wrap);
    visitor(Effect::AfterHeaders, functions_instrumented);
    visitor(Effect::AfterHeaders, variables_zeroed);
    visitor(Effect::Everything, strict_alignment);
    visitor(Effect::Everything, general_registers_only);
    visitor(Effect::AfterHeaders, red_zone);
    visitor(Effect::AfterHeaders, array_bounds_checked);
    visitor(Effect::AfterHeaders, failed_check_traps);
    visitor(Effect::Everything, wasm_exceptions);
}

template <class V> void fields_visit(V &visitor, const CodegenOptions &options)
{
    const auto &[settings, optimizations, relocation, signed_overflow,
                 float_exceptions, stack_protector, math_errno, finite_loops,
                 frame_pointer, unwind_tables] = options;
    /* (__PIC__, __SSP__, __NO_MATH_ERRNO__, and constant evaluation, which asks
       of overflow) */
    visitor(Effect::Everything, settings);
    visitor(Effect::Everything, optimizations);
    visitor(Effect::Everything, relocation);
    visitor(Effect::Everything, signed_overflow);
    visitor(Effect::Everything, float_exceptions);
    visitor(Effect::Everything, stack_protector);
    visitor(Effect::Everything, math_errno);
    visitor(Effect::AfterHeaders, finite_loops);
    visitor(Effect::AfterHeaders, frame_pointer);
    visitor(Effect::AfterHeaders, unwind_tables);
}

template <class V> void fields_visit(V &visitor, const WarningChoice &choice)
{
    const auto &[group, state] = choice;
    visitor(Effect::Everything, group);
    visitor(Effect::Everything, state);
}

/* (a cached result has its diagnostics, so what chooses them counts) */
template <class V>
void fields_visit(V &visitor, const ExpectedDiagnostics &expected)
{
    const auto &[prefixes, errors, warnings, remarks, notes] = expected;
    visitor(Effect::Everything, prefixes);
    visitor(Effect::Everything, errors);
    visitor(Effect::Everything, warnings);
    visitor(Effect::Everything, remarks);
    visitor(Effect::Everything, notes);
}

template <class V>
void fields_visit(V &visitor, const DiagnosticOptions &options)
{
    const auto &[warnings, warnings_off, pedantic_errors, error_limit,
                 spelling_corrected, spelling_limit, macro_notes,
                 unicode_drawings, expected] = options;
    visitor(Effect::Everything, warnings);
    visitor(Effect::Everything, warnings_off);
    visitor(Effect::Everything, pedantic_errors);
    visitor(Effect::Everything, error_limit);
    visitor(Effect::Everything, spelling_corrected);
    visitor(Effect::Everything, spelling_limit);
    visitor(Effect::Everything, macro_notes);
    visitor(Effect::Everything, unicode_drawings);
    visitor(Effect::Everything, expected);
}

/* (all Everything: no build has them, so nothing is lost) */
template <class V> void fields_visit(V &visitor, const TokenInspection &options)
{
    const auto &[compared, hashed, counted] = options;
    visitor(Effect::Everything, compared);
    visitor(Effect::Everything, hashed);
    visitor(Effect::Everything, counted);
}

template <class V> void fields_visit(V &visitor, const CxxInspection &options)
{
    const auto &[outputs, only_lexical, fallbacks, statistics, notes,
                 released_syntax_checked, speculation_limit] = options;
    visitor(Effect::Everything, outputs);
    visitor(Effect::Everything, only_lexical);
    visitor(Effect::Everything, fallbacks);
    visitor(Effect::Everything, statistics);
    visitor(Effect::Everything, notes);
    visitor(Effect::Everything, released_syntax_checked);
    visitor(Effect::Everything, speculation_limit);
}

template <class V> void fields_visit(V &visitor, const VirInspection &options)
{
    const auto &[verified, reread, allocation_checked, allocation_refused,
                 landing_pads_refused, dumped, dumped_after, stops,
                 functions_reported, loops_reported, statistics, passes,
                 pass_limit, limited_function, limited_listed, compares,
                 c_functions, probes, edits_mapped, mapped_function] = options;
    visitor(Effect::Everything, verified);
    visitor(Effect::Everything, reread);
    visitor(Effect::Everything, allocation_checked);
    visitor(Effect::Everything, allocation_refused);
    visitor(Effect::Everything, landing_pads_refused);
    visitor(Effect::Everything, dumped);
    visitor(Effect::Everything, dumped_after);
    visitor(Effect::Everything, stops);
    visitor(Effect::Everything, functions_reported);
    visitor(Effect::Everything, loops_reported);
    visitor(Effect::Everything, statistics);
    visitor(Effect::Everything, passes);
    visitor(Effect::Everything, pass_limit);
    visitor(Effect::Everything, limited_function);
    visitor(Effect::Everything, limited_listed);
    visitor(Effect::Everything, compares);
    visitor(Effect::Everything, c_functions);
    visitor(Effect::Everything, probes);
    visitor(Effect::Everything, edits_mapped);
    visitor(Effect::Everything, mapped_function);
}

template <class V>
void fields_visit(V &visitor, const InspectionOptions &options)
{
    const auto &[tokens, cxx, vir, style_checked, layouts_listed,
                 failing_function] = options;
    visitor(Effect::Everything, tokens);
    visitor(Effect::Everything, cxx);
    visitor(Effect::Everything, vir);
    visitor(Effect::Everything, style_checked);
    visitor(Effect::Everything, layouts_listed);
    visitor(Effect::Everything, failing_function);
}

/* (a depfile is written from the result's dependencies, cached or not) */
template <class V> void fields_visit(V &visitor, const OutputOptions &options)
{
    const auto &[main, module_file, depfile, targets, system_headers, phony] =
        options;
    visitor(Effect::Nothing, main);
    visitor(Effect::Nothing, module_file);
    visitor(Effect::Nothing, depfile);
    visitor(Effect::Nothing, targets);
    visitor(Effect::Nothing, system_headers);
    visitor(Effect::Nothing, phony);
}

template <class V> void fields_visit(V &visitor, const SourceInput &source)
{
    const auto &[path, is_header, is_preprocessed, is_module_unit,
                 is_module_file, language, outputs] = source;
    visitor(Effect::AfterHeaders, path);
    visitor(Effect::Everything, is_header);
    visitor(Effect::Everything, is_preprocessed);
    visitor(Effect::Everything, is_module_unit);
    visitor(Effect::Everything, is_module_file);
    visitor(Effect::Everything, language);
    visitor(Effect::Nothing, outputs);
}

template <class V> void fields_visit(V &visitor, const GivenFile &file)
{
    const auto &[path, content] = file;
    visitor(Effect::Nothing, path);
    visitor(Effect::Nothing, content);
}

template <class V> void fields_visit(V &visitor, const JobPlace &place)
{
    const auto &[directory, given_files] = place;
    visitor(Effect::Everything, directory);
    /* what was read of them is in the dependencies, by digest */
    visitor(Effect::Nothing, given_files);
}

/* (no field of a job: what it finds is) */
template <class V> void fields_visit(V &visitor, const WindowsPlaces &places)
{
    const auto &[visual_studios, program_files, kits, include_directories,
                 library_directories] = places;
    visitor(Effect::Everything, visual_studios);
    visitor(Effect::Everything, program_files);
    visitor(Effect::Everything, kits);
    visitor(Effect::Everything, include_directories);
    visitor(Effect::Everything, library_directories);
}

template <class V>
void fields_visit(V &visitor, const ToolchainRequest &request)
{
    const auto &[target, sysroot, resource_directory, cxx_directory,
                 cxx_runtime, gcc_directory, gcc_root, prefixes, sdk_directory,
                 windows] = request;
    /* (the same files serve every processor of an architecture) */
    visitor(Effect::Everything, target.architecture);
    visitor(Effect::Everything, target.system);
    visitor(Effect::Everything, target.abi);
    visitor(Effect::Everything, target.c_library);
    visitor(Effect::Everything, sysroot);
    visitor(Effect::Everything, resource_directory);
    visitor(Effect::Everything, cxx_directory);
    visitor(Effect::Everything, cxx_runtime);
    visitor(Effect::Everything, gcc_directory);
    visitor(Effect::Everything, gcc_root);
    visitor(Effect::Everything, prefixes);
    visitor(Effect::Everything, sdk_directory);
    visitor(Effect::Everything, windows);
}

template <class V> void fields_visit(V &visitor, const CompileJob &job)
{
    const auto &[place, time, action, source, target, preprocessor,
                 system_directories, codegen, diagnostics, inspection] = job;
    visitor(Effect::Everything, place);
    /* (a result that shows it is not cached: CompileResult::time_used) */
    visitor(Effect::Nothing, time);
    visitor(Effect::AfterHeaders, action);
    visitor(Effect::Everything, source);
    visitor(Effect::Everything, target);
    visitor(Effect::Everything, preprocessor);
    visitor(Effect::Everything, system_directories);
    visitor(Effect::Everything, codegen);
    visitor(Effect::Everything, diagnostics);
    visitor(Effect::Everything, inspection);
}

} // namespace vroom
#endif
