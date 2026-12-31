/*
 * debug-saved.cpp: -g through the functions kept as VIR (gen::PrebuiltFunctions).  What the debug records need of a
 * function and its VIR does not hold (its variables with their blocks, the calls inlined in it) is noted when it is
 * kept, and is the context's again when it is loaded; and a call inlined on VIR gets the records the walker makes of
 * one it inlines (debug_inline_enter): the copy's instructions keep their own places, inside the call.
 *
 * The words of a function (PrebuiltFunctions::debug_state): how many of each there are, then the inlined calls, the
 * locations inside them, the variables, the blocks and the statements.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

module codegen;

import :internal;
import :walk;
import :builder;

extern "C++" {

namespace codegen
{

namespace
{

/* the counts at the start, and the words of one of each */
constexpr uint32_t Inlines = 0, Locations = 1, Locals = 2, Scopes = 3,
                   Positions = 4, Counts = 5;
constexpr auto WORDS = std::to_array<uint32_t>({3, 2, 9, 3, 2});

/* where the first of a kind is */
const uint32_t *first_of(const uint32_t *state, uint32_t kind)
{
    const uint32_t *at = state + Counts;
    for (uint32_t k = 0; k < kind; k++)
        at += size_t{state[k]} * WORDS[k];
    return at;
}

DebugInline inline_at(const uint32_t *state, uint32_t k)
{
    const uint32_t *at = first_of(state, Inlines) + size_t{k} * WORDS[Inlines];
    return {.parent = at[0], .function = at[1], .call_location = at[2]};
}

DebugInlineLocation location_at(const uint32_t *state, uint32_t k)
{
    const uint32_t *at =
        first_of(state, Locations) + size_t{k} * WORDS[Locations];
    return {.location = at[0], .inline_call = at[1]};
}

} // namespace

void debug_function_save(CodegenContext *e, uint32_t function)
{
    common::Owned<common::vector<uint32_t>> words;
    debug_function_words(e, words);
    if (!words.empty())
        e->compile_context->prebuilt_functions->debug_state_set(function, words);
}

void debug_function_words(const CodegenContext *e,
                          common::vector<uint32_t> &words)
{
    if (!e->unit->options->debug)
        return;
    for (const uint32_t count :
         {e->debug_inlines.size(), e->debug_inline_locations.size(),
          e->debug_locals.size(), e->debug_scopes.size(),
          e->debug_positions.size()})
        words.push_back(count);
    for (const DebugInline &x : e->debug_inlines)
        words.append_range(
            std::to_array({x.parent, x.function, x.call_location}));
    for (const DebugInlineLocation &x : e->debug_inline_locations)
        words.append_range(std::to_array({x.location, x.inline_call}));
    for (const CodegenDebugLocal &x : e->debug_locals) {
        const auto offset = static_cast<uint64_t>(x.offset);
        const uint32_t flags = static_cast<uint32_t>(x.is_placed) |
                               static_cast<uint32_t>(x.is_indirect) << 1 |
                               static_cast<uint32_t>(x.is_variable) << 2;
        words.append_range(std::to_array(
            {x.symbol, flags, static_cast<uint32_t>(offset),
             static_cast<uint32_t>(offset >> 32), uint32_t{x.base_register},
             x.scope, x.slot_limit, x.next_in_scope, x.variable}));
    }
    for (const CodegenDebugScope &x : e->debug_scopes)
        words.append_range(std::to_array(
            {x.parent, static_cast<uint32_t>(x.has_objects), x.locals}));
    for (const CodegenDebugPosition &x : e->debug_positions)
        words.append_range(std::to_array({x.scope, x.location}));
}

