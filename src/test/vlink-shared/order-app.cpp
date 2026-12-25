// Two version scripts whose anonymous nodes are one: "global: *" comes before "local: *", the exact local name before
// both.  argv[1] is the library of names-app.cpp linked with them.
#include <dlfcn.h>
#include <stdio.h>
int main(int, char **argv)
{
    void *library = dlopen(argv[1], RTLD_NOW);
    if (!library) {
        puts(dlerror());
        return 1;
    }
    if (!dlsym(library, "c_starry"))
        return 2;
    if (dlsym(library, "c_star"))
        return 3;
    return 0;
}
