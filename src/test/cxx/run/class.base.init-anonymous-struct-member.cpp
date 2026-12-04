/* [class.base.init]/2: a mem-initializer-id naming a member of an anonymous
   struct (clang extension) or union. */
struct E {
    struct {
        int a;
        int b;
    };
    union {
        int c;
        float d;
    };
    E() : a(40), b(2), c(5) {}
    int get() { return a + b + c; }
};
int main()
{
    E e;
    return e.get() - 47;
}
