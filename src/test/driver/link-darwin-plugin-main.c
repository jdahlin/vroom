/* the program that opens link-darwin-plugin.c's bundle: argv[1] */
#include <dlfcn.h>
#include <stdio.h>

__thread int host_per_thread = 3;
int host_value(void)
{
    return 40;
}

int main(int argc, char **argv)
{
    if (argc < 2)
        return 1;
    void *bundle = dlopen(argv[1], RTLD_NOW);
    if (!bundle) {
        puts(dlerror());
        return 2;
    }
    int (*entry)(void) = (int (*)(void))dlsym(bundle, "plugin_entry");
    if (!entry || entry() != 43)
        return 3;
    return dlsym(bundle, "plugin_helper") != 0;
}
