/* vlink -shared: initial-exec TLS of a shared object's own variables, as the sanitizers' runtimes have it: each keeps its
   .got slot, which the dynamic linker fills (it was refused); the object is built by the judge from
   tls_initial_exec.x86_64-lib.c and found beside this image */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

static int (*bump)(int);

static void *thread(void *unused)
{
    (void)unused;
    int a = bump(1);
    int b = bump(1);
    printf("thread %d %d\n", a, b);
    return 0;
}

int main(int argc, char **argv)
{
    char path[4096];
    size_t n = strlen(argv[0]);
    (void)argc;
    if (n < 4 || n + 8 > sizeof path)
        return 2;
    memcpy(path, argv[0], n - 4); /* NAME.exe -> NAME-lib.so */
    strcpy(path + n - 4, "-lib.so");
    void *h = dlopen(path, RTLD_NOW);
    if (!h) {
        printf("dlopen: %s\n", dlerror());
        return 1;
    }
    bump = (int (*)(int))dlsym(h, "bump");
    int a = bump(1);
    int b = bump(1);
    printf("main %d %d\n", a, b);
    pthread_t t;
    pthread_create(&t, 0, thread, 0);
    pthread_join(t, 0);
    printf("main again %d\n", bump(0));
    return 0;
}
