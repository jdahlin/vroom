// [basic.stc.thread], [basic.start.dynamic]/7: a thread_local variable of
// namespace or class scope with dynamic initialization or destruction is
// made in each thread that uses it, in order of definition
extern "C" {
typedef unsigned long pthread_t;
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
}
int made, gone;
int next() { return __atomic_add_fetch(&made, 1, __ATOMIC_SEQ_CST); }
struct S {
    int v;
    S() : v(7) { next(); }
    ~S() { __atomic_add_fetch(&gone, 1, __ATOMIC_SEQ_CST); }
};
thread_local S obj;
thread_local int dyn = next() * 0 + obj.v;
thread_local int plain = 3;
thread_local int *address = &plain;
thread_local int &ref = plain;
struct M {
    static thread_local S member;
};
thread_local S M::member;
template <class T> struct Per {
    static inline thread_local S value;
};
inline thread_local S inl;
namespace ns {
thread_local int n = next() * 0 + 11;
}
static thread_local S local;

static int use()
{
    int bad = 0;
    bad += obj.v != 7;
    bad += dyn != 7;
    bad += ns::n != 11;
    bad += address != &plain || &ref != &plain || ref != 3;
    bad += M::member.v != 7 || inl.v != 7 || local.v != 7;
    bad += Per<int>::value.v != 7;
    obj.v++;
    bad += obj.v != 8;
    return bad;
}

int result = -1;
static void *run(void *)
{
    result = use();
    return nullptr;
}

int main()
{
    if (use())
        return 1;
    const int one = made;
    pthread_t t;
    if (pthread_create(&t, nullptr, run, nullptr) || pthread_join(t, nullptr))
        return 2;
    // the second thread made its own and destroyed them when it ended
    return result != 0 || made != 2 * one || gone != 5 || obj.v != 8;
}
