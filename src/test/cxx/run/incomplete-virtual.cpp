/* cxx-run-units: incomplete-virtual-other.cpp */
// [class.virtual], [temp.explicit]: a virtual function that takes and returns
// a class not complete here has its place in a virtual table made here; on
// WebAssembly its type is not known, and it is a function all the same.
extern "C" int printf(const char *, ...);
template <class T> struct Held {
    T value;
    Held(int);
    Held(const Held &);
};
template <class T> struct Maker {
    virtual Held<T> make(Held<T>);
    virtual int plain() { return 1; }
};
extern template struct Maker<int>;
struct Derived : Maker<int> {
    virtual int key();
};
int Derived::key()
{
    return 2;
}
int through(Maker<int> &);
int main()
{
    Derived d;
    printf("%d %d %d\n", d.key(), d.plain(), through(d));
}
