/* cxx-run-flags: -std=c++11 */
/* [except.terminate], [except.spec]/2: before C++17 noexcept is no part of the type: a call in an inlined function
   whose noexcept-specifier is true, inside a function that can throw, goes to the terminate pad (libstdc++'s
   new_allocator::construct and destroy, called by _Sp_counted_ptr_inplace) */
struct Base {
    virtual ~Base() {}
};
struct Noisy {
    int v;
    Noisy(int x) noexcept : v(x) { note(); }
    ~Noisy() noexcept { note(); }
    static int count;
    static void note() { count++; }
};
int Noisy::count;
struct Alloc {
    template <class U, class... Args>
    __attribute__((always_inline)) void construct(U *p, Args &&...args) noexcept(__is_nothrow_constructible(U, Args...))
    {
        Noisy::note();
        ::new (static_cast<void *>(p)) U(args...);
    }
    template <class U> __attribute__((always_inline)) void destroy(U *p) noexcept(__is_nothrow_destructible(U)) { Noisy::note(); p->~U(); }
};
inline void *operator new(__SIZE_TYPE__, void *p) noexcept { return p; }
struct Holder final : Base {
    alignas(Noisy) char storage[sizeof(Noisy)];
    template <class... Args> Holder(Alloc a, Args &&...args)
    {
        a.construct(reinterpret_cast<Noisy *>(storage), args...);
    }
    void release(Alloc a) noexcept { a.destroy(reinterpret_cast<Noisy *>(storage)); }
    ~Holder() noexcept {}
};
int main()
{
    Holder h{Alloc(), 5};
    h.release(Alloc());
    return Noisy::count == 4 ? 0 : 1;
}
