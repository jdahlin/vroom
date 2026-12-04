// [dcl.init.ref]/5.1.2: a function reference bound to the function lvalue a
// class's conversion function yields (LLVM's mapped_iterator::getFunction
// returns its Callable<int (&)(int)> as a const FuncTy &)
using Fn = int(int);

static int plus1(int x) { return x + 1; }
static int twice(int x) { return 2 * x; }

struct holder {
    Fn *p;
    operator Fn &() const { return *p; }
};

template <typename T> struct callable {
    T *f;
    operator T const &() const { return *f; }
};

template <typename F> struct iterator {
    callable<F> f;
    F const &get() const { return f; }
};

static Fn &get(const holder &h) { return h; }

int main()
{
    holder h{plus1};
    if (get(h)(41) != 42)
        return 1;
    Fn &r = h;
    if (r(1) != 2)
        return 2;
    iterator<Fn> it{{twice}};
    if (it.get()(21) != 42)
        return 3;
    return 0;
}
