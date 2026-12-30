//% flags -static
/* pthread_exit in a static program: libc.a's own calls reach our unwinder. */
#include <pthread.h>

static int destroyed;
struct Counted {
    ~Counted() { destroyed++; }
};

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

int main()
{
    pthread_t thread;
    void *result = nullptr;
    if (pthread_create(&thread, nullptr, leaving, nullptr))
        return 1;
    pthread_join(thread, &result);
    return result == &destroyed && destroyed == 2 ? 0 : 2;
}
