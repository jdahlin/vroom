/* pthread_cancel and pthread_exit unwind with libgcc_s.so.1, which glibc loads, through frames
   whose personality and landing pads use ours; what is thrown before and after is caught.
   (libc++abi cannot rethrow such an exception from a catch (...): with libgcc_s alone neither.) */
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>

static int destroyed;
struct Counted {
    ~Counted() { destroyed++; }
};

static void wait_here()
{
    Counted here;
    for (;;)
        pause();
}

static void *cancelled(void *)
{
    Counted here;
    wait_here();
    return nullptr;
}

static void leave()
{
    Counted here;
    pthread_exit(&destroyed);
}

static void *leaving(void *)
{
    Counted here;
    leave();
    return nullptr;
}

static bool caught(int value)
{
    try {
        Counted here;
        throw value;
    } catch (int got) {
        return got == value;
    }
}

int main()
{
    if (!caught(1) || destroyed != 1)
        return 1;
    /* (glibc ends the program without the library: nothing to test) */
    void *library = dlopen("libgcc_s.so.1", RTLD_LAZY);
    if (!library)
        return 0;
    dlclose(library);

    pthread_t thread;
    void *result = nullptr;
    if (pthread_create(&thread, nullptr, cancelled, nullptr))
        return 2;
    pthread_cancel(thread);
    pthread_join(thread, &result);
    /* (cancelled before it began, or in it) */
    if (result != PTHREAD_CANCELED || (destroyed != 1 && destroyed != 3))
        return 3;
    if (pthread_create(&thread, nullptr, cancelled, nullptr))
        return 4;
    destroyed = 0;
    usleep(20000);
    pthread_cancel(thread);
    pthread_join(thread, &result);
    if (result != PTHREAD_CANCELED || destroyed != 2)
        return 5;
    destroyed = 0;
    if (pthread_create(&thread, nullptr, leaving, nullptr))
        return 6;
    pthread_join(thread, &result);
    if (result != &destroyed || destroyed != 2)
        return 7;
    return caught(2) && destroyed == 3 ? 0 : 8;
}
