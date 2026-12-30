/* ld_main: the entry point vlink calls for one link; link, the library's. */
module;

#include <stdlib.h>
#include <variant>
#include "ld/link-options.h"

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

/* what is asked for: a request, or the words of a command line */
struct ElfLink {
    const LinkRequest *request = nullptr;
    int argc = 0;
    char **argv = nullptr;
};

static int elf_link(const ElfLink &asked, port::Dir dirfd, FILE *err, FILE *out,
                    const LinkHost *host)
{
    int rc = 0;
    FILE *error_stream = err ? err : stderr;

    port::task_mutex_lock(
        &ld::link_lock); /* (a second link waits off the CPU budget) */
    ld::files_given = host;
    common::vector<ld::MadeUnit> made_units{};
    bool again = true;
    while (again) {
        again = false;
        ld::Context *ctx = ld::context_create(error_stream, dirfd);
        if (!ctx) {
            if (host)
                host->messages->take(host->messages->context,
                                     {.text = "out of memory"});
            else
                fprintf(error_stream, "vld: error: out of memory\n");
            rc = 1;
            break;
        }
        if (out)
            ctx->out = out;
        ctx->diagnostics.host = host;
        ctx->made_units = &made_units;
        if (asked.request)
            rc = ld::link_run(ctx, *asked.request);
        else
            rc = ld::link_run(ctx, asked.argc, asked.argv);
        again = ctx->restarts && !rc;
        ld::context_destroy(ctx);
        ld::regions_free();
    }
    ld::regions_free();
    for (const ld::MadeUnit &made : made_units)
        free(made.object);
    made_units.release();
    ld::files_given = nullptr;
    port::mutex_unlock(&ld::link_lock);
    return rc;
}

int link(const LinkRequest &request, port::Dir dirfd, FILE *out,
         const LinkHost &host)
{
    const LinkFormat &format = request.options.format;
    if (std::holds_alternative<MachLinkOptions>(format))
        return ld::macho_link(request, dirfd, host);
    if (std::holds_alternative<PeLinkOptions>(format))
        return ld::pe_link(request, dirfd, host);
    if (std::holds_alternative<WasmLinkOptions>(format))
        return ld::wasm_link(request, dirfd, host);
    return ld::elf_link({.request = &request}, dirfd, nullptr, out, &host);
}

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
        rc = ld::elf_link({.argc = argc, .argv = argv}, dirfd, err, out,
                          nullptr);
    }
    return rc;
}

} // namespace ld

} // extern "C++"
