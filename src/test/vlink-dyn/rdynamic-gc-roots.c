/* -rdynamic with --gc-sections: a definition the executable never calls is still
   exported, so a shared object (here libc's dlsym) finds it.  vlink collected it:
   V8's PartitionAlloc calloc was gone, glibc's calloc paired with its free. */
#include <dlfcn.h>
#include <stdio.h>

int exported_but_unused(int x) { return x * 3 + 1; }

int main(void)
{
    int (*f)(int) = (int (*)(int))dlsym(RTLD_DEFAULT, "exported_but_unused");
    /* (not exported without -rdynamic: the same under both linkers) */
    if (!f) {
        puts("not exported");
        return 0;
    }
    printf("%d\n", f(13));
    return 0;
}
