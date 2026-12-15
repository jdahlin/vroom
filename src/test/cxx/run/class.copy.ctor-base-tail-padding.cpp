// Base class with tail padding copied in a derived constructor's
// mem-initializer ([class.copy.ctor]/14): only data_size bytes may be copied
// so derived members placed in the base's tail padding are not clobbered.

/* the class layout of the two ABIs: Itanium's value, the Microsoft one's */
#ifdef _WIN32
#define ABI(itanium, microsoft) microsoft
#else
#define ABI(itanium, microsoft) itanium
#endif

using size_t = decltype(sizeof(0));
inline void *operator new(size_t, void *p) noexcept { return p; }

namespace {

void fill_bytes(unsigned char *p, unsigned char v, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        p[i] = v;
}

struct Base {
    long long a;
    unsigned char b;

    Base(long long x, unsigned char y) : a(x), b(y) {}
    Base(const Base &) = default;
    Base(Base &&) = default;
};

struct Derived : Base {
    unsigned char c;
    unsigned short d;

    template <typename... Args>
    explicit Derived(unsigned char c_val, unsigned short d_val, Args &&...args)
        : Base(static_cast<Args &&>(args)...), c(c_val), d(d_val)
    {
    }
};

static_assert(sizeof(Base) == 16);
static_assert(sizeof(Derived) == ABI(16, 24));

struct DerivedKeepTail : Base {
    unsigned char c;

    explicit DerivedKeepTail(const Base &src) : Base(src) {}
};

static_assert(sizeof(DerivedKeepTail) == ABI(16, 24));

Base make_base(long long x, unsigned char y) { return Base(x, y); }

} // namespace

int main()
{
    Base b1(0x1122334455667788LL, 0x42);
    Derived d1(0x99, 0xABCD, b1);
    if (d1.a != 0x1122334455667788LL || d1.b != 0x42 || d1.c != 0x99 ||
        d1.d != 0xABCD)
        return 1;

    Derived d2(0x77, 0x1234, make_base(0x0102030405060708LL, 0x55));
    if (d2.a != 0x0102030405060708LL || d2.b != 0x55 || d2.c != 0x77 ||
        d2.d != 0x1234)
        return 2;

    // Fill source Base's tail padding with 0xFF and target's DerivedKeepTail::c
    // with 0x5A; constructing Base(src) must not overwrite c.
    alignas(Base) unsigned char src_buf[sizeof(Base)];
    fill_bytes(src_buf, 0xFF, sizeof(src_buf));
    Base *src = ::new (src_buf) Base(0x123456789ABCDEF0LL, 0x33);

    alignas(DerivedKeepTail) unsigned char dst_buf[sizeof(DerivedKeepTail)];
    fill_bytes(dst_buf, 0x5A, sizeof(dst_buf));
    DerivedKeepTail *dst = ::new (dst_buf) DerivedKeepTail(*src);

    if (dst->a != 0x123456789ABCDEF0LL || dst->b != 0x33 || dst->c != 0x5A)
        return 3;

    return 0;
}
