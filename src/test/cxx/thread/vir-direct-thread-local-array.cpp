// [basic.stc.thread]: each thread destroys its own array, last element first
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" {
typedef unsigned long pthread_t;
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
}
static int bad;
struct A {
    A *self;
    A() : self(this) {}
    ~A()
    {
        if (self != this)
            bad = 1;
        self = nullptr;
    }
};
thread_local A xs[2];

static void *use(void *)
{
    return xs[0].self;
}

int main()
{
    pthread_t t;
    void *made = nullptr;
    if (pthread_create(&t, nullptr, use, nullptr) || pthread_join(t, &made))
        return 2;
    return bad || !made || !xs[1].self;
}
