//% flags -std=c++14
/* [over.match.copy]/1.2 before C++17: in the direct-initialization of a class
   object, the parameter of its copy or move constructor is initialized by the
   explicit conversion functions too; [class.copy.elision]/1 makes the result
   the object */
extern "C" int printf(const char *, ...);

struct Pair {
    int first, second;
    Pair(int a, int b) : first(a), second(b)
    {
    }
    Pair(const Pair &) = default;
    Pair(Pair &&) = default;
};
struct Explicit {
    explicit operator Pair()
    {
        return Pair(1, 2);
    }
};
struct Any {
    template <class T> explicit operator T()
    {
        return T(3, 4);
    }
};
struct Bananas {
    template <class T> operator T() &&;
    template <class T, class = void> explicit operator T() && = delete;
};
/* an aggregate, whose first element nothing converts to */
struct Plain {
    int value;
};
struct ToPlain {
    operator Plain() const
    {
        return Plain{5};
    }
};
struct Holder {
    Pair pair;
    explicit Holder(Explicit from) : pair(from)
    {
    }
};

static_assert(__is_constructible(Pair, Explicit), "");
static_assert(!__is_convertible(Explicit, Pair), "");
static_assert(__is_constructible(Pair, Any), "");
static_assert(!__is_constructible(Pair, Bananas), "");
static_assert(__is_constructible(Plain, ToPlain), "");

int main()
{
    Explicit from;
    Any any;
    Pair a(from);
    Pair b = static_cast<Pair>(any);
    Pair c{from};
    ToPlain plain;
    Plain d(plain);
    Plain e = static_cast<Plain>(ToPlain());
    printf("%d %d, %d %d, %d %d\n", a.first, a.second, b.first, b.second,
           c.first, c.second);
    printf("%d, %d, %d\n", Holder(from).pair.second, d.value, e.value);
}
