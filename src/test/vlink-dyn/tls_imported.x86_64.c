/* an executable's accesses to a shared object's thread-local variables: initial-exec, and with -fPIC general-dynamic,
   which vlink rewrites to initial-exec through a TPOFF64 .got slot (as std::call_once's in libstdc++.so) */
#include <pthread.h>
#include <stdio.h>

extern __thread int imported;
extern __thread long imported_two;
int seen(void);

static void *thread(void *unused)
{
    (void)unused;
    imported += 1;
    imported_two += imported;
    printf("thread %d %ld %d\n", imported, imported_two, seen());
    return 0;
}

int main(void)
{
    imported = 20;
    int *at = &imported;
    imported_two += *at;
    pthread_t t;
    pthread_create(&t, 0, thread, 0);
    pthread_join(t, 0);
    printf("main %d %ld %d\n", imported, imported_two, seen());
    return 0;
}
