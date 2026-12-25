/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
// (the offsets are the Itanium ABI's)
// [abi:class-types]: each element of an array holds empty subobjects that a member at the same offset may not share
struct Tag{}; struct Other{}; struct Two:Tag,Other{}; 
struct Slots{Tag t[2000];}; struct Rows{Two r[3][1500];}; struct Cell{Tag a[1200]; char c;}; struct Grid{Cell g[1100];};
struct S:Slots{[[no_unique_address]]Tag x; int v;};
struct A:Rows{[[no_unique_address]]Other x; [[no_unique_address]]Tag y; char v;};
struct B:Grid{[[no_unique_address]]Tag y; char v;};
struct C{Tag t[5000]; [[no_unique_address]]Tag y; [[no_unique_address]]Other z; char v;};
struct D{[[no_unique_address]]Slots a; [[no_unique_address]]Slots b; [[no_unique_address]]Tag y; char v;};
union U{Tag t[3000]; [[no_unique_address]]Tag y; char v;};
struct E1{[[no_unique_address]]U u; [[no_unique_address]]Tag y; char v;};
struct F:Tag{Tag t[3000]; char v;};
struct G:Slots,Tag{char v;};
extern "C" int printf(const char*,...);
#define P(T,m) printf(#T " %zu %zu\n",sizeof(T),__builtin_offsetof(T,m));
int main()
{
    P(S, x)
    P(S, v)
    P(A, x)
    P(A, y)
    P(A, v)
    P(B, y)
    P(B, v)
    P(C, y)
    P(C, z)
    P(C, v)
    P(D, b)
    P(D, y)
    P(D, v)
    P(E1, y)
    P(E1, v)
    P(F, t)
    P(F, v)
    P(G, v)
}
