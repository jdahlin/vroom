/* cxx-run-flags: -std=c++20 -w -fmerge-all-constants */
/* vtest-expect exit=0
   -fmerge-all-constants: a const array or class object of automatic storage
   duration whose initializer folds is a read-only object of the program, so
   its address outlives the block (Chromium builds with it, and Blink's
   DefaultTracksTest keeps such a list).  Each other object is one of its own */
namespace std
{
template <class E> class initializer_list
{
    const E *first;
    unsigned long count;

  public:
    constexpr const E *begin() const { return first; }
    constexpr unsigned long size() const { return count; }
};
template <class R, class... A> struct coroutine_traits {
    using promise_type = typename R::promise_type;
};
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> {
    void *at = nullptr;
    void resume() const { __builtin_coro_resume(at); }
    void destroy() const { __builtin_coro_destroy(at); }
};
template <class P> struct coroutine_handle : coroutine_handle<> {
    static coroutine_handle from_address(void *p) noexcept
    {
        coroutine_handle h;
        h.at = p;
        return h;
    }
    static coroutine_handle from_promise(P &p) noexcept
    {
        return from_address(__builtin_coro_promise(&p, alignof(P), true));
    }
    P &promise() const
    {
        return *static_cast<P *>(__builtin_coro_promise(at, alignof(P), false));
    }
};
struct suspend_always {
    bool await_ready() const noexcept { return false; }
    void await_suspend(coroutine_handle<>) const noexcept {}
    void await_resume() const noexcept {}
};
struct suspend_never {
    bool await_ready() const noexcept { return true; }
    void await_suspend(coroutine_handle<>) const noexcept {}
    void await_resume() const noexcept {}
};
} // namespace std

struct Case {
    int id;
    std::initializer_list<const char *> tracks;
};
struct Pair {
    int a, b;
};
struct Mutable {
    mutable int a;
    int b;
};
int destroyed = 0;
struct Empty {
};
struct Destroyed {
    int a;
    ~Destroyed() { destroyed += a; }
};
struct Constructed {
    int a;
    constexpr Constructed(int a) : a(a) {}
};
extern "C" int strcmp(const char *, const char *);

template <class T> [[gnu::noinline]] const T *kept(const T *p)
{
    asm volatile("" : "+r"(p));
    return p;
}
[[gnu::noinline]] void overwrite()
{
    volatile char stack[2048];
    for (int i = 0; i < 2048; i++)
        stack[i] = 0x55;
}

/* what is merged */
[[gnu::noinline]] Case make_case() { return Case{1, {"audio", "video"}}; }
[[gnu::noinline]] const Pair *pair()
{
    const Pair local = {3, 4};
    return kept(&local);
}
[[gnu::noinline]] const int *numbers()
{
    const int local[3] = {5, 6, 7};
    return kept(local);
}
[[gnu::noinline]] const Constructed *constant()
{
    constexpr Constructed local(8);
    return kept(&local);
}
[[gnu::noinline]] const int *temporary()
{
    const int(&local)[2] = {9, 10};
    return kept(local);
}
template <int N> [[gnu::noinline]] const int *instantiated()
{
    alignas(64) const int local[2] = {N, N + 1};
    return kept(local);
}
/* (lowered twice, a complete object's and a base's) */
struct Twice {
    const int *held;
    [[gnu::noinline]] Twice()
    {
        const int local[2] = {11, 12};
        held = kept(local);
    }
};
struct Derived : virtual Twice {};

[[gnu::noinline]] bool empty()
{
    constexpr Empty local{};
    const Empty several[2] = {};
    return kept(&local) && kept(several);
}

/* what is not: each call has its own */
[[gnu::noinline]] int own(int depth, const int *outer, int runtime)
{
    const int local[2] = {runtime, 1};
    int plain[2] = {1, 2};
    const Mutable changes = {1, 2};
    changes.a += depth;
    plain[0] += depth;
    const int *const names[2] = {&local[1], plain};
    if (outer && outer == local)
        return -1000;
    if (*names[0] != 1 || *names[1] != 1 + depth || changes.a != 1 + depth)
        return -1000;
    if (depth == 2)
        return local[0];
    return own(depth + 1, kept(local), runtime + 1) + changes.a;
}
/* a temporary of a type that is not const, bound to a reference to const, may
   be written, and each is another's no more than a variable is */
[[gnu::noinline]] int written(int depth, const Pair *outer)
{
    const Pair &local = Pair{1, 2};
    if (outer == &local || local.a != 1)
        return -1000;
    const_cast<Pair &>(local).a = 3 + depth;
    if (depth < 2 && written(depth + 1, kept(&local)) < 0)
        return -1000;
    return local.a;
}
/* one with a destructor to call, though that does nothing */
struct Empties {
    int a;
    constexpr ~Empties() {}
};
[[gnu::noinline]] int emptied(int depth, const Empties *outer)
{
    const Empties local = {depth};
    const Empties same = {7};
    if (outer == &same)
        return -1000;
    if (depth < 2)
        return emptied(depth + 1, kept(&same));
    return local.a + same.a;
}
int destroys()
{
    {
        const Destroyed local = {5};
        const Destroyed several[2] = {{1}, {2}};
        kept(&local);
        kept(several);
    }
    return destroyed;
}

/* a merged one read in a closure, and across a suspension */
int captured()
{
    const int local[3] = {1, 2, 3};
    auto copy = [local](int i) { return local[i]; };
    auto reference = [&](int i) { return local[i]; };
    return copy(1) * 10 + reference(2);
}
struct Task {
    struct promise_type {
        int value = 0;
        Task get_return_object()
        {
            return {std::coroutine_handle<promise_type>::from_promise(*this)};
        }
        std::suspend_never initial_suspend() { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_value(int v) { value = v; }
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> handle;
};
Task suspended(int i)
{
    const int local[3] = {20, 21, 22};
    co_await std::suspend_always{};
    co_return local[i];
}
/* the function's result is an object of its own */
Pair result(bool first)
{
    const Pair local = {30, 31};
    return local;
}

int main()
{
    Case made = make_case();
    const Pair *p = pair();
    const int *n = numbers();
    const Constructed *c = constant();
    const int *t = temporary();
    const int *i = instantiated<13>();
    Twice twice;
    Derived derived;
    overwrite();
    if (made.tracks.size() != 2 || strcmp(made.tracks.begin()[1], "video"))
        return 1;
    if (p->a != 3 || p->b != 4 || n[2] != 7 || c->a != 8 || t[1] != 10)
        return 2;
    if (i[1] != 14 || (unsigned long)i % 64 || twice.held[1] != 12 ||
        derived.held[0] != 11)
        return 3;
    if (!empty())
        return 9;
    if (own(0, nullptr, 40) != 42 + 1 + 2)
        return 4;
    if (written(0, nullptr) != 3 || emptied(0, nullptr) != 9)
        return 10;
    if (destroys() != 8)
        return 5;
    if (captured() != 23)
        return 6;
    Task task = suspended(2);
    task.handle.resume();
    if (task.handle.promise().value != 22)
        return 7;
    task.handle.destroy();
    Pair own = result(true);
    own.a++;
    if (own.a != 31 || result(false).a != 30)
        return 8;
    return 0;
}
