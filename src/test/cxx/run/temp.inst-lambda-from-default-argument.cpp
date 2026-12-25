/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.inst]/1, [expr.prim.lambda.closure]/1: a class template's static member
// initialized by a lambda, instantiated for a member function's default argument,
// is in the class template, not in the function
template <class... T> struct Variant {
    template <class A> Variant(A &&) : from(sizeof(A))
    {
    }
    struct Data {
        static constexpr unsigned long align = [] {
            unsigned long a = 1;
            ((a = alignof(T) > a ? alignof(T) : a), ...);
            return a;
        }();
        alignas(align) unsigned char bytes[(sizeof(T) + ...)];
    };
    Data data;
    unsigned long from;
};
struct Text {
    short s;
};
struct Document {
    unsigned long insert(const Variant<Text, int> &v = Text(),
                         int (*f)() = [] { return 2; })
    {
        return v.from + f();
    }
};

int main()
{
    static_assert(alignof(Variant<Text, int>::Data) == 4);
    return Document().insert() != 4;
}
