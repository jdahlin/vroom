// [class.access.base]/5, [class.protected]: a protected member function
// template named through its class (I::f<B>(v)) in a member of a derived
// class is called on *this: accessible because the object is of the
// using class's type.
struct I {
protected:
    template <typename B> void setData(typename B::Type v) { x = v; }
    int x = 0;
};

struct U : I {};

struct A : U {
    struct F {
        typedef int Type;
    };
    template <typename B> void setSub(typename B::Type v) { I::setData<B>(v); }
    void plain(int v) { I::setData<F>(v); }
    void run() { setSub<F>(3); }
    int get() const { return x; }
};

int main()
{
    A a;
    a.run();
    if (a.get() != 3)
        return 1;
    a.plain(5);
    if (a.get() != 5)
        return 2;
    return 0;
}
