/*
 * clang-features.h: the -f options of the clang and gcc command line.
 *
 * Their own table, since they are their own language: a feature has a name, and
 * -fNAME, -fno-NAME and -fNAME=VALUE say what of it.  A row has the name alone;
 * the table adds the rest.  How to add a row is said in clang-options.h.
 * Boundary: a word that begins with -f is looked for here and nowhere else.
 * Included by clang.cpp alone.
 */
#ifndef VCC_COMMAND_CLANG_FEATURES_H
#define VCC_COMMAND_CLANG_FEATURES_H

#include <bit>

#include "clang-reading.h"

namespace command::clang
{

using vroom::Action;
using vroom::CFamilyOptions;
using vroom::CodegenRequest;
using vroom::CodegenSettings;
using vroom::COptions;
using vroom::CxxOptions;
using vroom::FloatOptions;
using vroom::Optimization;
using vroom::PrecompiledHeader;

/* ---- the language ---- */

static void exceptions(Reading &reading, const Argument &argument)
{
    reading.c.exceptions = argument.on;
    reading.cxx.exceptions = argument.on;
}

static void flexible_arrays(Reading &reading, const Argument &argument)
{
    uint8_t strictness = 3;
    if (!argument.value.empty() &&
        (!number_parse(argument.value, strictness) || strictness > 3)) {
        reading.value_refuse(argument);
        return;
    }
    reading.family.flexible_array_strictness = strictness;
}

/* alone: between vectors of integers; -fno-: none */
static void vector_conversions(Reading &reading, const Argument &argument)
{
    frontend::VectorConversions &chosen = reading.family.vector_conversions;
    if (!argument.on || argument.value == "none")
        chosen = frontend::VectorConversions::None;
    else if (argument.value.empty() || argument.value == "integer")
        chosen = frontend::VectorConversions::Integer;
    else if (argument.value == "all")
        chosen = frontend::VectorConversions::All;
    else
        reading.value_refuse(argument);
}

/* the value #pragma pack would have, or 1 */
static void packing(Reading &reading, const Argument &argument)
{
    uint8_t bytes = argument.on ? 1 : 0;
    if (!argument.value.empty() && (!number_parse(argument.value, bytes) ||
                                    bytes > 16 || (bytes & (bytes - 1)))) {
        reading.value_refuse(argument);
        return;
    }
    reading.family.packing = bytes;
}

static void address_field_padding(Reading &reading, const Argument &argument)
{
    uint32_t level = 0;
    if (!number_parse(argument.value, level))
        reading.value_refuse(argument);
    reading.cxx.address_field_padding = level != 0;
}

/* sources are UTF-8, which clang has as the only one too */
static void source_encoding(Reading &reading, const Argument &argument)
{
    constexpr std::string_view name = "utf-8";
    bool is_known = argument.value.size() == name.size();
    for (size_t i = 0; is_known && i < name.size(); i++) {
        const char c = argument.value[i];
        is_known = (c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c) == name[i];
    }
    if (!is_known)
        reading.value_refuse(argument);
}

/* No type of these targets is computed in a wider one but _Float16, as the
   standard has it; "fast" lets that be.  "16" would change it */
static void excess_precision(Reading &reading, const Argument &argument)
{
    if (argument.value != "standard" && argument.value != "fast")
        reading.value_refuse(argument);
}

/* OLD=NEW: in __FILE__, in the debug information or in both */
template <bool Shown, bool Debug>
static void path_prefix(Reading &reading, const Argument &argument)
{
    const size_t equals = argument.value.find('=');
    if (equals == argument.value.npos) {
        reading.value_refuse(argument);
        return;
    }
    const common::PathPrefix prefix = {
        .from = text_first(argument.value, equals),
        .to = text_after(argument.value, equals + 1)};
    if (Shown)
        reading.shown_prefixes.push_back(prefix);
    if (Debug)
        reading.debug_prefixes.push_back(prefix);
}

/* ---- modules ---- */

static void module_file(Reading &reading, const Argument &argument)
{
    const size_t equals = argument.value.find('=');
    /* (without a name it is a header unit's, of which there are none) */
    if (equals == std::string_view::npos || !equals)
        return;
    reading.modules.push_back({.name = text_first(argument.value, equals),
                               .path = text_after(argument.value, equals + 1)});
}

static void module_directory(Reading &reading, const Argument &argument)
{
    reading.modules.push_back({.name = {}, .path = argument.value});
}

/* ---- code generation ---- */

static constexpr std::array visibilities = {
    ValueName{"default", vroom::Visibility::Default},
    ValueName{"hidden", vroom::Visibility::Hidden},
    ValueName{"internal", vroom::Visibility::Hidden},
    ValueName{"protected", vroom::Visibility::Protected}};

/* `Small`: -fpic and -fpie, of which __PIC__ is 1 */
template <vroom::Relocation On, bool Small>
static void relocation(Reading &reading, const Argument &argument)
{
    reading.codegen().relocation = argument.on ? On : vroom::Relocation::Static;
    reading.settings().small_offset_table = argument.on && Small;
}

/* an option that is the linker's too: it goes over as it stands */
static void linker_option(Reading &reading, const Argument &argument)
{
    gnu_linker::word_read(reading.linker, argument.word);
    if (argument.value_is_a_word)
        gnu_linker::word_read(reading.linker, argument.value);
}

static void dollar_in_identifiers(Reading &reading, const Argument &argument)
{
    reading.family.dollar_in_identifiers = argument.on;
    reading.assembler.dollar_in_identifiers = argument.on;
}

static void signed_overflow(Reading &reading, const Argument &argument)
{
    reading.codegen().signed_overflow = argument.on
                                            ? vroom::SignedOverflow::Wraps
                                            : vroom::SignedOverflow::Undefined;
}

static void strict_overflow(Reading &reading, const Argument &argument)
{
    signed_overflow(reading, {.on = !argument.on});
}

template <Optimization One>
static void optimization(Reading &reading, const Argument &argument)
{
    reading.codegen().optimizations_on.set(One, argument.on);
    reading.codegen().optimizations_off.set(One, !argument.on);
}

static constexpr std::array thread_local_models = {
    ValueName{"global-dynamic", vroom::ThreadLocalModel::GlobalDynamic},
    ValueName{"local-dynamic", vroom::ThreadLocalModel::LocalDynamic},
    ValueName{"initial-exec", vroom::ThreadLocalModel::InitialExec},
    ValueName{"local-exec", vroom::ThreadLocalModel::LocalExec}};

static void builtin_disable(Reading &reading, const Argument &argument)
{
    reading.builtins_disabled.push_back(argument.value);
}

/* COUNT[,BEFORE] */
static void patchable_entry(Reading &reading, const Argument &argument)
{
    vroom::PatchableEntry entry;
    std::string_view before = argument.value;
    const std::string_view count = text_cut(before, ',');
    if (!number_parse(count, entry.count) ||
        (count.size() < argument.value.size() &&
         !number_parse(before, entry.before))) {
        reading.value_refuse(argument);
        return;
    }
    if (entry.before > entry.count)
        reading.report(vroom::Severity::Error,
                       "err_drv_unsupported_fpatchable_function_entry_argument",
                       {"the second argument of '-fpatchable-function-entry' "
                        "must be smaller than the first argument"});
    reading.settings().patchable_entry = entry;
}

/* clang rounds up; without a number it is the target's */
static void function_alignment(Reading &reading, const Argument &argument)
{
    constexpr uint32_t most = 65536;
    uint32_t bytes = 0;
    if (!argument.value.empty() &&
        (!number_parse(argument.value, bytes) || bytes > most)) {
        reading.value_refuse(argument);
        return;
    }
    reading.settings().function_alignment = bytes ? std::bit_ceil(bytes) : 0;
}

template <vroom::StackProtector Level>
static void stack_protector(Reading &reading, const Argument &argument)
{
    reading.codegen().stack_protector =
        argument.on ? Level : vroom::StackProtector::None;
}

static void branch_checks(Reading &reading, const Argument &argument)
{
    const std::string_view what = argument.value;
    const bool all = what.empty() || what == "full";
    if (!all && what != "branch" && what != "return" && what != "none") {
        reading.value_refuse(argument);
        return;
    }
    reading.branches().targets_marked = all || what == "branch";
    reading.branches().shadow_stack = all || what == "return";
}

static void automatic_variables(Reading &reading, const Argument &argument)
{
    if (argument.value != "zero" && argument.value != "pattern" &&
        argument.value != "uninitialized") {
        reading.value_refuse(argument);
        return;
    }
    reading.settings().variables_zeroed = argument.value == "zero";
    not_implemented<Unimplemented::PatternInitialization>(
        reading, {.word = argument.word, .on = argument.value == "pattern"});
}

/* an option that is not implemented, with a value among `Names` or none */
template <Unimplemented What, const auto &Names>
static void not_implemented_one_of(Reading &reading, const Argument &argument)
{
    bool known = argument.value.empty();
    for (const std::string_view name : Names)
        known = known || name == argument.value;
    if (known)
        not_implemented<What>(reading, argument);
    else
        reading.value_refuse(argument);
}
static constexpr std::array<std::string_view, 4> lto_kinds = {
    "full", "thin", "auto", "jobserver"};
/* (they differ in how the work is cut up, which the link decides) */
static void link_time(Reading &reading, const Argument &argument)
{
    not_implemented_one_of<Unimplemented::LinkTimeOptimization, lto_kinds>(
        reading, argument);
    reading.settings().at_link_time = argument.on;
}
static constexpr std::array<std::string_view, 3> openmp_runtimes = {
    "libomp", "libgomp", "libiomp5"};

static void cleared_registers(Reading &reading, const Argument &argument)
{
    not_implemented<Unimplemented::ClearedRegisters>(
        reading, {.word = argument.word, .on = argument.value != "skip"});
}

/* ---- checks at run time ---- */

/* the names that include array-bounds, the one check that is implemented */
static bool has_array_bounds(std::string_view name)
{
    return name == "array-bounds" || name == "bounds" || name == "undefined" ||
           name == "all";
}

/* a list of checks to make; -fno-sanitize=: to leave out */
template <bool On>
static void sanitizers(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    while (!rest.empty()) {
        const std::string_view name = text_cut(rest, ',');
        bool known = has_array_bounds(name) && (name != "all" || !On);
        if (known)
            reading.settings().array_bounds_checked = On;
        for (size_t i = 0; i < sanitizer_names.size(); i++) {
            if (sanitizer_names[i] != name && name != "all")
                continue;
            reading.unimplemented.sanitizers[i] = On;
            known = known || name != "all";
        }
        if (!known)
            reading.report(
                vroom::Severity::Error, "err_drv_unsupported_option_argument",
                {"unsupported argument '", name, "' to option '",
                 text_first(argument.word, argument.word.find('=') + 1), "'"});
    }
}

/* a failed check traps: all, or those of a list */
template <bool On>
static void sanitizer_traps(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    if (rest.empty())
        rest = "all";
    while (!rest.empty())
        if (has_array_bounds(text_cut(rest, ',')))
            reading.settings().failed_check_traps = On;
}

/* ---- arithmetic ---- */

/* what -ffast-math allows and -fno-fast-math forbids, but for what each says of
   NaN and infinities */
static void unsafe_math(Reading &reading, const Argument &argument)
{
    FloatOptions &floating = reading.floating();
    floating.signed_zeros = !argument.on;
    floating.reassociates = argument.on;
    floating.reciprocals = argument.on;
    floating.approximate_functions = argument.on;
    if (argument.on) {
        floating.contraction = vroom::FloatContraction::Fast;
        reading.codegen().float_exceptions = vroom::FloatExceptions::Ignored;
    } else if (floating.contraction == vroom::FloatContraction::Fast) {
        floating.contraction = vroom::FloatContraction::Expression;
    }
}

static void finite_math(Reading &reading, const Argument &argument)
{
    reading.floating().nans = !argument.on;
    reading.floating().infinities = !argument.on;
}

static void fast_math(Reading &reading, const Argument &argument)
{
    unsafe_math(reading, argument);
    finite_math(reading, argument);
    reading.codegen().math_errno.reset();
    if (argument.on) {
        reading.codegen().math_errno = false;
        reading.floating().rounding_mode_varies = false;
    }
}

static void trapping_math(Reading &reading, const Argument &argument)
{
    reading.codegen().float_exceptions = argument.on
                                             ? vroom::FloatExceptions::Strict
                                             : vroom::FloatExceptions::Ignored;
}

static constexpr std::array float_exceptions = {
    ValueName{"ignore", vroom::FloatExceptions::Ignored},
    ValueName{"maytrap", vroom::FloatExceptions::MayTrap},
    ValueName{"strict", vroom::FloatExceptions::Strict}};

static constexpr std::array contractions = {
    ValueName{"off", vroom::FloatContraction::Off},
    ValueName{"on", vroom::FloatContraction::Expression},
    ValueName{"fast", vroom::FloatContraction::Fast},
    ValueName{"fast-honor-pragmas", vroom::FloatContraction::Fast}};

/* a name for a choice of all of them */
static void float_model(Reading &reading, const Argument &argument)
{
    const std::string_view model = argument.value;
    if (model == "fast" || model == "aggressive") {
        fast_math(reading, argument);
        if (model == "fast")
            finite_math(reading, {.on = false});
        return;
    }
    if (model != "precise" && model != "strict") {
        reading.value_refuse(argument);
        return;
    }
    fast_math(reading, {.on = false});
    reading.floating().contraction = vroom::FloatContraction::Expression;
    if (model == "strict") {
        reading.floating().contraction = vroom::FloatContraction::Off;
        reading.floating().rounding_mode_varies = true;
        reading.codegen().float_exceptions = vroom::FloatExceptions::Strict;
    }
}

/* ---- the look of diagnostics ---- */

static constexpr std::array diagnostic_formats = {
    ValueName{"text", DiagnosticFormat::Text},
    ValueName{"clang", DiagnosticFormat::Text},
    ValueName{"json", DiagnosticFormat::Json},
    ValueName{"sarif", DiagnosticFormat::Sarif}};

static constexpr std::array diagnostic_styles = {
    ValueName{"vcc", DiagnosticStyle::Vroom},
    ValueName{"clang", DiagnosticStyle::Clang},
    ValueName{"narrated", DiagnosticStyle::Narrated}};

static constexpr std::array drawing_characters = {
    ValueName{"ascii", DrawingCharacters::Ascii},
    ValueName{"none", DrawingCharacters::Ascii},
    ValueName{"unicode", DrawingCharacters::Unicode},
    ValueName{"emoji", DrawingCharacters::Unicode}};

static constexpr std::array color_choices = {
    ValueName{"always", ColorChoice::Always},
    ValueName{"never", ColorChoice::Never},
    ValueName{"auto", ColorChoice::ByTerminal}};

static void color(Reading &reading, const Argument &argument)
{
    reading.presentation().color =
        argument.on ? ColorChoice::Always : ColorChoice::Never;
    choice<&R::presentation, &Presentation::color, color_choices>(reading,
                                                                  argument);
}

static void drawings(Reading &reading, const Argument &argument)
{
    choice<&R::presentation, &Presentation::characters, drawing_characters>(
        reading, argument);
    reading.diagnostics().unicode_drawings =
        reading.presentation().characters == DrawingCharacters::Unicode;
}

/* KIND:file=PATH */
static void diagnostics_file(Reading &reading, const Argument &argument)
{
    constexpr std::string_view sarif = "sarif:file=", html = "html:file=";
    if (argument.value.starts_with(sarif))
        reading.presentation().sarif_path =
            text_after(argument.value, sarif.size());
    else if (argument.value.starts_with(html))
        reading.presentation().html_path =
            text_after(argument.value, html.size());
    else
        reading.value_refuse(argument);
}

/* ---- the table ---- */

static constexpr OptionTable features(
    "-f",
    std::to_array<Option<Reading>>({
        /* (-framework NAME: no feature, but the letter is this table's) */
        Row::separate("ramework", linker_option, "NAME", "Link a framework"),
        Row::flag("syntax-only", stop_after<Action::Check>,
                  "Check the source, write nothing"),
        Row::toggle("exceptions", exceptions, "Exceptions"),
        Row::toggle("cxx-exceptions", toggle<&R::cxx, &CxxOptions::exceptions>),
        Row::toggle("rtti", toggle<&R::cxx, &CxxOptions::rtti>,
                    "Run-time type information"),
        Row::flag("ignore-exceptions",
                  set<&R::cxx, &CxxOptions::handlers_ignored, true>,
                  "Take try and throw, make no handler"),
        Row::toggle("async-exceptions",
                    toggle<&R::cxx, &CxxOptions::asynchronous_exceptions>),
        Row::toggle("char8_t", toggle<&R::cxx, &CxxOptions::char8_type>),
        Row::toggle("aligned-new", toggle<&R::cxx, &CxxOptions::aligned_new>),
        Row::toggle("aligned-allocation",
                    toggle<&R::cxx, &CxxOptions::aligned_new>),
        Row::toggle("sized-deallocation",
                    toggle<&R::cxx, &CxxOptions::sized_deallocation>),
        Row::toggle("operator-names",
                    toggle<&R::cxx, &CxxOptions::operator_names>),
        Row::toggle("access-control",
                    toggle<&R::cxx, &CxxOptions::access_checked>,
                    "Private members are private"),
        Row::toggle("elide-constructors",
                    toggle<&R::cxx, &CxxOptions::copies_elided>,
                    "A returned variable is not copied"),
        Row::toggle("threadsafe-statics",
                    toggle<&R::cxx, &CxxOptions::statics_thread_safe>,
                    "Local static variables may meet several threads"),
        Row::toggle("use-cxa-atexit",
                    toggle<&R::cxx, &CxxOptions::exit_destructors_by_library>,
                    "Destructors run when their library is unloaded"),
        Row::equals("input-charset", source_encoding),
        /* (nothing is concluded from an enumeration's range) */
        Row::toggle("strict-enums", nullptr),
        Row::flag("enable-matrix",
                  set<&R::cxx, &CxxOptions::matrix_types, true>),
        Row::toggle(
            "check-uninstantiated-templates",
            toggle<&R::cxx, &CxxOptions::uninstantiated_templates_checked>,
            "Analyse templates that nothing uses"),
        Row::equals("sanitize-address-field-padding", address_field_padding),
        Row::toggle("signed-char",
                    toggle<&R::family, &CFamilyOptions::signed_char>,
                    "char is signed"),
        Row::toggle("unsigned-char",
                    toggle_opposite<&R::family, &CFamilyOptions::signed_char>,
                    "char is unsigned"),
        Row::toggle("short-wchar",
                    toggle<&R::family, &CFamilyOptions::short_wchar>,
                    "wchar_t has 16 bits"),
        Row::toggle("short-enums",
                    toggle<&R::family, &CFamilyOptions::short_enumerations>,
                    "An enumeration is as small as its values allow"),
        Row::equals_or_alone("pack-struct", packing, "N",
                             "Align no member to more than N bytes, or 1")
            .or_off(),
        Row::toggle("trigraphs", toggle<&R::family, &CFamilyOptions::trigraphs>,
                    "Trigraphs"),
        Row::toggle("dollars-in-identifiers", dollar_in_identifiers),
        Row::toggle("blocks", toggle<&R::family, &CFamilyOptions::blocks>),
        Row::toggle("declspec", toggle<&R::family, &CFamilyOptions::declspec>),
        Row::toggle("ms-extensions",
                    toggle<&R::family, &CFamilyOptions::microsoft_extensions>,
                    "Microsoft's extensions"),
        Row::toggle(
            "ms-compatibility",
            toggle<&R::family, &CFamilyOptions::microsoft_compatibility>),
        Row::toggle("ms-anonymous-structs",
                    toggle<&R::c, &COptions::anonymous_tagged_records>),
        Row::toggle("gnu89-inline", toggle<&R::c, &COptions::gnu_inline>,
                    "inline as in GNU C89"),
        Row::equals_or_alone(
            "strict-flex-arrays", flexible_arrays, "N",
            "Which last arrays have no known bound: 0 (any) to 3"),
        Row::equals_or_alone("lax-vector-conversions", vector_conversions,
                             "all|integer|none",
                             "Which vectors convert to others of their size")
            .or_off(),
        Row::equals("macro-prefix-map", path_prefix<true, false>, "OLD=NEW",
                    "Show paths in OLD as in NEW in __FILE__"),
        Row::equals("file-prefix-map", path_prefix<true, true>, "OLD=NEW",
                    "-fmacro-prefix-map and -fdebug-prefix-map"),
        Row::equals("debug-prefix-map", path_prefix<false, true>, "OLD=NEW",
                    "Show paths in OLD as in NEW in debug information"),
        Row::flag(
            "pch-validate-input-files-content",
            set<&R::precompiled, &PrecompiledHeader::contents_compared, true>),
        Row::flag("no-validate-pch",
                  set<&R::precompiled, &PrecompiledHeader::validated, false>),
        /* how clang shares the work of a precompiled header with an object of
           its own; the result is the same without */
        Row::toggle("pch-codegen", nullptr),
        Row::toggle("pch-debuginfo", nullptr),
        Row::toggle("pch-instantiate-templates", nullptr),
        Row::toggle("pch-timestamp", nullptr),
        /* GCC's, to let some errors pass: as clang, taken and without effect
           (Meson gives it to every C++ configure check) */
        Row::toggle("permissive", nullptr),
        Row::toggle("cxx-modules", nullptr), /* (headers are read as text) */
        Row::toggle("modules", nullptr),
        Row::toggle("check-new", toggle<&R::cxx, &CxxOptions::new_checked>,
                    "new tests also what a throwing operator new returns"),
        /* (whether a call to another library goes through a stub or the
           offset table is the linker's to choose: it drops the stub) */
        Row::toggle("plt", nullptr),
        Row::toggle("wasm-exceptions",
                    toggle<&R::settings, &CodegenSettings::wasm_exceptions>,
                    "WebAssembly's own exceptions"),
        Row::equals("module-file", module_file, "MODULE=FILE",
                    "Where the file of an imported module is"),
        Row::equals("prebuilt-module-path", module_directory, "DIR",
                    "... a directory of MODULE.pcm files"),
        Row::equals_or_alone("module-output", text<&R::module_output>, "FILE",
                             "Also write the file that a module's importers "
                             "read"),
        Row::toggle(
            "show-skipped-includes",
            toggle<&R::preprocessor,
                   &vroom::PreprocessorOptions::skipped_includes_listed>,
            "With -H, show also the headers that their guards skip"),
        Row::equals("template-depth",
                    number<&R::cxx, &CxxOptions::template_depth>),
        Row::joined("template-depth-",
                    number<&R::cxx, &CxxOptions::template_depth>),
        /* (the parser's own limit is fixed, and above clang's 256) */
        Row::equals("bracket-depth", nullptr, "N"),
        Row::equals("constexpr-depth",
                    number<&R::cxx, &CxxOptions::constexpr_depth>),
        Row::equals("constexpr-steps",
                    number<&R::cxx, &CxxOptions::constexpr_steps>),
        Row::toggle("pic",
                    relocation<vroom::Relocation::PositionIndependent, true>,
                    "Code for a shared library"),
        Row::toggle("PIC",
                    relocation<vroom::Relocation::PositionIndependent, false>),
        Row::toggle(
            "pie",
            relocation<vroom::Relocation::PositionIndependentExecutable, true>),
        Row::toggle("PIE",
                    relocation<vroom::Relocation::PositionIndependentExecutable,
                               false>),
        Row::toggle("wrapv", signed_overflow, "Signed overflow wraps"),
        Row::toggle("wrapv-pointer",
                    toggle<&R::settings, &CodegenSettings::pointers_wrap>,
                    "Address arithmetic wraps"),
        one_of<&R::settings, &CodegenSettings::visibility, visibilities>(
            "visibility", "KIND", "Which symbols a shared library shows"),
        Row::toggle(
            "omit-frame-pointer",
            toggle_opposite<&R::codegen, &CodegenRequest::frame_pointer>),
        Row::toggle("asynchronous-unwind-tables",
                    toggle<&R::codegen, &CodegenRequest::unwind_tables>),
        Row::toggle("unwind-tables",
                    toggle<&R::codegen, &CodegenRequest::unwind_tables>),
        /* (clang has no -fno-freestanding) */
        Row::flag("freestanding",
                  set<&R::settings, &CodegenSettings::freestanding, true>,
                  "There may be no C library"),
        Row::flag("hosted",
                  set<&R::settings, &CodegenSettings::freestanding, false>),
        Row::equals_or_alone("align-functions", function_alignment, "N",
                             "Begin functions at multiples of N")
            .or_off(),
        Row::toggle("function-sections",
                    toggle<&R::settings, &CodegenSettings::function_sections>),
        Row::toggle("data-sections",
                    toggle<&R::settings, &CodegenSettings::data_sections>),
        Row::toggle("strict-overflow", strict_overflow),
        Row::toggle(
            "visibility-inlines-hidden",
            toggle<&R::settings, &CodegenSettings::inline_members_hidden>,
            "... but no inline member function"),
        Row::flag("semantic-interposition",
                  set<&R::settings, &CodegenSettings::interposition,
                      vroom::Interposition::Respected>,
                  "Another library may replace a shared library's functions "
                  "by others that do something else"),
        Row::flag("no-semantic-interposition",
                  set<&R::settings, &CodegenSettings::interposition,
                      vroom::Interposition::None>,
                  "... nor by any: they are called directly"),
        Row::flag("direct-access-external-data",
                  set<&R::settings, &CodegenSettings::external_data,
                      vroom::ExternalData::Direct>,
                  "A program reaches another file's variables directly"),
        Row::flag("no-direct-access-external-data",
                  set<&R::settings, &CodegenSettings::external_data,
                      vroom::ExternalData::Table>,
                  "... through the global offset table"),
        Row::toggle("merge-all-constants",
                    toggle<&R::settings, &CodegenSettings::constants_merged>,
                    "Constants that are equal may be one object"),
        Row::toggle("builtin", toggle<&R::settings, &CodegenSettings::builtins>,
                    "A function like memcpy is known by its name"),
        Row::joined("no-builtin-", builtin_disable, "NAME", "... but not NAME"),
        Row::toggle("jump-tables",
                    toggle<&R::settings, &CodegenSettings::jump_tables>,
                    "A switch may be a table"),
        Row::toggle("finite-loops",
                    toggle<&R::codegen, &CodegenRequest::finite_loops>,
                    "A loop that does nothing ends"),
        /* (clang has no -fno-instrument-functions) */
        Row::flag(
            "instrument-functions",
            set<&R::settings, &CodegenSettings::functions_instrumented, true>,
            "Call a function at each entry and exit"),
        one_of<&R::settings, &CodegenSettings::thread_local_model,
               thread_local_models>("tls-model", "MODEL",
                                    "How thread-local variables are reached"),
        Row::equals("patchable-function-entry", patchable_entry, "N[,BEFORE]",
                    "Room to patch at each function's entry"),
        Row::toggle("stack-protector",
                    stack_protector<vroom::StackProtector::Basic>,
                    "Check that no array was written past"),
        Row::flag("stack-protector-strong",
                  stack_protector<vroom::StackProtector::Strong>),
        Row::flag("stack-protector-all",
                  stack_protector<vroom::StackProtector::All>),
        Row::equals_or_alone("cf-protection", branch_checks, "WHAT",
                             "Control flow can be checked: branch, return, "
                             "full or none"),
        Row::equals("trivial-auto-var-init", automatic_variables, "HOW",
                    "What a variable without a value has: zero or "
                    "uninitialized"),
        Row::equals("zero-call-used-regs", cleared_registers),
        Row::equals_or_separate(
            "debug-compilation-dir",
            text<&R::debug, &vroom::DebugOptions::directory>, "DIR",
            "The directory that debug information names"),

        Row::equals("file-compilation-dir",
                    text<&R::debug, &vroom::DebugOptions::directory>),

        /* (there is one linker) */
        Row::equals("use-ld", nullptr),

        /* checks at run time */
        Row::equals("sanitize", sanitizers<true>, "CHECKS",
                    "Check at run time: array-bounds"),
        Row::equals("no-sanitize", sanitizers<false>),
        Row::equals_or_alone("sanitize-trap", sanitizer_traps<true>, "CHECKS",
                             "A failed check traps"),
        Row::equals_or_alone("no-sanitize-trap", sanitizer_traps<false>),
        Row::toggle("sanitize-undefined-trap-on-error",
                    toggle<&R::settings, &CodegenSettings::failed_check_traps>),

        /* arithmetic */
        Row::toggle("fast-math", fast_math, "Arithmetic need not be IEEE's"),
        Row::toggle("unsafe-math-optimizations", unsafe_math),
        Row::toggle("finite-math-only", finite_math,
                    "There is no NaN and no infinity"),
        Row::toggle("honor-nans", toggle<&R::floating, &FloatOptions::nans>),
        Row::toggle("honor-infinities",
                    toggle<&R::floating, &FloatOptions::infinities>),
        Row::toggle("signed-zeros",
                    toggle<&R::floating, &FloatOptions::signed_zeros>),
        Row::toggle("associative-math",
                    toggle<&R::floating, &FloatOptions::reassociates>),
        Row::toggle("reciprocal-math",
                    toggle<&R::floating, &FloatOptions::reciprocals>),
        Row::toggle("approx-func",
                    toggle<&R::floating, &FloatOptions::approximate_functions>),
        Row::toggle("math-errno",
                    toggle<&R::codegen, &CodegenRequest::math_errno>,
                    "Mathematical functions set errno"),
        Row::toggle("rounding-math",
                    toggle<&R::floating, &FloatOptions::rounding_mode_varies>,
                    "The program changes the rounding mode"),
        Row::toggle("trapping-math", trapping_math,
                    "The program looks at floating-point exceptions"),
        one_of<&R::codegen, &CodegenRequest::float_exceptions,
               float_exceptions>("fp-exception-behavior", "HOW", "... so far"),
        one_of<&R::floating, &FloatOptions::contraction, contractions>(
            "fp-contract", "HOW", "Whether a * b + c is one operation"),
        Row::equals("excess-precision", excess_precision),
        Row::equals("fp-model", float_model, "MODEL",
                    "All of these: precise, strict, fast or aggressive"),

        /* one optimization, whatever the level (doc/OPTIMIZATION.md) */
        Row::toggle("inline", optimization<Optimization::Inlining>,
                    "Inline calls"),
        Row::toggle("inline-functions",
                    optimization<Optimization::InlineFunctions>),
        Row::toggle("rotate-loops", optimization<Optimization::RotateLoops>,
                    "Put a loop's test at its end"),
        Row::toggle("reorder-blocks", optimization<Optimization::ReorderBlocks>,
                    "Put what a branch seldom goes to behind the other blocks"),
        Row::toggle("shrink-wrap", optimization<Optimization::ShrinkWrap>,
                    "Move a prologue to the paths that need it"),
        Row::toggle("vectorize", optimization<Optimization::Vectorize>,
                    "Vectorize loops"),
        Row::toggle("tree-vectorize", optimization<Optimization::Vectorize>),
        Row::toggle("slp-vectorize", optimization<Optimization::SlpVectorize>,
                    "Vectorize straight code"),
        Row::toggle("tree-slp-vectorize",
                    optimization<Optimization::SlpVectorize>),
        Row::toggle("unroll-loops", optimization<Optimization::UnrollLoops>,
                    "Run several rounds of a loop at a time"),
        /* (clang has it, off, and does nothing to be seen with it) */
        Row::toggle("loop-interchange", nullptr),
        Row::toggle("hoist-loop-constants",
                    optimization<Optimization::HoistLoopConstants>),
        Row::toggle("address-clone", optimization<Optimization::AddressClone>),
        Row::toggle("carry-flags", optimization<Optimization::CarryFlags>),
        Row::toggle("redundant-extensions",
                    optimization<Optimization::RedundantExtensions>),
        Row::toggle("sink-increments",
                    optimization<Optimization::SinkIncrements>),
        Row::toggle("hoist-loop-loads",
                    optimization<Optimization::HoistLoopLoads>),
        Row::toggle("hoist-loop-values",
                    optimization<Optimization::HoistLoopValues>),
        Row::toggle("hoist-loop-addresses",
                    optimization<Optimization::HoistLoopAddresses>),
        Row::toggle("delete-null-pointer-checks",
                    optimization<Optimization::DeleteNullPointerChecks>),
        Row::toggle("sorted-tables", optimization<Optimization::SortedTables>),
        Row::toggle("strict-aliasing",
                    optimization<Optimization::StrictAliasing>,
                    "An access of one type writes no other"),
        Row::toggle("optimize-sibling-calls",
                    optimization<Optimization::SiblingCalls>,
                    "A call at the end is a jump"),

        /* asked for and not there */
        Row::equals_or_alone("lto", link_time).or_off(),
        Row::equals_or_alone("profile-generate",
                             not_implemented<Unimplemented::ProfileGenerate>)
            .or_off(),
        Row::equals_or_alone("profile-instr-generate",
                             not_implemented<Unimplemented::ProfileGenerate>)
            .or_off(),
        Row::equals_or_alone("profile-use",
                             not_implemented<Unimplemented::ProfileUse>)
            .or_off(),
        Row::equals_or_alone("profile-instr-use",
                             not_implemented<Unimplemented::ProfileUse>)
            .or_off(),
        Row::equals_or_alone("profile-sample-use",
                             not_implemented<Unimplemented::ProfileUse>)
            .or_off(),
        Row::toggle("profile-arcs", not_implemented<Unimplemented::Coverage>),
        Row::toggle("test-coverage", not_implemented<Unimplemented::Coverage>),
        Row::toggle("coverage-mapping",
                    not_implemented<Unimplemented::Coverage>),
        Row::toggle("xray-instrument", not_implemented<Unimplemented::Xray>),
        Row::equals_or_alone(
            "openmp",
            not_implemented_one_of<Unimplemented::OpenMp, openmp_runtimes>)
            .or_off(),
        Row::toggle("openmp-simd", not_implemented<Unimplemented::OpenMp>),
        Row::equals("sanitize-coverage",
                    not_implemented<Unimplemented::BlockCoverage>),
        Row::equals("no-sanitize-coverage",
                    implemented_enough<Unimplemented::BlockCoverage>),
        Row::equals("randomize-layout-seed",
                    not_implemented<Unimplemented::LayoutSeed>),
        Row::equals("randomize-layout-seed-file",
                    not_implemented<Unimplemented::LayoutSeed>),
        Row::toggle("split-stack", not_implemented<Unimplemented::SplitStack>),
        Row::equals_or_alone("save-optimization-record",
                             not_implemented<Unimplemented::OptimizationRecord>)
            .or_off(),
        Row::equals("optimization-record-file",
                    not_implemented<Unimplemented::OptimizationRecord>),
        Row::toggle("trapv", not_implemented<Unimplemented::TrappingOverflow>),
        Row::toggle("stack-clash-protection",
                    not_implemented<Unimplemented::StackClashProtection>),
        Row::toggle("common", not_implemented<Unimplemented::CommonSymbols>),
        Row::equals_or_alone("time-trace",
                             not_implemented<Unimplemented::TimeTrace>)
            .or_off(),
        Row::toggle("signaling-nans",
                    not_implemented<Unimplemented::SignalingNans>),

        Row::equals(
            "error-limit",
            number<&R::diagnostics, &vroom::DiagnosticOptions::error_limit>,
            "N", "Stop after N errors; 0: never"),
        Row::toggle("spell-checking",
                    toggle<&R::diagnostics,
                           &vroom::DiagnosticOptions::spelling_corrected>,
                    "Suggest what a misspelled name may be"),
        Row::equals(
            "spell-checking-limit",
            number<&R::diagnostics, &vroom::DiagnosticOptions::spelling_limit>,
            "N", "... N times; 0: always"),
        Row::equals(
            "macro-backtrace-limit",
            number<&R::diagnostics, &vroom::DiagnosticOptions::macro_notes>,
            "N", "Show N of a message's macro expansions; 0: all"),
        /* (a message tells each instantiation around it) */
        Row::equals("template-backtrace-limit", nullptr),
        Row::toggle("diagnostics-show-option",
                    toggle<&R::presentation, &Presentation::groups>,
                    "Show which -W a warning is of"),
        Row::toggle("color-diagnostics", color, "Color"),
        Row::equals_or_alone("diagnostics-color", color, "always|never|auto",
                             "When there is color")
            .or_off(),
        Row::toggle("caret-diagnostics",
                    toggle<&R::presentation, &Presentation::source_lines>,
                    "Show the source line"),
        Row::toggle("show-source-location",
                    toggle<&R::presentation, &Presentation::locations>,
                    "Show where a message is of"),
        Row::toggle("show-column",
                    toggle<&R::presentation, &Presentation::columns>),
        Row::flag("diagnostics-absolute-paths",
                  set<&R::presentation, &Presentation::whole_paths, true>),
        Row::toggle("diagnostics-show-line-numbers",
                    toggle<&R::presentation, &Presentation::line_numbers>),
        Row::toggle("diagnostics-fixit-info",
                    toggle<&R::presentation, &Presentation::fixes_drawn>,
                    "Show what may repair an error"),
        Row::toggle("diagnostics-show-id",
                    toggle<&R::presentation, &Presentation::ids>,
                    "Show each message's name"),
        one_of<&R::presentation, &Presentation::format, diagnostic_formats>(
            "diagnostics-format", "FORMAT", "Messages for people or programs"),
        one_of<&R::presentation, &Presentation::style, diagnostic_styles>(
            "diagnostics-style", "STYLE", "How a message looks"),
        Row::equals("diagnostics-text-art-charset", drawings,
                    "ascii|unicode|emoji|none", "What drawings are made of"),
        Row::equals("diagnostics-add-output", diagnostics_file,
                    "KIND:file=PATH",
                    "Write the messages to PATH too, as sarif or html"),
        Row::toggle("diagnostics-parseable-fixits",
                    toggle<&R::presentation, &Presentation::fixes_as_lines>),
        Row::flag("diagnostics-generate-patch",
                  set<&R::presentation, &Presentation::fixes_as_patch, true>),
    }));

} // namespace command::clang
#endif
