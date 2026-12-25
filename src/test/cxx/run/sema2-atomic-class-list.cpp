/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.init.list]/3.2: an _Atomic(class) is initialized by a list of one
   object of the class or of one derived from it */
namespace case1
{
struct X{int a,b;};_Atomic(X) g={X{3,4}};
int run()
{
    return 0;
}

}
namespace case2
{
struct X{int a,b;};struct Y:X{};Y y;_Atomic(X) g={y};
int run()
{
    return 0;
}

}
namespace case3
{
struct X{int a,b;};X x{1,2};_Atomic(X) g{x};
int run()
{
    return 0;
}

}
namespace case4
{
struct X{int a,b;};struct S{_Atomic(X) g;int k;};S s{X{3,4},5};S t{{X{3,4}},5};
int run(){return t.k;}
}
namespace case5
{
struct X{int a,b;};struct S{_Atomic(X) g{X{1,2}};S():g{X{2,2}}{}};S s;
int run()
{
    return 0;
}

}
namespace case6
{
struct X{int a,b;};_Atomic(X)* f(){return new _Atomic(X){X{1,2}};}
int run(){f();return 0;}
}
namespace case7
{
struct X{int a,b;};template<class T>struct Z{_Atomic(T) g={T{3,4}};};
int run(){Z<X> z;return 0;}
}
int main()
{
    if (case1::run() != 0)
        return 1;
    if (case2::run() != 0)
        return 2;
    if (case3::run() != 0)
        return 3;
    if (case4::run() != 5)
        return 4;
    if (case5::run() != 0)
        return 5;
    if (case6::run() != 0)
        return 6;
    if (case7::run() != 0)
        return 7;
}
