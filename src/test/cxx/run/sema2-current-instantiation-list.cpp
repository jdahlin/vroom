/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/3, [dcl.init.aggr]: a list-initialization of the current
   instantiation is made in each specialization, its omitted elements from
   that specialization's default member initializers */
struct Tag {
    static constexpr int size = 7;
};

template <class T> struct B {
    int m = 0;
    int n = static_cast<int>(sizeof(T));
    int k = n + 1;

    static int empty()
    {
        B b{};
        return b.n + B{}.k;
    }
    static int given()
    {
        B b = {1};
        B c{2, 3};
        return b.m + b.n + c.n + c.k;
    }
    static int designated()
    {
        return B{.n = 9}.k + B{.m = 1}.m;
    }
    static B made()
    {
        return {};
    }
    static int many()
    {
        B all[2] = {};
        auto one = B{5};
        static_assert(sizeof(B{}) == 3 * sizeof(int));
        return all[1].k + one.m + static_cast<int>(sizeof(decltype(B{})));
    }
    static constexpr int folded()
    {
        constexpr B b{};
        static_assert(b.k == static_cast<int>(sizeof(T)) + 1);
        return B{}.k;
    }
};

template <class T> struct B<T *> {
    int n = T::size;

    static int empty()
    {
        return B{}.n;
    }
};

int main()
{
    if (B<int>::empty() != 4 + 5 || B<char>::empty() != 1 + 2)
        return 1;
    if (B<int>::given() != 1 + 4 + 3 + 4)
        return 2;
    if (B<int>::designated() != 11 || B<short>::made().k != 3)
        return 3;
    if (B<int>::many() != 5 + 5 + 3 * static_cast<int>(sizeof(int)))
        return 4;
    if (B<double>::folded() != 9 || B<Tag *>::empty() != 7)
        return 5;
    return 0;
}
