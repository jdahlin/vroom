/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* clang's attributes that name declarations or mark coroutine types */
#define GUARDED(x) __attribute__((guarded_by(x)))
struct __attribute__((capability("mutex"))) Mutex {
    Mutex *get();
};

struct Later {
    int a GUARDED(lock);
    int b GUARDED(this->lock);
    int c GUARDED(lock.get());
    int d GUARDED(missing);
    Mutex lock;
};

void holds(Mutex *m, int *p __attribute__((guarded_by(m))));
void lacks(int *p __attribute__((guarded_by(absent))));

template <typename T> struct [[clang::coro_return_type]] Task {
    struct promise_type {
        Task get_return_object() { return {}; }
    };
};
Task<int> plain() { return {}; }
[[clang::coro_wrapper]] Task<int> wrapped() { return {}; }
Task<int> declared();
template <typename T> Task<T> made() { return {}; }
void use()
{
    made<char>();
    auto bad = []() -> Task<int> { return {}; };
    auto good = []() __attribute__((coro_wrapper)) -> Task<int> { return {}; };
}
