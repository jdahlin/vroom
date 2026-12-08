// [class.temporary]/6, [basic.stc.thread]: the temporary bound to a
// thread_local reference is the thread's own.
#include <pthread.h>

struct T {
    int v;
    explicit T(int x) : v(x)
    {
    }
    ~T()
    {
    }
};

int made;

__attribute__((noinline)) const T *get()
{
    thread_local const T &r = T(__atomic_add_fetch(&made, 1, __ATOMIC_RELAXED));
    return &r;
}

static void *other(void *main_object)
{
    const T *mine = get();
    if (mine == main_object || mine->v != 2)
        return nullptr;
    return main_object;
}

int main()
{
    const T *mine = get();
    pthread_t t;
    void *result = nullptr;
    pthread_create(&t, nullptr, other, const_cast<T *>(mine));
    pthread_join(t, &result);
    return result == nullptr || mine->v != 1;
}
