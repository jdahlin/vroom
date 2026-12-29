//% skip when=os:emscripten why=calls __cxa_thread_atexit_impl, glibc's
/* cxx-run-requires: os!=windows */
// std: c++20
/* [basic.stc.thread], [basic.start.dynamic]/7, [basic.start.term]/2: the
   variables of two threads, initialized by code and destroyed: of a
   namespace, a class, a template and a block, references and the temporaries
   they extend, each its own; __thread */
extern "C" int printf(const char *, ...);
extern "C" int pthread_create(unsigned long *, const void *, void *(*)(void *),
                              void *);
extern "C" int pthread_join(unsigned long, void **);

/* libstdc++'s, which the test run time has not */
#ifndef __APPLE__ /* (dyld registers them: _tlv_atexit) */
extern "C" int __cxa_thread_atexit_impl(void (*)(void *), void *, void *);
extern "C" int __cxa_thread_atexit(void (*destructor)(void *), void *object,
                                   void *handle)
{
    return __cxa_thread_atexit_impl(destructor, object, handle);
}
#endif

static int made, gone, order;
static int next()
{
    return ++order;
}

struct Counted {
    int value;
    Counted(int v) : value(v)
    {
        made++;
    }
    ~Counted()
    {
        gone += value;
    }
};
int target = 7;
static int &pick()
{
    return target;
}

thread_local int first = next();
thread_local int second = next() * 10 + first;
thread_local Counted object(5);
thread_local int &chosen = pick();
thread_local const int &extended = next() + 100;
thread_local int &&changed = 40;
static thread_local int own = next() + 1000;
inline thread_local int shared = next() + 2000;
struct Members {
    static thread_local int a;
    static inline thread_local int b = next() + 3000;
};
thread_local int Members::a = next() + 4000;
template <class T> struct Holder {
    static thread_local T t;
    static thread_local Counted c;
    static thread_local int plain;
};
template <class T> thread_local T Holder<T>::t = T(next());
template <class T> thread_local Counted Holder<T>::c(9);
template <class T> thread_local int Holder<T>::plain = 77;
template <class T> thread_local T each = T(next() + 5000);
struct Self {
    Self *me;
    constexpr Self() : me(this)
    {
    }
};
thread_local Self self;
__thread int direct = 3;
__thread int *null_pointer;

static int local(int v)
{
    thread_local Counted counted(v);
    thread_local Counted two[2] = {1, 2};
    static __thread int calls = 10;
    thread_local const Counted &reference = Counted(20);
    calls++;
    return counted.value + two[1].value * 100 + calls * 1000 +
           reference.value * 100000;
}

static void *in_thread(void *)
{
    order = 0;
    made = 0;
    changed++;
    direct++;
    printf("%d %d %d %d\n", second, first, object.value, chosen);
    printf("%d %d %d\n", extended, changed, direct);
    printf("%d %d\n", own > 1000, shared > 2000);
    printf("%d %d\n", Members::a > 4000, Members::b > 3000);
    printf("%d %d\n", Holder<long>::t > 0, Holder<long>::plain);
    printf("%d %d\n", Holder<int>::c.value, each<int> > 5000);
    printf("%d %d\n", self.me == &self, null_pointer == nullptr);
    printf("%d %d\n", local(4), local(5));
    printf("made %d\n", made);
    return nullptr;
}

int main()
{
    for (int i = 0; i < 2; i++) {
        unsigned long id = 0;
        gone = 0;
        if (pthread_create(&id, nullptr, in_thread, nullptr) ||
            pthread_join(id, nullptr))
            return 1;
        printf("gone %d\n", gone);
    }
}
