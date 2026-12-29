/* The test for a Mach-O first input. */
module;

#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* the first input file (an argument that is not an option or its value) is Mach-O, or the command line ld64's */
bool first_input_is_macho(int argc, char **argv, port::Dir dirfd)
{
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (a[0] == '-') {
            /* (an option of ld64's alone) */
            if (!strcmp(a, "-arch"))
                return true;
            if (!strcmp(a, "-o") || !strcmp(a, "-T") || !strcmp(a, "-L") ||
                !strcmp(a, "-syslibroot"))
                i++;
            else if (!strcmp(a, "-platform_version"))
                i += 3; /* the platform, its minimum version, the SDK's */
            continue;
        }
        int fd = port::file_open_read_at(dirfd, a);
        if (fd < 0)
            return false;
        uint32_t m = 0;
        bool r = port::file_read_bytes(fd, &m, 4) == 4 && m == 0xfeedfacfu;
        port::file_close(fd);
        return r;
    }
    return false;
}

} // namespace ld

} // extern "C++"
