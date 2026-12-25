/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/3, [dcl.fct.default]/9: a lambda in a default member initializer
   or a default argument of a class in a template (a local class, one nested in
   it, a member of a class template, a class in a generic lambda) is one
   closure type, of the class or function it is written in, whoever makes an
   object or calls.  An object or a call in the template's body does not make
   it again as the body's own. */
namespace case1
{
template<class T>int f(T t){struct L{T q{2};int z=[this](auto w){return q+w;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case2
{
template<class T>int f(T t){struct L{T q{2};int z=[this](int w){return q+w;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case3
{
template<class T>int f(T t){struct L{T q{2};int z=[](auto w){return sizeof(T)+w;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case4
{
template<class T>int f(T t){struct L{T q{2};int z=[&](auto w){return q+w;}(1);int y=[*this](auto w){return q+w;}(2);};return L{}.z*10+L{}.y;} int run(){return f(1);}
}
namespace case5
{
template<class T>int f(T t){struct L{T q{2};int g(int d=[](auto w){return sizeof(T)+w;}(1)){return d;}};return L{}.g();} int run(){return f(1);}
}
namespace case6
{
template<class T>int f(T t){struct L{T q{2};int g(){return [this](auto w){return q+w;}(1);}};return L{}.g();} int run(){return f(1);}
}
namespace case7
{
template<class T>int f(T t){struct L{T q{2};int z;L():z([this](auto w){return q+w;}(1)){}};return L{}.z;} int run(){return f(1);}
}
namespace case8
{
template<class T>int f(T t){struct L{T q{2};struct M{T r{3};int z=[this](auto w){return r+w;}(1);};M m;};return L{}.m.z;} int run(){return f(1);}
}
namespace case9
{
int f(){struct L{int q{2};int z=[this](auto w){return q+w;}(1);};return L{}.z;} int run(){return f();}
}
namespace case10
{
template<class T>struct A{int f(){struct L{T q{2};int z=[this](auto w){return q+w;}(1);};return L{}.z;}}; int run(){return A<int>{}.f();}
}
namespace case11
{
template<class T>struct A{template<class U>int f(U u){struct L{T q{2};U p{3};int z=[this](auto w){return q+p+w+sizeof(U);}(1);};return L{}.z;}}; int run(){return A<int>{}.f('a');}
}
namespace case12
{
int run(){auto g=[](auto t){struct L{decltype(t) q{2};int z=[this](auto w){return q+w;}(1);};return L{}.z;};return g(1);}
}
namespace case13
{
template<class T>int f(T t){struct L{T q{2};int z=[this](auto w){return [this,w](auto x){return q+w+x;}(1);}(1);};return L{}.z;} int run(){return f(1)*10+f('\1');}
}
namespace case14
{
template<class T>struct A{T a{4};friend int s(A x){struct L{T q{2};int z=[this](auto w){return q+w+A{}.a;}(1);};return L{}.z;}}; int run(){return s(A<int>{});}
}
namespace case15
{
template<class T>int f(T t){struct L{T q{2};static int h(T x){return x*2;}int g(int d=[](auto w){return h(w)+sizeof(T);}(3)){return d;}static int k(int d=[](auto w){return h(w);}(4)){return d;}int z=[](auto w){return h(w);}(5);};return L{}.g()*10+L::k()+L{}.z;} int run(){return f(1);}
}
namespace case16
{
template<class T>struct A{T a{4};int f(){struct L{T q{2};int z=[this](auto w){return q+w+A{}.a;}(1);int g(int d=[](auto w){return A{}.a+w;}(3)){return d;}};return L{}.z*10+L{}.g();}}; int run(){return A<int>{}.f();}
}
namespace case17
{
template<class T>int f(T t){struct L{T q{2};int z=[this](auto w)->int{return 3;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case18
{
template<class T>int f(T t){struct L{T q{2};int z=[this](auto w){return 3;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case19
{
template<class T>int f(T t){struct L{T q{2};int z=[this](auto w)->int{return q;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case20
{
template<class T>int f(T t){struct L{T q{2};int z=[this](auto w)->int{return this->q;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case21
{
template<class T>int f(T t){struct L{T q{2};int z=[p=this](auto w)->int{return p->q;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case22
{
template<class T>int f(T t){struct L{T q{2};int z=[p=5](auto w)->int{return p;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case23
{
template<class T>int f(T t){struct L{int z=[](auto w)->int{return 3;}(1);int y=[](auto w)->int{return 3;}(1);};return L{}.z;} int run(){return f(1);}
}
namespace case24
{
template<class T>int f(T t){struct L{static int h(T x){return x*2;}int z=[](auto w){return h(w);}(5);};return L{}.z;} int run(){return f(1);}
}
namespace case25
{
template<class T>int f(T t){struct L{static int h(T x){return x*2;}int g(int d=[](auto w){return h(w);}(3)){return d;}};return L{}.g();} int run(){return f(1);}
}
namespace case26
{
template<class T>int f(T t){struct L{static int h(T x){return x*2;}int g(){return [](auto w){return h(w);}(3);}};return L{}.g();} int run(){return f(1);}
}
namespace case27
{
template<class T>int f(T t){struct L{static int h(T x){return x*2;}int g(){return h(3);}};return L{}.g();} int run(){return f(1);}
}
namespace case28
{
template<class T>int f(T t){struct L{static int h(int x){return x*2;}int g(){return [](auto w){return h(3);}(3);}};return L{}.g();} int run(){return f(1);}
}
namespace case29
{
template<class T>struct A{struct L{static int h(T x){return x*2;}int g(){return [](auto w){return h(w);}(3);}};}; int run(){return A<int>::L{}.g();}
}
namespace case30
{
template<class T>int f(T t){struct L{static int h(T x){return x*2;}static int k(int d=[](auto w){return h(w);}(4)){return d;}};return L::k();} int run(){return f(1);}
}
namespace case31
{
template<class T>int f(T t){struct L{static int h(T x){return x*2;}int g(int d=[](auto w){return h(w)+sizeof(T);}(3)){return d;}};return L{}.g();} int run(){return f(1);}
}
namespace case32
{
template<class T>int f(T t){struct L{static int k(int d=3){return d;}};return L::k();} int run(){return f(1);}
}
namespace case33
{
template<class T>int f(T t){struct L{static int h(T x){return x*2;}int g(int d=h(4)){return d;}};return L{}.g();} int run(){return f(1);}
}
namespace case34
{
template<class T>int f(T t){struct L{static int h(T x){return x*2;}static int k(int d=[](int w){return h(w);}(4)){return d;}};return L::k();} int run(){return f(1);}
}
namespace case35
{
template<class T>struct A{static int h(T x){return x*2;}static int k(int d=[](auto w){return h(w);}(4)){return d;}int f(){return k();}static int g(){return A::k();}}; int run(){return A<int>{}.f()+A<int>::g();}
}
namespace case36
{
template<class T>struct A{T h(T x){return x*2;}int k(int d=[](auto w){return w+sizeof(T);}(4)){return d;}int f(){return k()+this->k();}}; int run(){return A<int>{}.f();}
}
namespace case37
{
template<class T>int f(T t){struct L{L(int d=[](auto w){return w+sizeof(T);}(4)):v(d){}int v;};L a;L b{};return a.v+b.v+L().v;} int run(){return f(1);}
}
namespace case38
{
template<class T>int f(T t){struct L{static int k(int d=[](auto w){return w+sizeof(T);}(4)){return d;}};return L::k();} int run(){return f(1);}
}
/* one static variable, of the one operator() */
template <class T> struct Counted {
    int n = [](auto by) { static int all; return all += by; }(1);
    static int next(int n = [](auto by) { static int all; return all += by; }(1))
    {
        return n;
    }
    static int both()
    {
        return Counted{}.n * 1000 + Counted{}.n * 100 + next() * 10 + next();
    }
};
int main()
{
    if (case1::run() != 3)
        return 1;
    if (case2::run() != 3)
        return 2;
    if (case3::run() != 5)
        return 3;
    if (case4::run() != 34)
        return 4;
    if (case5::run() != 5)
        return 5;
    if (case6::run() != 3)
        return 6;
    if (case7::run() != 3)
        return 7;
    if (case8::run() != 4)
        return 8;
    if (case9::run() != 3)
        return 9;
    if (case10::run() != 3)
        return 10;
    if (case11::run() != 7)
        return 11;
    if (case12::run() != 3)
        return 12;
    if (case13::run() != 44)
        return 13;
    if (case14::run() != 7)
        return 14;
    if (case15::run() != 118)
        return 15;
    if (case16::run() != 77)
        return 16;
    if (case17::run() != 3)
        return 17;
    if (case18::run() != 3)
        return 18;
    if (case19::run() != 2)
        return 19;
    if (case20::run() != 2)
        return 20;
    if (case21::run() != 2)
        return 21;
    if (case22::run() != 5)
        return 22;
    if (case23::run() != 3)
        return 23;
    if (case24::run() != 10)
        return 24;
    if (case25::run() != 6)
        return 25;
    if (case26::run() != 6)
        return 26;
    if (case27::run() != 6)
        return 27;
    if (case28::run() != 6)
        return 28;
    if (case29::run() != 6)
        return 29;
    if (case30::run() != 8)
        return 30;
    if (case31::run() != 10)
        return 31;
    if (case32::run() != 3)
        return 32;
    if (case33::run() != 8)
        return 33;
    if (case34::run() != 8)
        return 34;
    if (case35::run() != 16)
        return 35;
    if (case36::run() != 16)
        return 36;
    if (case37::run() != 24)
        return 37;
    if (case38::run() != 8)
        return 38;
    if (Counted<int>::both() != 1212 || Counted<int>{}.n != 3)
        return 39;
    if (Counted<int>::next() != 3)
        return 39;
}
