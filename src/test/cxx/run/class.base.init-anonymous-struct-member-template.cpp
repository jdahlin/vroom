/* [class.base.init]/2: a mem-initializer-id naming a member of an anonymous
   struct (clang extension) in a class template's constructor, used. */
template <class T> struct E {
    struct {
        T a;
        int b;
    };
    E() : a(40), b(2) {}
    int get() { return a + b; }
};
int main()
{
    E<int> e;
    return e.get() - 42;
}
