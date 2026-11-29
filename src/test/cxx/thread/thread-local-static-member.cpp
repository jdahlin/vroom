// [dcl.stc]/3, [basic.stc.thread]: a thread_local static data member is one
// object per thread.
extern "C" {
typedef unsigned long pthread_t;
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
}
struct Setup {
    constexpr Setup() = default;
    int v = 40;
};
struct Trap {
    static thread_local bool is_active_;
    static thread_local int count_;
    static inline thread_local int inline_ = 5;
    static constinit thread_local Setup setup_;
    static __thread int gnu_;
};
thread_local bool Trap::is_active_ = false;
thread_local int Trap::count_ = 10;
constinit thread_local Setup Trap::setup_;
__thread int Trap::gnu_;
template <class T> struct Per {
    static thread_local T value;
};
template <class T> thread_local T Per<T>::value = 3;
static int step() {
    Trap::is_active_ = !Trap::is_active_;
    return ++Trap::count_ + ++Trap::inline_ + ++Trap::setup_.v + ++Trap::gnu_ +
           ++Per<int>::value + int(Trap::is_active_);
}
static void *run(void *out) {
    *static_cast<int *>(out) = step();
    return nullptr;
}
int main() {
    const int first = 11 + 6 + 41 + 1 + 4 + 1;
    if (step() != first || step() != first + 4)
        return 1;
    int other = 0;
    pthread_t t;
    if (pthread_create(&t, nullptr, run, &other) || pthread_join(t, nullptr))
        return 2;
    return other != first || Trap::count_ != 12 || !(Per<int>::value == 5);
}
