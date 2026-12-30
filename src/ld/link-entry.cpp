/* ld_main: the entry point vlink call for one link. */
module;

#include <stdlib.h>
#include <stdio.h>
#include "port/sync.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* one ELF link at a time in the process */
static port::Mutex link_lock = PORT_MUTEX_INIT;

int ld_main(int argc, char **argv, port::Dir dirfd, FILE *err, FILE *out)
{
    common::Owned<common::BlockArena<>> response_memory;
    port::response_files_expand(&argc, &argv, dirfd, &response_memory);
    int rc = 0;
    if (ld::wasm_link_wanted(argc, argv, dirfd)) {
        rc = ld::wasm_link(argc, argv, dirfd, err);
    } else if (ld::first_input_is_macho(argc, argv, dirfd)) {
        rc = ld::macho_link(argc, argv, dirfd, err);
    } else if (ld::pe_link_wanted(argc, argv, dirfd)) {
        rc = ld::pe_link(argc, argv, dirfd, err);
    } else {
        FILE *error_stream = err ? err : stderr;

        port::task_mutex_lock(
            &ld::link_lock); /* (a second link waits off the CPU budget) */
        common::vector<ld::MadeUnit> made_units{};
        bool again = true;
        while (again) {
            again = false;
            ld::Context *ctx = ld::context_create(error_stream, dirfd);
            if (!ctx) {
                fprintf(error_stream, "vld: error: out of memory\n");
                rc = 1;
                break;
            }
            if (out)
                ctx->out = out;
            ctx->made_units = &made_units;
            rc = ld::link_run(ctx, argc, argv);
            again = ctx->restarts && !rc;
            ld::context_destroy(ctx);
            ld::regions_free();
        }
        for (const ld::MadeUnit &made : made_units)
            free(made.object);
        made_units.release();
        port::mutex_unlock(&ld::link_lock);
    }
    return rc;
}

} // namespace ld

} // extern "C++"
