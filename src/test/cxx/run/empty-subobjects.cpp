/* [abi:class-types] II: an empty subobject that would share its address
   with another of its type moves (sizes as clang's for aarch64 Linux) */
struct E {};
struct F : E {};
struct A : E { E e; int x; };
struct B : E, F { int y; };
struct C { E e; F f; };
struct G : E { E a[3]; char c; };
struct H : F { E e; };

int main()
{
    int bad = 0;
#ifdef _WIN32 /* the Microsoft ABI (cl's sizes): an empty base does not move a member, two of one type still do */
    if (sizeof(A) != 8) bad |= 1;
    if (sizeof(B) != 8) bad |= 2;
    if (sizeof(C) != 2) bad |= 4;
    if (sizeof(G) != 4) bad |= 8;
    if (sizeof(H) != 1) bad |= 16;
#else
    if (sizeof(A) != 8) bad |= 1;
    if (sizeof(B) != 4) bad |= 2;
    if (sizeof(C) != 2) bad |= 4;
    if (sizeof(G) != 5) bad |= 8;
    if (sizeof(H) != 2) bad |= 16;
#endif
    A a;
    a.x = 3;
    G g;
    g.c = 4;
    return bad + a.x + g.c - 7;
}
