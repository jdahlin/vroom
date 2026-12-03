// [temp.deduct]/8, [ext:clang] __builtin_invoke: an enumeration is not
// callable, so __builtin_invoke of one in a return type's decltype is a
// substitution failure that removes the candidate (libc++'s
// async(F&&, Args&&...) beside async(launch, F&&, Args&&...): std::async
// with std::launch::deferred, LLVM's ThreadPool).

enum class launch { async_ = 1, deferred = 2 };

template <class T> T &&declval();

template <class F, class... A>
auto run(F &&f, A &&...a) -> decltype(__builtin_invoke(declval<F>(), declval<A>()...))
{
    return __builtin_invoke(f, a...);
}

template <class F, class... A>
auto run(launch policy, F &&f, A &&...a) -> decltype(__builtin_invoke(declval<F>(), declval<A>()...))
{
    if (policy == launch::deferred)
        return __builtin_invoke(f, a...) + 100;
    return __builtin_invoke(f, a...);
}

int twice(int x) { return 2 * x; }

int main()
{
    if (run(twice, 4) != 8)
        return 1;
    if (run(launch::deferred, twice, 4) != 108)
        return 2;
    if (run(launch::deferred, [] { return 3; }) != 103)
        return 3;
    return 0;
}
