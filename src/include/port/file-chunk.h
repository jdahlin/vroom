/* file-chunk.h: a file read in chunks, for a job that does not map it whole. */
#ifndef VCC_PORT_FILE_CHUNK_H
#define VCC_PORT_FILE_CHUNK_H
#include <stddef.h>

namespace port
{

/* a byte range to write with others (file_write_chunks, port/fd.h) */
struct FileChunk {
    const void *data;
    size_t length;
};

} // namespace port
#endif
