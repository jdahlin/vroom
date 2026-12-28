/* four threads: a mutex, an atomic counter, thread-local storage, join with a result */
#include <pthread.h>
#include <stdio.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static long guarded;
static _Atomic long counted;
static _Thread_local long mine;

static void *work(void *argument)
{
    long id = (long)argument;
    for (int i = 0; i < 50000; i++) {
        pthread_mutex_lock(&lock);
        guarded++;
        pthread_mutex_unlock(&lock);
        counted += 2;
        mine += id;
    }
    return (void *)mine;
}

int main(void)
{
    pthread_t threads[4];
    long results = 0;
    for (long i = 0; i < 4; i++)
        if (pthread_create(&threads[i], 0, work, (void *)(i + 1)))
            return 1;
    for (int i = 0; i < 4; i++) {
        void *result = 0;
        pthread_join(threads[i], &result);
        results += (long)result;
    }
    printf("%ld %ld %ld\n", guarded, (long)counted, results);
    return 0;
}
