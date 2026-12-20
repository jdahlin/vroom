/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.typedef]: typedef-names sema2 analyses */
typedef int I;
I i;
typedef I J, K;
typedef int I;              /* /3: the same type again */
typedef unsigned long size;
size s;
struct S {
    typedef S Self;         /* a member typedef */
    typedef int M;
    M m;
};
typedef struct S S;         /* /3: the class's own name */
S x;
typedef struct T {
    int t;
} T;
namespace N {
typedef I L;
L l;
}
int main()
{
    return 0;
}
