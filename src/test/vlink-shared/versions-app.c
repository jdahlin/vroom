/* what the loader finds in libvlink-versions.so (argument 1) of each version (`local`: V1's is hidden), and that -z nodelete keeps it */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
typedef int function(void);
int main(int argc, char **argv)
{
    void *library = dlopen(argv[1], RTLD_NOW);
    if (!library) {
        puts(dlerror());
        return 1;
    }
    function *first = (function *)dlvsym(library, "answer", "V1");
    function *second = (function *)dlvsym(library, "answer", "V2");
    function *either = (function *)dlsym(library, "answer");
    function *ask = (function *)dlsym(library, "ask");
    if (argc > 2)
        return first || !second || second() != 42;
    if (!first || !second || !either || !ask)
        return 2;
    if (first() != 41 || second() != 42 || either() != 42 || ask() != 142)
        return 3;
    if (dlsym(library, "new_answer"))
        return 4;
    dlclose(library);
    return dlopen(argv[1], RTLD_NOW | RTLD_NOLOAD) ? 0 : 5;
}
