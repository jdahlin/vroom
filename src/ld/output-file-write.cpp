/* Writing the output file, and the parallel build-id hash chunk. */

#include "port/memory.h"
#include "port/fd.h"
#include "ld-internal.h"

namespace ld
{

/*
 * The output image as a shared mapping of a temporary file beside the output (lld's
 * FileOutputBuffer): the sections are written into the file's pages, not into
 * anonymous memory copied out by write() (627 MB, 130 ms for V8's mksnapshot).  The
 * file is renamed over the output when the link succeeds and removed when it fails.
 * Where it cannot be made or mapped (a device, a pipe), anonymous memory as before.
 */
VPRIV uint8_t *output_image_map(ld::Context *ctx, uint64_t size)
{
    static std::atomic<uint32_t> serial;
    ctx->output.image_mapped = false;
    if (size && !ctx->options.relocatable) {
        size_t n = strlen(ctx->options.output_path) + 64;
        char *temporary = static_cast<char *>(ld::region_alloc(n));
        snprintf(temporary, n, "%s.vlink-tmp-%ld-%u", ctx->options.output_path,
                 static_cast<long>(port::process_id()),
                 std::atomic_fetch_add(&serial, 1) + 1);
        int fd = port::file_open_at(
            ctx->options.directory_fd, temporary,
            port::OPEN_RDWR | port::OPEN_CREATE | port::OPEN_EXCL, 0777);
        if (fd >= 0) {
            void *p = nullptr;
            if (!port::file_truncate(fd, static_cast<int64_t>(size)))
                p = port::file_map_write(fd, size);
            if (p) {
                ctx->output.image_mapped = true;
                ctx->output.image_fd = fd;
                ctx->output.image_size = size;
                ctx->output.image_temporary = temporary;
                return static_cast<uint8_t *>(p);
            }
            port::file_close(fd);
            port::path_remove_at(ctx->options.directory_fd, temporary);
        }
    }
    return static_cast<uint8_t *>(ld::region_large_alloc(size));
}

/* a failed link's mapped image: its temporary file removed */
VPRIV void output_image_discard(ld::Context *ctx)
{
    if (!ctx->output.image_mapped)
        return;
    port::file_unmap_write(ctx->output.image, ctx->output.image_size);
    port::file_close(ctx->output.image_fd);
    port::path_remove_at(ctx->options.directory_fd,
                         ctx->output.image_temporary);
    ctx->output.image_mapped = false;
    ctx->output.image = nullptr;
}

VPRIV int output_file_write(ld::Context *ctx)
{
    if (ctx->output.image_mapped) {
        ctx->output.image_mapped = false;
        bool failed =
            !port::file_unmap_write(ctx->output.image, ctx->output.image_size);
        failed = port::file_close(ctx->output.image_fd) != 0 || failed;
        ctx->output.image = nullptr;
        /* (rename replaces the old file as a new inode: a reader's mapping stays) */
        if (failed ||
            renameat(ctx->options.directory_fd, ctx->output.image_temporary,
                     ctx->options.directory_fd, ctx->options.output_path)) {
            ld::error_report(ctx, "cannot write output file %s: %s",
                             ctx->options.output_path, strerror(errno));
            port::path_remove_at(ctx->options.directory_fd,
                                 ctx->output.image_temporary);
            return 1;
        }
        return 0;
    }
    /* replace, don't truncate in place: the old file may be mmap'ed by a reader */
    port::path_remove_at(ctx->options.directory_fd, ctx->options.output_path);
    int selected;
    if (ctx->options.relocatable) {
        selected = 0666;
    } else {
        selected = 0777;
    }
    int fd = port::file_open_at(
        ctx->options.directory_fd, ctx->options.output_path,
        port::OPEN_WRITE | port::OPEN_CREATE | port::OPEN_TRUNC, selected);
    if (fd < 0) {
        ld::error_report(ctx, "cannot open output file %s: %s",
                         ctx->options.output_path, strerror(errno));
        return 1;
    }
    uint64_t off = 0;
    while (off < ctx->layout.file_size) {
        uint64_t selected_2;
        if (ctx->layout.file_size - off > (1 << 30)) {
            selected_2 = static_cast<uint64_t>((1 << 30));
        } else {
            selected_2 = ctx->layout.file_size - off;
        }
        ptrdiff_t w =
            port::file_write_bytes(fd, ctx->output.image + off, selected_2);
        if (w <= 0) {
            ld::error_report(ctx, "write %s: %s", ctx->options.output_path,
                             strerror(errno));
            port::file_close(fd);
            return 1;
        }
        off += static_cast<uint64_t>(w);
    }
    port::file_close(fd);
    return 0;
}

VPRIV void build_id_chunk_hash(void *arg, size_t i)
{
    const auto *job = static_cast<const ld::BuildIdJob *>(arg);
    uint64_t b = static_cast<uint64_t>(i) << 20,
             n = job->size - b < (1u << 20) ? job->size - b : (1u << 20);
    common::digest_blake3(job->image + b, n, job->hashes + i * 20, 20);
}

} // namespace ld
