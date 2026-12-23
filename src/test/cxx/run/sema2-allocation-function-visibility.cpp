//% flags -fsema2 -fvisibility=hidden
/* cxx-run-requires: os!=windows */
/* (COFF has no visibility) */
/* [replacement.functions]/2, [impl.clang]: the implicitly declared global
   allocation functions are of default visibility; the ones with
   std::nothrow_t, which <new> alone declares, and every placement form are
   hidden as other functions are: an integer or an enumeration after the
   size makes no replaceable signature, nor does another nothrow_t */
using Size = decltype(sizeof(0));
enum Tag { tag };
namespace std
{
enum class align_val_t : Size {};
struct nothrow_t {
};
} // namespace std
namespace other
{
enum class align_val_t : Size {};
struct nothrow_t {
};
} // namespace other

int placed;

void *operator new(Size n) { return __builtin_malloc(n); }
void *operator new[](Size n) { return __builtin_malloc(n); }
void *operator new(Size n, std::align_val_t) { return __builtin_malloc(n); }
void operator delete(void *p) noexcept { __builtin_free(p); }
void operator delete(void *p, Size) noexcept { __builtin_free(p); }
void operator delete(void *p, std::align_val_t) noexcept { __builtin_free(p); }
void operator delete(void *p, Size, std::align_val_t) noexcept
{
    __builtin_free(p);
}

void *operator new(Size n, const std::nothrow_t &) { return __builtin_malloc(n); }
void operator delete(void *p, const std::nothrow_t &) noexcept
{
    __builtin_free(p);
}

void *operator new(Size n, int by)
{
    placed += by;
    return __builtin_malloc(n);
}
void *operator new(Size n, Size) { return __builtin_malloc(n); }
void *operator new(Size n, Tag)
{
    placed += 10;
    return __builtin_malloc(n);
}
void *operator new(Size n, other::align_val_t) { return __builtin_malloc(n); }
void *operator new(Size n, const other::nothrow_t &)
{
    return __builtin_malloc(n);
}
void *operator new(Size n, std::nothrow_t &) { return __builtin_malloc(n); }
void *operator new(Size n, std::align_val_t, int) { return __builtin_malloc(n); }
void operator delete(void *p, std::align_val_t, Size) noexcept
{
    __builtin_free(p);
}

int main()
{
    int *a = new (3) int(1);
    int *b = new (tag) int(2);
    int *c = new int(4);
    int sum = *a + *b + *c + placed;
    delete a;
    delete b;
    delete c;
    return sum - 20;
}
