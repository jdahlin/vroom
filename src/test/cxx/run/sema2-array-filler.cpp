/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.init.aggr]/5: the elements past the initializers, of default member
   initializers, addresses among them */
namespace case1
{
struct S{const char*p;int k;};static S a[2000]={{"x",1}};
int run(){return a[1999].k+a[0].k;}
}
namespace case2
{
struct S{const char*p="y";int k=2;};S a[2000]={{"x",1}};
int run(){return a[1999].k+a[0].k+*a[7].p-'y';}
}
namespace case3
{
struct S{const char*p="y";int k=2;};S a[20][30]={{{"x",1}}};
int run(){return a[19][29].k+a[0][0].k+*a[7][3].p-'y'+*a[0][29].p-'y';}
}
int main()
{
    if (case1::run() != 1)
        return 1;
    if (case2::run() != 3)
        return 2;
    if (case3::run() != 3)
        return 3;
}
