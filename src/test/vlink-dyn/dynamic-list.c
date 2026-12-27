/* --dynamic-list: an executable puts only the names it lists in .dynsym (as
   --export-dynamic for those): qemu's plugins/qemu-plugin.symbols.  dlsym
   finds what is exported; the listed definitions go by a glob. */
#include <dlfcn.h>
#include <stdio.h>

__attribute__((used)) int listed_one(void) { return 1; }
__attribute__((used)) int listed_two(void) { return 2; }
__attribute__((used)) int unlisted(void) { return 3; }

static void probe(const char *name)
{
    int (*f)(void) = (int (*)(void))dlsym(RTLD_DEFAULT, name);

    if (f)
        printf("%s: %d\n", name, f());
    else
        printf("%s: not exported\n", name);
}

int main(void)
{
    probe("listed_one");
    probe("listed_two");
    probe("unlisted");
    return 0;
}
