/* port/stable-memory.h: a region that comes back from the pool, a snapshot
   mapped in its place, pages made read only and writable again */
#include <stdio.h>
#include <string.h>

#include "port/stable-memory.h"
#ifdef __linux__
#include <unistd.h>
#endif

namespace
{
int failures;

void check(bool ok, const char *what)
{
    if (ok)
        return;
    fprintf(stderr, "stable-memory-test: %s\n", what);
    failures++;
}

#ifdef __linux__
/* whether the byte at p may be written, asked of the kernel: read() into a
   page that is read only fails and raises no signal */
bool writable(char *p)
{
    int ends[2];
    if (pipe(ends) != 0)
        return false;
    const bool sent = write(ends[1], "w", 1) == 1;
    const bool stored = sent && read(ends[0], p, 1) == 1;
    close(ends[0]);
    close(ends[1]);
    return stored;
}
#endif

constexpr size_t page = 65536; /* a multiple of every host's */

void release_check()
{
    port::StableMemory memory;
    char *start = static_cast<char *>(memory.base());
    memset(start, 'a', page);
    check(!memory.is_mapped(), "a new region is its own memory");
    memory.release(page);
    port::StableMemory again;
    check(again.base() == start, "a region released is the next one's");
    again.release(0);
}

void map_check()
{
    static char bytes[page];
    memset(bytes, 'b', sizeof bytes);
    port::StableMemory memory;
    void *own = memory.base();
    const int snapshot = port::StableMemory::snapshot_make(bytes, sizeof bytes);
    if (snapshot >= 0) {
        char *p = static_cast<char *>(memory.map(snapshot, sizeof bytes));
        check(p && memory.is_mapped() && memory.base() == p, "mapped");
        if (p) {
            check(p[0] == 'b' && p[page - 1] == 'b', "the snapshot's bytes");
            p[0] = 'c';
            p[2 * page] = 'd'; /* room to append */
        }
        port::StableMemory other;
        const char *q =
            static_cast<char *>(other.map(snapshot, sizeof bytes));
        check(q && q[0] == 'b', "a write stays in its own mapping");
        other.release(page);
        port::StableMemory::snapshot_close(snapshot);
    }
    memory.release(3 * page);
    port::StableMemory again;
    check(again.base() == own, "the region a mapping replaced goes back");
    again.release(0);
}

void protect_check()
{
#ifdef __linux__
    port::StableMemory memory;
    char *start = static_cast<char *>(memory.base());
    memset(start, 'e', 2 * page);
    memory.protect(page + 1); /* full pages only */
    check(!writable(start) && start[0] == 'e', "protected");
    check(writable(start + page), "the page after them is not");
    memory.release(2 * page);
    port::StableMemory again;
    check(again.base() == start && writable(start), "writable once released");
    again.release(0);
#endif
}
} // namespace

int main()
{
    release_check();
    map_check();
    protect_check();
    return failures != 0;
}
