/*
 * -Wframe-larger-than=N: a function that takes more than N bytes of the stack
 * (clang's text and place).  The size is the frame's as the target lays it out,
 * saved registers included; what alloca and arrays of variable length add is
 * not in it, as in clang.
 *
 * Each function's size is written by the thread that generates it, in the
 * function's own place, and read when all rounds are over: the warnings are in
 * the order of the functions whatever the threads did.
 */
module;

#include <stdint.h>
#include <stdlib.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

void codegen_frame_sizes_begin(cc::Unit *c)
{
    if (!c->o->frame_size_limited)
        return;
    c->frame_sizes = static_cast<cc::FrameSize *>(
        calloc(codegen_symbol_count(c), sizeof(cc::FrameSize)));
    if (!c->frame_sizes)
        common::out_of_memory();
}

void codegen_frame_size_note(CodegenContext *e, uint32_t s, uint64_t bytes)
{
    if (cc::FrameSize *sizes = e->compile_context->frame_sizes)
        sizes[s].bytes = bytes;
}

void codegen_frame_sizes_round(const CodegenUnit *unit, cc::Unit *c)
{
    if (!c->frame_sizes)
        return;
    const uint32_t symbols = codegen_symbol_count(c);
    for (uint32_t s = 0; s < symbols; s++)
        c->frame_sizes[s].emitted = false;
    for (uint32_t i = 0; i < unit->chunk_count; i++) {
        const uint64_t key = unit->chunks[i].key;
        if (!(key & 1) && key >> 1 < symbols)
            c->frame_sizes[key >> 1].emitted = true;
    }
}

/* true: the warning is an error */
static bool frame_size_report(cc::Unit *c, uint32_t s, uint32_t location,
                              const char *name)
{
    const cc::FrameSize &frame = c->frame_sizes[s];
    if (!frame.emitted || frame.bytes <= c->o->frame_size_limit)
        return false;
    diag::Engine *engine = pp::diagnostics(c->p);
    diag::Info at = {.what = "warning", .loc = location};
    const bool is_error =
        diag::warning_level(engine, diag::warning_of("frame-larger-than"),
                            location) == diag::LevelError;
    diag::warning_report(
        engine, diag::warning_of("frame-larger-than"), &at,
        "stack frame size (%llu) exceeds limit (%llu) in '%s'",
        static_cast<unsigned long long>(frame.bytes),
        static_cast<unsigned long long>(c->o->frame_size_limit), name);
    return is_error;
}

int codegen_frame_sizes_warn(cc::Unit *c)
{
    int errors = 0;

    if (!c->frame_sizes)
        return 0;
    if (c->from_ast_builder) {
        /* (the newest is first) */
        cc::FrameSite *site = c->frame_sites;
        cc::FrameSite *ordered = nullptr;
        while (site) {
            cc::FrameSite *older = site->next;
            site->next = ordered;
            ordered = site;
            site = older;
        }
        c->frame_sites = nullptr;
        for (site = ordered; site; site = site->next)
            errors +=
                frame_size_report(c, site->symbol, site->location, site->name);
    } else {
        for (uint32_t s = 1; s < codegen_symbol_count(c); s++)
            if (c->frame_sizes[s].emitted) {
                common::Buffer name = {};
                /* (as written: no quotes, and main is main) */
                const SymbolInfo y = SymbolInfo::of(c, s);
                common::vtext_append(&name, y.name, y.name_length);
                common::vtext_char_append(&name, '\0');
                errors += frame_size_report(c, s, c->syms[s].loc, name.p);
                common::buffer_release(&name);
            }
    }
    free(c->frame_sizes);
    c->frame_sizes = nullptr;
    return errors;
}

} // namespace codegen

} // extern "C++"
