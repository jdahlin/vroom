/* ld_main: the entry point vlink call for one link; link_with, the library's. */

#include "port/sync.h"
#include "port/response-files.h"
#include "ld-internal.h"

namespace ld
{

/* one ELF link at a time in the process */
static port::Mutex link_lock = PORT_MUTEX_INIT;

static int elf_link(int argc, char **argv, port::Dir dirfd, FILE *err,
                    FILE *out, const LinkHost *host)
{
    int rc = 0;
    FILE *error_stream = err ? err : stderr;

    port::task_mutex_lock(
        &ld::link_lock); /* (a second link waits off the CPU budget) */
    ld::files_given = host;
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
    ld::files_given = nullptr;
    port::mutex_unlock(&ld::link_lock);
    return rc;
}

int link_with(LinkFormat format, int argc, char **argv, port::Dir dirfd,
              FILE *err, FILE *out, const LinkHost &host)
{
    switch (format) {
    case LinkFormat::MachO:
        return ld::macho_link(argc, argv, dirfd, err, &host);
    case LinkFormat::Pe:
        return ld::pe_link(argc, argv, dirfd, err, &host);
    case LinkFormat::Wasm:
        return ld::wasm_link(argc, argv, dirfd, err, &host);
    case LinkFormat::Elf:
        break;
    }
    return ld::elf_link(argc, argv, dirfd, err, out, &host);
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
        rc = ld::elf_link(argc, argv, dirfd, err, out, nullptr);
    }
    return rc;
}

} // namespace ld