bool debug_function_load(CodegenContext *e, uint32_t function)
{
    const uint32_t *state =
        e->compile_context->prebuilt_functions->debug_state(function);
    if (!e->unit->options->debug || !state)
        return false;
    codegen_debug_function_begin(e);
    for (uint32_t k = 0; k < state[Inlines]; k++)
        e->debug_inlines.push_back(inline_at(state, k));
    for (uint32_t k = 0; k < state[Locations]; k++)
        e->debug_inline_locations.push_back(location_at(state, k));
    const uint32_t *at = first_of(state, Locals);
    for (uint32_t k = 0; k < state[Locals]; k++, at += WORDS[Locals])
        e->debug_locals.push_back({.symbol = at[0],
                                   .is_placed = (at[1] & 1) != 0,
                                   .is_indirect = (at[1] & 2) != 0,
                                   .is_variable = (at[1] & 4) != 0,
                                   .offset = static_cast<int64_t>(
                                       uint64_t{at[3]} << 32 | uint64_t{at[2]}),
                                   .base_register = static_cast<uint8_t>(at[4]),
                                   .scope = at[5],
                                   .slot_limit = at[6],
                                   .next_in_scope = at[7],
                                   .variable = at[8]});
    for (uint32_t k = 0; k < state[Scopes]; k++, at += WORDS[Scopes])
        e->debug_scopes.push_back({.parent = at[0],
                                   .first_row = 0,
                                   .end_row = 0,
                                   .is_ranged = false,
                                   .has_objects = at[1] != 0,
                                   .locals = at[2]});
    for (uint32_t k = 0; k < state[Positions]; k++, at += WORDS[Positions])
        e->debug_positions.push_back({.scope = at[0], .location = at[1]});
    return true;
}

void debug_saved_locations_append(const cc::Unit *c,
                                  common::vector<uint32_t> *out)
{
    const gen::PrebuiltFunctions *functions = c->prebuilt_functions;
    if (!functions)
        return;
    for (uint32_t s = 0; s < functions->symbol_span(); s++) {
        const uint32_t *state = functions->debug_state(s);
        if (!state)
            continue;
        for (uint32_t k = 0; k < state[Inlines]; k++)
            out->push_back(inline_at(state, k).call_location);
        for (uint32_t k = 0; k < state[Locations]; k++)
            out->push_back(location_at(state, k).location);
        const uint32_t *at = first_of(state, Positions);
        for (uint32_t k = 0; k < state[Positions]; k++, at += WORDS[Positions])
            out->push_back(at[1]);
    }
}

void DebugCopy::begin(uint32_t symbol, uint32_t call_location)
{
    const cc::Sym &y = e->compile_context->syms[symbol];
    function = symbol;
    call = call_location;
    is_described = !(y.flags & cc::AstSymbolFlagNodebug);
    if (!is_described)
        return;
    uint32_t place = call_location == vir::EDIT_NO_LOCATION ? 0 : call_location;
    const uint32_t outer = debug_location_decode(e, &place);
    e->debug_inlines.push_back(
        {.parent = outer, .function = symbol, .call_location = place});
    node = e->debug_inlines.size();
    saved = e->compile_context->prebuilt_functions->debug_state(symbol);
    for (uint32_t k = 0; saved && k < saved[Inlines]; k++) {
        DebugInline nested = inline_at(saved, k);
        nested.parent += node;
        e->debug_inlines.push_back(nested);
    }
}

uint32_t DebugCopy::location(uint32_t of_callee)
{
    if (!is_described)
        return call;
    uint32_t place = of_callee == vir::EDIT_NO_LOCATION ? 0 : of_callee;
    uint32_t inside = node;
    const uint32_t k = of_callee & ~debug_inline_location;
    if ((of_callee & debug_inline_location) == debug_inline_location && saved &&
        k < saved[Locations]) {
        const DebugInlineLocation at = location_at(saved, k);
        place = at.location;
        inside += at.inline_call;
    }
    if (!place) /* (the function's own, as virbuild_prebuilt_load has it) */
        place = SymbolInfo::of(e->compile_context, function, false).location;
    const uint32_t outer = e->debug_inline_current;
    e->debug_inline_current = inside;
    const uint32_t encoded = debug_location_encode(e, place);
    e->debug_inline_current = outer;
    return encoded;
}

} // namespace codegen

} // extern "C++"
