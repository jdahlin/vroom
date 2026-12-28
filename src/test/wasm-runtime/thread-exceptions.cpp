// an exception thrown and caught in a thread (the landing pad's context is thread-local), then exit() from a
// thread ends the program with that status
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static void *thrower(void *argument)
{
    try {
        throw (long)argument;
    } catch (long value) {
        return (void *)(value * 2);
    }
}

static void *leaver(void *)
{
    exit(7);
}

int main()
{
    pthread_t thread;
    void *result = nullptr;
    pthread_create(&thread, nullptr, thrower, (void *)21);
    pthread_join(thread, &result);
    printf("%ld\n", (long)result);
    fflush(stdout);
    pthread_create(&thread, nullptr, leaver, nullptr);
    pthread_join(thread, &result);
    return 0;
}
