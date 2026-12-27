// [class.temporary]/6, [basic.stc.thread]: a temporary bound to a thread_local
// reference, or to a reference member of a thread_local object, is one per
// thread and is destroyed when its thread ends.
extern "C" {
typedef unsigned long pthread_t;
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
}
/* (one thread runs at a time) */
static int live, wrong;
struct Base {
    int first = 1;
};
struct Value {
    int value;
    explicit Value(int v) : value(v) { live++; }
    ~Value()
    {
        value = 0;
        live--;
    }
};
struct Derived : Base, Value {
    explicit Derived(int v) : Value(v) {}
};
struct Holder {
    const Value &held;
};

static void check(int n)
{
    thread_local const Value &reference = Derived(n);
    thread_local Holder holder = {Value(n + 1)};
    thread_local Holder base = {Derived(n + 2)};
    if (reference.value != n || holder.held.value != n + 1 ||
        base.held.value != n + 2)
        wrong++;
}

static void *work(void *argument)
{
    const int n = *static_cast<int *>(argument);
    check(n);
    check(n);
    if (live != 3)
        wrong++;
    return nullptr;
}

int main()
{
    for (int n = 10; n < 40; n += 10) {
        pthread_t thread;
        if (pthread_create(&thread, nullptr, work, &n) ||
            pthread_join(thread, nullptr) || live != 0)
            wrong++;
    }
    return wrong != 0;
}
