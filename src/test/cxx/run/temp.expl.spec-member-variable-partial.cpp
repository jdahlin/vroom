// [temp.expl.spec]/16, [temp.class.spec.mfunc]/2: a member variable
// template partially specialized for one specialization of its class
// template; the other specializations keep the primary.
template <class T>
struct A {
    template <class U>
    static constexpr int x = 1;
};
template <>
template <class U>
constexpr int A<long>::x<U *> = 2;
template <>
template <class U>
constexpr int A<long>::x<U &> = 3;

static_assert(A<long>::x<int> == 1);
static_assert(A<long>::x<int *> == 2);
static_assert(A<short>::x<int *> == 1);

int main()
{
    int r = A<long>::x<int *> * 10 + A<long>::x<int &> + A<int>::x<int *> * 100;
    if (r != 123)
        return 1;
    return 0;
}
