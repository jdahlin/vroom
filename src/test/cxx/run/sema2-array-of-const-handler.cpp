/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* [except.handle]/3, [abi:rtti-layout]: a handler of a reference or pointer to
   an array of const objects */
namespace case1
{

int run(){try{throw "abc";}catch(char const(&)[4]){return 1;}catch(const char*){return 2;}}
}
namespace case2
{

int run(){char a[4]="abc";try{throw &a;}catch(char const(*)[4]){return 1;}catch(char(*)[4]){return 2;}}
}
namespace case3
{

int run(){try{throw "abc";}catch(const char(*)[4]){return 1;}catch(const char*const&p){return p[1];}}
}
namespace case4
{
template<class T>int f(){try{throw 1;}catch(const T(&)[2]){return 1;}catch(const T&t){return t+1;}}
int run(){return f<int>();}
}
int main()
{
    if (case1::run() != 2)
        return 1;
    if (case2::run() != 1)
        return 2;
    if (case3::run() != 98)
        return 3;
    if (case4::run() != 2)
        return 4;
}
