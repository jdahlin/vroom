/*
 * wasm-linker-options.h: the options that only wasm-ld has.  Those it shares with
 * GNU ld are in gnu-linker-options.h.
 * Boundary: included by gnu-linker.cpp alone.
 */
#ifndef VCC_COMMAND_WASM_LINKER_OPTIONS_H
#define VCC_COMMAND_WASM_LINKER_OPTIONS_H

#include "gnu-linker-reading.h"
#include "option-effects.h"

namespace command::gnu_linker
{

using vroom::WasmLinkOptions;
using vroom::WasmUndefined;

static constexpr std::array undefined_handlings = {
    ValueName{"report-all", WasmUndefined::Refuse},
    ValueName{"ignore-all", WasmUndefined::Import},
    ValueName{"import-dynamic", WasmUndefined::ImportDynamic}};

template <std::optional<uint64_t> WasmLinkOptions::*Field>
static void address(Reading &reading, const Argument &argument)
{
    uint64_t value = 0;
    if (address_parse(argument.value, value))
        reading.wasm.*Field = value;
    else
        reading.value_refuse(argument);
}
template <uint64_t WasmLinkOptions::*Field>
static void size(Reading &reading, const Argument &argument)
{
    if (!address_parse(argument.value, reading.wasm.*Field))
        reading.value_refuse(argument);
}

static constexpr OptionTable wasm_options(
    "-",
    std::to_array<Option<Reading>>({
        Row::flag("no-entry", set<&R::wasm, &WasmLinkOptions::has_entry, false>,
                  "The module has functions to call, and no start"),
        Row::equals_or_separate("export", append<&R::exports>, "NAME",
                                "The module's user sees NAME"),
        Row::equals_or_separate("export-if-defined",
                                append<&R::optional_exports>),
        Row::flag("export-all",
                  set<&R::wasm, &WasmLinkOptions::all_exported, true>),
        Row::flag(
            "allow-undefined",
            set<&R::wasm, &WasmLinkOptions::undefined, WasmUndefined::Import>),
        Row::flag(
            "import-undefined",
            set<&R::wasm, &WasmLinkOptions::undefined, WasmUndefined::Import>),
        Row::flag(
            "warn-unresolved-symbols",
            set<&R::wasm, &WasmLinkOptions::undefined, WasmUndefined::Warn>),
        Row::flag(
            "error-unresolved-symbols",
            set<&R::wasm, &WasmLinkOptions::undefined, WasmUndefined::Refuse>),
        one_of<&R::wasm, &WasmLinkOptions::undefined, undefined_handlings>(
            "unresolved-symbols", "HOW", "Functions that no input defines"),
        Row::toggle("shared-memory",
                    toggle<&R::wasm, &WasmLinkOptions::shared_memory>),
        Row::flag("import-memory",
                  set<&R::wasm, &WasmLinkOptions::memory_imported, true>),
        Row::flag("no-growable-memory",
                  set<&R::wasm, &WasmLinkOptions::memory_grows, false>),
        Row::equals_or_separate("initial-memory",
                                size<&WasmLinkOptions::initial_memory>, "SIZE",
                                "The memory's size at the start"),
        Row::equals_or_separate("max-memory",
                                size<&WasmLinkOptions::largest_memory>),
        Row::equals_or_separate("global-base",
                                address<&WasmLinkOptions::data_address>),
        Row::toggle("stack-first",
                    toggle<&R::wasm, &WasmLinkOptions::stack_first>),
        Row::toggle("merge-data-segments",
                    toggle<&R::wasm, &WasmLinkOptions::data_merged>),
        Row::flag("export-table",
                  set<&R::wasm, &WasmLinkOptions::table_exported, true>),
        Row::flag("import-table",
                  set<&R::wasm, &WasmLinkOptions::table_imported, true>),
        Row::flag("growable-table",
                  set<&R::wasm, &WasmLinkOptions::table_grows, true>),
    }));

} // namespace command::gnu_linker
#endif
