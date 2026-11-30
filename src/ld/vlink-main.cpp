/* main() of the standalone tools (VLD_MAIN): vlink, vobjcopy, vnm, wasm-ld by argv[0]. */

#include "ld/options-help.h"
#include "common/cmdlib.h"
#include "ld-internal.h"

#ifdef VLD_MAIN
#ifdef VCC_WASM
int wasm_ld_main(int argc, char **argv);
#endif

int main(int argc, char **argv)
{
    const char *b = strrchr(argv[0], '/');
    if (b) {
        b = b + 1;
    } else {
        b = argv[0];
    }
    /* WebAssembly (wasmld.c): as wasm-ld, or for -mwasm64 */
    int is_wasm = strstr(b, "wasm-ld") != nullptr;
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-mwasm64"))
            is_wasm = 1;
    if (common::cmdlib_wants_help(argc, argv) ||
        (is_wasm && argc == 3 && !strcmp(argv[1], "-mwasm64") &&
         !strcmp(argv[2], "--help"))) {
        printf(
            "Usage: %s [OPTIONS] INPUT...\n  --help  Show available options.\n",
            b);
        if (is_wasm)
            ld::wasm_linker_options_print();
        else if (strstr(b, "objcopy"))
            ld::objcopy_options_print();
        else if (strstr(b, "nm") && !strstr(b, "link"))
            ld::nm_options_print();
        else
            ld::linker_options_print();
        return 0;
    }
    if (is_wasm) {
#ifdef VCC_WASM
        return wasm_ld_main(argc, argv);
#else
        fprintf(stderr, "vcc: error: this build has no WebAssembly support "
                        "(make VCC_WASM=1)\n");
        return 1;
#endif
    }
    if (strstr(b, "objcopy"))
        return ld::objcopy_main(argc, argv, AT_FDCWD, stderr);
    if (strstr(b, "nm") && !strstr(b, "link"))
        return ld::nm_main(argc, argv, AT_FDCWD, stdout, stderr);
    ld::standalone = true;
    /* VLD_REPEAT=N: link N times in one process (for profilers) */
    const char *rep = getenv("VLD_REPEAT");
    for (int i = rep ? atoi(rep) : 1; i > 1; i--)
        if (ld::ld_main(argc, argv, AT_FDCWD, stderr))
            return 1;
    ld::keep_mappings = true;
    return ld::ld_main(argc, argv, AT_FDCWD, stderr);
}
#endif
