/* cxx-run-flags: -std=c++20 */
/* [meta.unary.prop]/9: "Access checking is performed as if in a context
   unrelated to T": no class grants the trait access.  What the checked
   initialization needs analysed has its own class's access: a default member
   initializer, a constructor template's declaration and constraints */
struct Defaulted {
private:
    static constexpr int hidden = 1;

public:
    int x;
    int y = hidden;
};
static_assert(__is_constructible(Defaulted, int));

struct Templated {
private:
    static constexpr int hidden = 1;
    typedef int Hidden;

public:
    template <class U, Hidden = 0> constexpr Templated(U) noexcept(hidden == 1)
    {
    }
};
static_assert(__is_constructible(Templated, int));
static_assert(__is_nothrow_constructible(Templated, int));

struct Constrained {
private:
    static constexpr int hidden = 1;

public:
    template <class U>
    Constrained(U)
        requires(hidden == 1)
    {
    }
};
static_assert(__is_constructible(Constrained, int));
static_assert(__is_convertible(int, Constrained));

class Closed {
    Closed(int);
    Closed &operator=(int);

public:
    static bool inside() { return __is_constructible(Closed, int); }
};
static_assert(!__is_constructible(Closed, int));
static_assert(!__is_assignable(Closed &, int));
static_assert(!__is_assignable(const int &, int));

int main()
{
    Defaulted d{3};
    if (d.x != 3 || d.y != 1)
        return 1;
    if (Closed::inside())
        return 2;
    return 0;
}
