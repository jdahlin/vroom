/* The directory table of the Windows host layer (include/host-windows/host/file.h):
   Windows has no descriptor to take relative paths from, so a Dir is an index
   into the paths registered here.  A link job opens its directory once. */
#include "host/file.h"
#include <stdlib.h>
#include <string.h>

#include "port/sync.h"

namespace
{
constexpr int MaxDirs = 256;
port::Mutex table_mutex = PORT_MUTEX_INIT;
char *table[MaxDirs];
} // namespace

namespace port
{

Dir dir_open(const char *path)
{
    int found = -1;

    port::mutex_lock(&table_mutex);
    for (int i = 0; i < MaxDirs && found < 0; i++)
        if (!table[i])
            found = i;
    if (found >= 0) {
        table[found] = _strdup(path);
        if (!table[found])
            found = -1;
    }
    port::mutex_unlock(&table_mutex);
    if (found < 0)
        errno = ENOMEM;
    return {found};
}

void dir_close(Dir dir)
{
    port::mutex_lock(&table_mutex);
    if (dir.handle >= 0 && dir.handle < MaxDirs) {
        free(table[dir.handle]);
        table[dir.handle] = nullptr;
    }
    port::mutex_unlock(&table_mutex);
}

const char *dir_path(Dir dir)
{
    if (dir.handle < 0 || dir.handle >= MaxDirs)
        return nullptr;
    return table[dir.handle]; // a Dir is closed by the thread that opened it
}

} // namespace port
