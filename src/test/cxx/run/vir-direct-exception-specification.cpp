/* cxx-run-requires: os!=windows */
/* (the MSVC ABI has no dynamic exception specification filters and no std::set_unexpected) */
/* cxx-run-flags: -fexceptions -std=c++14 */
/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-symbols-differ: clang calls __clang_call_terminate for the filter's cleanups and names its exception tables */
/* a dynamic exception specification's filter: an allowed type passes, with
   the locals destroyed; another calls std::unexpected.  (The library throws:
   the direct lowering has no throw-expression yet.) */
extern "C" int printf(const char *, ...);
extern "C" int fflush(void *);
extern "C" [[noreturn]] void _Exit(int);

namespace std
{
class exception
{
  public:
    virtual ~exception() throw();
    virtual const char *what() const throw();
};
class bad_alloc : public exception
{
  public:
    ~bad_alloc() throw();
};
[[noreturn]] void __throw_bad_alloc();
[[noreturn]] void __throw_bad_cast();
using handler = void (*)();
handler set_unexpected(handler) throw();
handler set_terminate(handler) throw();
} // namespace std

struct Noisy {
    const char *name;
    ~Noisy()
    {
        printf("destroyed %s\n", name);
    }
};

static void raise(int which)
{
    if (which == 1)
        std::__throw_bad_alloc();
    std::__throw_bad_cast();
}

static void allows(int which) throw(std::bad_alloc)
{
    Noisy n{"allows"};
    raise(which);
}

static void bare(int which) throw(int, std::bad_alloc)
{
    raise(which);
}

static void none() throw()
{
    Noisy n{"none"};
    raise(2);
}

__attribute__((always_inline)) inline void
forced(int which) throw(std::bad_alloc)
{
    raise(which);
}

static void through(int which)
{
    forced(which);
}

static void replaced()
{
    printf("unexpected\n");
    std::__throw_bad_alloc();
}

static void attempt(void (*f)(int), int which)
{
    try {
        f(which);
    } catch (...) {
        printf("caught %d\n", which);
    }
}

static void stopped()
{
    printf("terminate\n");
    fflush(nullptr);
    _Exit(0);
}

int main()
{
    std::set_unexpected(replaced);
    attempt(allows, 1);
    attempt(allows, 2);
    attempt(bare, 1);
    attempt(bare, 2);
    attempt(through, 2);
    std::set_terminate(stopped);
    none();
}
