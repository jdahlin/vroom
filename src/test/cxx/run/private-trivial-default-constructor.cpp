/* A trivial default constructor declared = default and not public performs
   nothing and has no symbol, as clang (cxx-run compares -O0's symbols):
   vcc made an entity for its access, then emitted and called _ZN1OC2Ev. */
extern "C" int printf(const char *, ...);

struct F;
class O {
    friend struct F;
    O() = default;

public:
    int x;
    static O make()
    {
        return O();
    }
};

struct Holder {
    O inner = O::make();
    int y = 3;
};

struct F {
    static int get()
    {
        O o;
        o.x = 4;
        O array[3];
        array[2].x = 5;
        O zero{};
        O *made = new O();
        int sum = o.x + array[2].x + zero.x + made->x;
        delete made;
        return sum;
    }
};

struct Base {
protected:
    Base() = default;

public:
    int b;
};

struct Derived : Base {
    Derived() : Base()
    {
    }
};

int main()
{
    Holder h;
    Derived d;
    printf("%d %d %d %d\n", F::get(), O::make().x, h.inner.x + h.y, d.b);
    return 0;
}
