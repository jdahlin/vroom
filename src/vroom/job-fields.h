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
    const auto &[architecture, system, abi, cpu, tuning, features] = target;
    visitor(Effect::Everything, architecture);
    visitor(Effect::Everything, system);
    visitor(Effect::Everything, abi);
    visitor(Effect::Everything, cpu); /* predefines macros */
    visitor(Effect::AfterHeaders, tuning);
    visitor(Effect::Everything, features);
}

template <class V> void fields_visit(V &visitor, const COptions &options)
{
    const auto &[standard, gnu, microsoft, exceptions] = options;
    visitor(Effect::Everything, standard);
    visitor(Effect::Everything, gnu);
    visitor(Effect::Everything, microsoft);
    visitor(Effect::Everything, exceptions);
}

template <class V> void fields_visit(V &visitor, const CxxOptions &options)
{
    const auto &[standard, gnu, microsoft, exceptions, rtti, char8_type,
                 template_depth, constexpr_depth, constexpr_steps] = options;
    visitor(Effect::Everything, standard);
    visitor(Effect::Everything, gnu);
    visitor(Effect::Everything, microsoft);
    visitor(Effect::Everything, exceptions);
    visitor(Effect::Everything, rtti);
    visitor(Effect::Everything, char8_type);
    visitor(Effect::Everything, template_depth);
    visitor(Effect::Everything, constexpr_depth);
    visitor(Effect::Everything, constexpr_steps);
}

template <class V> void fields_visit(V &visitor, const RustOptions &options)
{
    const auto &[edition] = options;
    visitor(Effect::Everything, edition);
}

template <class V>
void fields_visit(V &visitor, const AssemblerOptions &options)
{
    const auto &[preprocessed] = options;
    visitor(Effect::Everything, preprocessed);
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
    const auto &[actions, directories, predefined, comments, markers] = options;
    visitor(Effect::Everything, actions);
    visitor(Effect::Everything, directories);
    visitor(Effect::Everything, predefined);
    visitor(Effect::AfterHeaders, comments);
    visitor(Effect::AfterHeaders, markers);
}

template <class V> void fields_visit(V &visitor, const CodegenOptions &options)
{
    const auto &[level, relocation, signed_overflow, visibility, debug,
                 frame_pointer, unwind_tables, freestanding, function_sections,
                 data_sections] = options;
    /* __OPTIMIZE__, __PIC__ and __STDC_HOSTED__ follow from three of these:
       headers can tell */
    visitor(Effect::Everything, level);
    visitor(Effect::Everything, relocation);
    visitor(Effect::Everything, freestanding);
    /* constant evaluation asks */
    visitor(Effect::Everything, signed_overflow);
    visitor(Effect::Everything, visibility);
    visitor(Effect::AfterHeaders, debug);
    visitor(Effect::AfterHeaders, frame_pointer);
    visitor(Effect::AfterHeaders, unwind_tables);
    visitor(Effect::AfterHeaders, function_sections);
    visitor(Effect::AfterHeaders, data_sections);
}

template <class V> void fields_visit(V &visitor, const WarningChoice &choice)
{
    const auto &[group, state] = choice;
    visitor(Effect::Everything, group);
    visitor(Effect::Everything, state);
}

/* (a cached result has its diagnostics, so what chooses them counts) */
template <class V>
void fields_visit(V &visitor, const DiagnosticOptions &options)
{
    const auto &[warnings, warnings_off, error_limit] = options;
    visitor(Effect::Everything, warnings);
    visitor(Effect::Everything, warnings_off);
    visitor(Effect::Everything, error_limit);
}

/* (a depfile is written from the result's dependencies, cached or not) */
template <class V> void fields_visit(V &visitor, const OutputOptions &options)
{
    const auto &[main, depfile, targets, system_headers, phony] = options;
    visitor(Effect::Nothing, main);
    visitor(Effect::Nothing, depfile);
    visitor(Effect::Nothing, targets);
    visitor(Effect::Nothing, system_headers);
    visitor(Effect::Nothing, phony);
}

template <class V> void fields_visit(V &visitor, const SourceInput &source)
{
    const auto &[path, language, outputs] = source;
    visitor(Effect::AfterHeaders, path);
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

template <class V> void fields_visit(V &visitor, const CompileJob &job)
{
    const auto &[place, time, action, source, target, preprocessor,
                 system_directories, codegen, diagnostics] = job;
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
}

} // namespace vroom
#endif
