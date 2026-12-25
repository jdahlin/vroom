/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.friend], [temp.inst]/3: a friend function defined in a class template
   that the namespace has declared before: each specialization defines it, the
   template does not */
namespace case1
{
template<int M>struct R{friend int g(){return M;}};int g();
int run(){R<3> r;return g();}
}
namespace case2
{
inline int g();template<int M>struct R{friend int g(){return M;}};
int run(){R<4> r;return g();}
}
namespace case3
{
int g();template<int M>struct R{friend int g(){return M;}friend int k(R){return M+1;}};
int run(){R<4> r;return g()+k(r);}
}
namespace case4
{
int g(){return 1;}template<int M>struct R{friend int g(){return M;}};
int run(){return g();}
}
namespace case5
{
int g();template<int M>struct R{friend int g(){return M;}};int g(){return 7;}
int run(){return g();}
}
namespace case6
{
struct Q{friend int g();};template<int M>struct R{friend int g(){return M;}};int g();
int run(){R<4> r;return g();}
}
namespace case7
{
template<class T>int g(T);template<int M>struct R{template<class T>friend int g(T){return M;}};
int run(){R<4> r;return g(1);}
}
namespace case8
{
template<int M>struct R{friend int g(R){return M;}};
int run(){return g(R<4>{})+g(R<5>{});}
}
namespace case9
{
int g();template<int M>struct R{int v=M;friend int g(){R r;return r.v;}};R<6> r;
int run(){return g();}
}
namespace case10
{
int g(int=3);template<int M>struct R{friend int g(int a){return M+a;}};R<6> r;
int run(){return g();}
}
namespace case11
{
int g(int a);template<int M>struct R{friend int g(int b){static int s=M;return s+=b;}};R<6> r;
int run(){return g(1)+g(1);}
}
int main()
{
    if (case1::run() != 3)
        return 1;
    if (case2::run() != 4)
        return 2;
    if (case3::run() != 9)
        return 3;
    if (case4::run() != 1)
        return 4;
    if (case5::run() != 7)
        return 5;
    if (case6::run() != 4)
        return 6;
    if (case7::run() != 4)
        return 7;
    if (case8::run() != 9)
        return 8;
    if (case9::run() != 6)
        return 9;
    if (case10::run() != 9)
        return 10;
    if (case11::run() != 15)
        return 11;
}
