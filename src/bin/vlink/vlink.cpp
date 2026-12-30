/* main() of the linker's tools: vlink, vobjcopy, vnm by argv[0].  It has the compiler too, for the objects of
   v++ -flto (doc/PLAN-lto.md). */

#include "port/fd.h"
#include "ld/options-help.h"
#include "common/cmdlib.h"
#include "ld/ld.h"
#include "port/resources.h"
#include "vroom/link-time.h"
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *b = strrchr(argv[0], '/');
    if (b) {
        b = b + 1;
    } else {
        b = argv[0];
    }
    if (common::cmdlib_wants_help(argc, argv)) {
        printf(
            "Usage: %s [OPTIONS] INPUT...\n  --help  Show available options.\n",
            b);
        if (strstr(b, "objcopy"))
            ld::objcopy_options_print();
        else if (strstr(b, "nm") && !strstr(b, "link"))
            ld::nm_options_print();
        else
            ld::linker_options_print();
        return 0;
    }
    if (strstr(b, "objcopy"))
        return ld::objcopy_main(argc, argv, port::CURRENT_DIR, stderr);
    if (strstr(b, "nm") && !strstr(b, "link"))
        return ld::nm_main(argc, argv, port::CURRENT_DIR, stdout, stderr);
    ld::standalone = true;
    ld::units_compiler.compile = vroom::link_units_compile;
    port::stack_limit_raise(16u << 20); /* (as v++: compiles recurse) */
    /* VLD_REPEAT=N: link N times in one process (for profilers) */
    const char *rep = getenv("VLD_REPEAT");
    for (int i = rep ? atoi(rep) : 1; i > 1; i--)
        if (ld::ld_main(argc, argv, port::CURRENT_DIR, stderr))
            return 1;
    ld::keep_mappings = true;
    return ld::ld_main(argc, argv, port::CURRENT_DIR, stderr);
}
