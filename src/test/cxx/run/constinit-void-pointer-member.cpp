// [dcl.constinit]/2, [conv.ptr]/2: constant initialization of a class with a
// cv void* (or _Atomic(cv void*)) member by a constexpr constructor from the
// address of a typed static object or a constexpr const void* holding it.
struct Holder {
    const void *ptr;
    constexpr explicit Holder(const void *p) : ptr(p) {}
};

struct AtomicHolder {
    _Atomic(const void *) ptr;
    constexpr explicit AtomicHolder(const void *p) : ptr(p) {}
};

struct Sentinel {
    static const int kSentinel;
    static constexpr const void *const kInvalid =
        static_cast<const void *>(&kSentinel);
};

const int Sentinel::kSentinel = 42;

struct Box {
    int a;
    int b;
};

static Box box = {10, 20};

constinit Holder h1(&Sentinel::kSentinel);
constinit Holder h2(Sentinel::kInvalid);
constinit AtomicHolder a1(Sentinel::kInvalid);
constinit Holder h3(&box.b);

int main()
{
    if (h1.ptr != &Sentinel::kSentinel)
        return 1;
    if (h2.ptr != &Sentinel::kSentinel)
        return 2;
    if (__c11_atomic_load(&a1.ptr, __ATOMIC_RELAXED) != &Sentinel::kSentinel)
        return 3;
    if (*static_cast<const int *>(h2.ptr) != 42)
        return 4;
    if (h3.ptr != &box.b || *static_cast<const int *>(h3.ptr) != 20)
        return 5;
    return 0;
}
