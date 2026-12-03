/* [temp.static]/1: a static data member of a member class of a class
   template, defined outside the class template (X<T>::Y::m), with and
   without an initializer (LLVM's MockAnalysisHandleBase<...>::Analysis::Key) */
struct Key {
    int x;
};
template <typename T, typename... Ex> struct Base {
    struct Analysis {
        static Key K;
        static int n;
    };
    struct Other {
        static int m;
    };
};
template <typename T, typename... Ex> Key Base<T, Ex...>::Analysis::K;
template <typename T, typename... Ex> int Base<T, Ex...>::Analysis::n = 5;
template <typename T, typename... Ex> int Base<T, Ex...>::Other::m = 3;
int main()
{
    if (Base<int>::Analysis::K.x != 0)
        return 1;
    if (Base<int>::Analysis::n != 5 || Base<char, int>::Other::m != 3)
        return 2;
    Base<int>::Analysis::n = 6;
    if (Base<char>::Analysis::n != 5 || Base<int>::Analysis::n != 6)
        return 3;
    if (&Base<int>::Analysis::K == &Base<char>::Analysis::K)
        return 4;
    return 0;
}
