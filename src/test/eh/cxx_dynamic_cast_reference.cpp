// [expr.dynamic.cast]/8, /9: a dynamic_cast to a reference type, across and
// down a hierarchy with a virtual base; std::bad_cast where there is no
// object, its operand's temporaries and the locals destroyed on the way out.
// Built whole by vcc and by clang++.
extern "C" int printf(const char *, ...);

namespace std
{
class exception
{
  public:
    virtual ~exception();
    virtual const char *what() const noexcept;
};
class bad_cast : public exception
{
  public:
    /* (its first is the key function: its type_info is the library's) */
    virtual ~bad_cast();
    virtual const char *what() const noexcept;
};
} // namespace std

static int live = 0;
struct Guard {
    Guard() { live++; }
    ~Guard() { live--; }
};

struct V {
    virtual ~V() {}
    int v = 1;
};
struct L : virtual V {
    int l = 2;
};
struct R : virtual V {
    int r = 3;
};
struct D : L, R {
    int d = 4;
};

static_assert(!noexcept(dynamic_cast<D &>(*static_cast<V *>(nullptr))), "");

static int down(V &v)
{
    Guard g;
    return dynamic_cast<D &>(v).d;
}

int main()
{
    D x;
    V &v = x;
    L &l = x;
    const R &r = dynamic_cast<const R &>(v);
    R &across = dynamic_cast<R &>(l);
    D &&moved = dynamic_cast<D &&>(static_cast<V &&>(x));
    V &up = dynamic_cast<V &>(x);
    if (down(v) != 4 || r.r != 3 || across.r != 3 || moved.d != 4 || up.v != 1)
        return 1;
    L alone;
    int caught = 0;
    try {
        down(alone);
        return 2;
    } catch (std::bad_cast &) {
        caught++;
    }
    try {
        Guard g;
        R &none = dynamic_cast<R &>(alone);
        return none.r;
    } catch (const std::exception &) {
        caught++;
    }
    if (caught != 2 || live != 0)
        return 3;
    return 0;
}
