/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.expl.spec]/15: static data members of class templates specialized for
   one class, with and without an initializer in the class */
namespace case1
{
template<class T>struct P{static const int a=1;};template<class T>const int P<T>::a;template<>const int P<char>::a;const int*p=&P<int>::a;
int run(){return P<char>::a+*p;}
}
namespace case2
{
template<class T>struct P{static inline int a=1;};template<>inline int P<char>::a=4;
int run(){return P<char>::a*10+P<int>::a;}
}
namespace case3
{
template<class T>struct P{static int a;};template<class T>int P<T>::a=3;template<>int P<char>::a=4;
int run(){return P<char>::a*10+P<int>::a;}
}
namespace case4
{
template<class T>struct P{static constexpr int a=1;};template<>constexpr int P<char>::a=4;
int run(){return P<char>::a*10+P<int>::a;}
}
int main()
{
    if (case1::run() != 2)
        return 1;
    if (case2::run() != 41)
        return 2;
    if (case3::run() != 43)
        return 3;
    if (case4::run() != 41)
        return 4;
}
