/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep]/2: a member function template of another object called with
   `this` in a template waits for the specialization */
void *operator new(decltype(sizeof 0), void *p) noexcept
{
    return p;
}
template <class T> T &&forward(T &t)
{
    return static_cast<T &&>(t);
}

struct Thread {
    int value;
    Thread(void *p) : value(*static_cast<int *>(p))
    {
    }
};
template <class T> struct Array {
    alignas(T) char bytes[sizeof(T)];
    template <class... A> T *emplace(A &&...args)
    {
        return new (static_cast<void *>(bytes)) T(forward<A>(args)...);
    }
};
template <class W> struct Pool {
    W first;
    Array<Thread> threads;
    int start()
    {
        first = 7;
        return threads.emplace(this)->value;
    }
};

int main()
{
    Pool<int> pool;
    return pool.start() - 7;
}
