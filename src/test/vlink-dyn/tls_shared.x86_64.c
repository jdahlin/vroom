/* vlink -shared: general-dynamic and local-dynamic TLS in a shared object (DTPMOD64/DTPOFF64 pairs in .got and the
   call to __tls_get_addr kept), each thread with its own variables; the object is built by the judge from
   tls_shared.x86_64-lib.c and found beside this image */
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
