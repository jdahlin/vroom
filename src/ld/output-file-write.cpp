/* Writing the output file, and the parallel build-id hash chunk. */

#include "ld-internal.h"

namespace ld
{

VPRIV int output_file_write(ld::Context *ctx)
{
    /* replace, don't truncate in place: the old file may be mmap'ed by a reader */
    unlinkat(ctx->options.directory_fd, ctx->options.output_path, 0);
    int selected;
    if (ctx->options.relocatable) {
        selected = 0666;
    } else {
        selected = 0777;
    }
    int fd = openat(ctx->options.directory_fd, ctx->options.output_path,
                    O_WRONLY | O_CREAT | O_TRUNC, selected);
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
        ssize_t w = write(fd, ctx->output.image + off, selected_2);
        if (w <= 0) {
            ld::error_report(ctx, "write %s: %s", ctx->options.output_path,
                             strerror(errno));
            close(fd);
            return 1;
        }
        off += static_cast<uint64_t>(w);
    }
    close(fd);
    return 0;
}

VPRIV void build_id_chunk_hash(void *arg, size_t i)
{
    const ld::BuildIdJob *job = static_cast<const ld::BuildIdJob *>(arg);
    uint64_t b = static_cast<uint64_t>(i) << 20,
             n = job->size - b < (1u << 20) ? job->size - b : (1u << 20);
    common::digest_blake3(job->image + b, n, job->hashes + i * 20, 20);
}

} // namespace ld
