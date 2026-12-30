/*
 * link-host.h: what a caller inside the process gives a link beside its
 * request.
 *
 * Purpose: vroom's library has objects in memory and wants to know which files
 * decided the result, and takes messages as such; a command line can say none
 * of it.
 * Boundary: a link without a host (vlink) works as if this were not here.
 * Threads: `seen` is called from any of the link's threads.
 */
#ifndef VCC_LD_LINK_HOST_H
#define VCC_LD_LINK_HOST_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "common/hash-table.h"
#include "common/message.h"
#include "ld/ld.h"
#include "port/fd.h"
#include "port/file.h"

namespace ld
{

/* A file whose bytes the caller has: they are used in place, and outlive the
   link.  It hides one of that name on disk */
struct GivenInput {
    const uint8_t *bytes = nullptr;
    size_t size = 0;
    bool is_file = true; /* false: only a name for messages, and never `seen` */
};

struct LinkHost {
    /* by path, spelled as in the words */
    common::unordered_map<common::StringKey, GivenInput> given;
    void *context = nullptr;
    /* a file that was read; null `bytes`: it was looked for and is not there */
    void (*seen)(void *context, const char *path, const uint8_t *bytes,
                 size_t size) = nullptr;
    int64_t time = 0; /* what an output that has a date says */
    /* never null.  A message's first line says it, the others explain it
       (">>> referenced by ...") */
    const common::MessageSink *messages = nullptr;
    UnitsCompiler units_compiler; /* for objects of -flto */
};

/* a linker's message of `host`'s link; false: it has no host, so it is text */
VFORMAT(3, 0)
inline bool message_say(const LinkHost *host, common::MessageLevel level,
                        const char *format, va_list arguments)
{
    if (host)
        common::message_give(*host->messages, {.level = level}, format,
                             arguments);
    return host;
}

/* null: the caller has no such file */
inline const GivenInput *input_given(const LinkHost *host, const char *path)
{
    if (!host)
        return nullptr;
    const auto found = host->given.find(
        common::string_key(path, static_cast<uint32_t>(strlen(path))));
    return found == host->given.end() ? nullptr : &found->second;
}

/* (keeps errno, which the caller's message has) */
inline void input_seen(const LinkHost *host, const char *path,
                       const uint8_t *bytes, size_t size)
{
    if (!host)
        return;
    const int before = errno;
    host->seen(host->context, path, bytes, size);
    errno = before;
}

/* `path`'s bytes when the caller has them */
inline const GivenInput *input_take(const LinkHost *host, const char *path)
{
    const GivenInput *found = input_given(host, path);
    if (found && found->is_file)
        input_seen(host, path, found->bytes, found->size);
    return found;
}

/* whether `path` can be read; one that cannot is `seen` as absent */
inline bool input_is_there(const LinkHost *host, port::Dir directory,
                           const char *path)
{
    if (input_given(host, path) ||
        !port::path_access_at(directory, path, port::ACCESS_READ))
        return true;
    input_seen(host, path, nullptr, 0);
    return false;
}

/* for a file that is read elsewhere, or was in an earlier link */
inline void input_note(const LinkHost *host, port::Dir directory,
                       const char *path)
{
    if (!host)
        return;
    port::FileMapping mapping{};
    if (port::file_map_at(directory, path, &mapping)) {
        static constexpr uint8_t nothing = 0;
        input_seen(host, path, mapping.p ? mapping.p : &nothing, mapping.n);
        port::file_unmap(&mapping);
    } else {
        input_seen(host, path, nullptr, 0);
    }
}

} // namespace ld
#endif
