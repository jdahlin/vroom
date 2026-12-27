// [expr.prim.lambda.closure]/2: a lambda in the initializer of a static
// data member of a class template's member class (WebKit's Variant)
template <class T> struct outer {
    struct inner {
        static constexpr int size = [] { return static_cast<int>(sizeof(T)); }();
        char bytes[size];
    };
    static constexpr int own = [] { return static_cast<int>(sizeof(T)) + 1; }();
    inner i;
};

int main()
{
    outer<int> a;
    outer<char> b;
    return sizeof(a) + sizeof(b) + outer<short>::inner::size + outer<char>::own - 9;
}
