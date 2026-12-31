/*
 * built-unit.cpp: code generation for a unit that another front end built
 * (frontend/cplusplus/c/ast-builder.h): the C++ and the Rust front end's entries
 * (codegen/emit.h).
 */
module;

#include "common/hack-rank.h"
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/fail.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

int codegen_built_unit_emit(cc::Unit *c)
{
    if (c->o->link_job)
        return link_unit_emit(c);
    if (setjmp(c->bail))
        return c->errors + 1;
    if (c->o->emit && !c->errors)
        cc::ast_builder_unit_symbols_build(c);
    if (c->o->emit && !c->errors)
        c->errors += ::codegen_unit_emit(c, c->o);
    return c->errors;
}

void codegen_built_unit_write(cc::Unit *c, common::Buffer *out)
{
    common::RecordWriter stream{.out = out};
    uint8_t has_functions = c->prebuilt_functions != nullptr;

    cc::ast_builder_unit_write(c, stream);
    stream(has_functions);
    if (has_functions)
        c->prebuilt_functions->write(stream);
}

const char *codegen_built_unit_read(cc::Unit *c, const char *bytes, size_t n)
{
    common::RecordReader stream{.at = bytes, .left = n};
    uint8_t has_functions = 0;

    cc::ast_builder_unit_read(c, stream);
    stream(has_functions);
    if (stream.ok && has_functions) {
        auto *functions =
            codegen_prebuilt_functions(c, vir::Target::X8664linux);
        if (const char *wrong = functions->read(stream))
            return wrong;
    }
    if (!stream.ok || stream.left)
        return "a damaged unit";
    return nullptr;
}

cc::Unit *codegen_built_unit_reread(cc::Unit *c)
{
    if (!c->o->vir_aid.reread || !c->o->emit || c->errors)
        return c;
    common::Buffer bytes{};
    codegen_built_unit_write(c, &bytes);
    /* what is this process' own: whom to ask about a location and to tell a warning */
    pp::Context *const preprocessor = c->p;
    const cc::Options *const options = c->o;
    auto *const describe = c->describe_location;
    void *const describe_context = c->describe_location_context;
    auto *const report = c->psabi_report;
    void *const report_context = c->psabi_context;
    /* (closed first: a thread has the tables of one unit) */
    codegen_built_unit_close(c);
    c = cc::ast_builder_open(preprocessor, options);
    c->describe_location = describe;
    c->describe_location_context = describe_context;
    c->psabi_report = report;
    c->psabi_context = report_context;
    if (const char *wrong = codegen_built_unit_read(c, bytes.p, bytes.n))
        VBUG(wrong);
    common::buffer_release(&bytes);
    return c;
}

void codegen_built_unit_close(cc::Unit *c)
{
    if (hack_symbols_ranked) /* HACK: the process ends here */
        return;
    gen::PrebuiltFunctions::destroy(c->prebuilt_functions);
    cc::ast_builder_close(c);
}

gen::PrebuiltFunctions *codegen_prebuilt_functions(cc::Unit *c,
                                                   vir::Target target)
{
    if (!c->prebuilt_functions)
        c->prebuilt_functions = gen::PrebuiltFunctions::create(target);
    return c->prebuilt_functions;
}

} // namespace codegen

} // extern "C++"
