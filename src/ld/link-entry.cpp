/* ld_main: the entry point vlink call for one link. */
module;

#include <stdio.h>
#include "port/sync.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* one ELF link at a time in the process */
// TODO: #2025 the ELF linker has process-wide state, so two links cannot run at
// once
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
        ld::Context *ctx = ld::context_create(error_stream, dirfd);
        if (ctx && out)
            ctx->out = out;
        if (ctx) {
            rc = ld::link_run(ctx, argc, argv);
            ld::context_destroy(ctx);
        } else {
            fprintf(error_stream, "vld: error: out of memory\n");
            rc = 1;
        }
        ld::regions_free();
        port::mutex_unlock(&ld::link_lock);
    }
    return rc;
}

} // namespace ld

} // extern "C++"
