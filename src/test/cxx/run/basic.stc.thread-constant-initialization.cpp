//% skip when=os:emscripten why=starts a thread, which a module built without -pthread cannot
/* cxx-run-requires: os!=windows */
// [basic.stc.thread], [dcl.stc]/3: thread_local variables of internal
// linkage and of block scope (static implied), constant-initialized; a
// second thread has its own objects with the initial values.
using thread = unsigned long;
extern "C" int pthread_create(thread *, const void *, void *(*)(void *),
                              void *);
extern "C" int pthread_join(thread, void **);

struct Pair {
    int a;
    long b;
};
static thread_local int counter = 5;
static thread_local Pair pair = {1, 2};
thread_local static char bytes[3];
alignas(64) static thread_local short wide = 7;

template <class T> T next()
{
    thread_local T value = 10;
    return ++value;
}

static int used()
{
    thread_local int calls = 40;
    counter++;
    pair.b += pair.a;
    bytes[1]++;
    wide++;
    calls++;
    return counter + static_cast<int>(pair.b) + bytes[1] + wide + calls +
           next<int>();
}

static int first, second;
static void *run(void *)
{
    first = used();
    second = used();
    return nullptr;
}

int main()
{
    int here = used();
    thread t;
    if (pthread_create(&t, nullptr, run, nullptr) || pthread_join(t, nullptr))
        return 1;
    if (here != 6 + 3 + 1 + 8 + 41 + 11 || first != here)
        return 2;
    return second != here + 6 || used() != second;
}
