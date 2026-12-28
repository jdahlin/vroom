/* The engine of a unit, opened, and what it asks of the source map. */
module;

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port/fd.h"
#include "common/buffer.h"
#include "diag/diag.h"

module diag;

import :internal;

extern "C++" {

namespace diag
{

void engine_open(diag::Engine *engine, const diag::Options *options,
                 const diag::SourceMap *source, void *source_context,
                 common::Region *memory)
{
    const char *track = getenv("VCC_TRACK_DIAG");
    int fd = 2;

    if (options->errfd)
        fd = options->errfd;
    engine->options = options;
    engine->source = source;
    engine->source_context = source_context;
    engine->memory = memory;
    engine->track = track && *track && *track != '0';
    engine->color = options->diag_color > 0 ||
                    (options->diag_color == 0 && port::file_is_terminal(fd));
}

bool location_is_valid(const diag::Engine *engine, uint32_t loc,
                       diag::SourceFile *file)
{
    return engine->source->file(engine->source_context, loc, file) &&
           loc >= file->location_base &&
           loc - file->location_base <= file->lex_file->size;
}

int include_chain(const diag::Engine *engine, const diag::SourceFile &file,
                  uint32_t *at)
{
    diag::SourceFile x = file;
    int n = 0;

    while (x.included_from && n < diag::include_chain_max) {
        uint32_t from = x.included_from;

        at[n++] = from;
        if (!engine->source->file(engine->source_context, from, &x))
            break;
    }
    return n;
}

} // namespace diag

} // extern "C++"
