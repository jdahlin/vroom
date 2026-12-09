// [basic.stc.thread]: each thread destroys its own array, last element first
/* cxx-run-vflags: -fvir-cxx=only */
namespace std
{
template <class E> class initializer_list
{
    const E *first;
    unsigned long count;

  public:
    const E *begin() const { return first; }
};
} // namespace std
extern "C" {
typedef unsigned long pthread_t;
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
}
static int destroyed, order;
struct A {
    int index;
    A() : index(next++) {}
    A(int i) : index(i) {}
    ~A()
    {
        destroyed++;
        order = order * 10 + index;
    }
    static thread_local int next;
};
thread_local int A::next = 1;
thread_local A xs[2];

static void *use(void *)
{
    return reinterpret_cast<void *>(static_cast<long>(xs[1].index));
}

/* the backing array of a thread_local initializer_list */
static void *listed(void *)
{
    static thread_local std::initializer_list<A> l = {A(3), A(4)};
    return reinterpret_cast<void *>(static_cast<long>(l.begin()[1].index));
}

static bool run(void *(*f)(void *), long last, int expected)
{
    destroyed = order = 0;
    pthread_t t;
    void *made = nullptr;
    if (pthread_create(&t, nullptr, f, nullptr) || pthread_join(t, &made))
        return false;
    return made == reinterpret_cast<void *>(last) && destroyed == 2 &&
           order == expected;
}

int main()
{
    if (!run(use, 2, 21))
        return 1;
    if (!run(listed, 4, 43))
        return 2;
    return 0;
}
