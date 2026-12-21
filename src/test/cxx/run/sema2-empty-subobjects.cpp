/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* sema2: [abi:class-types]: no two empty subobjects of one type at one
   offset (review on #1514): an empty base moved past one of its type
   that a sibling base holds, also inside a non-empty base, members of an
   empty class after a base of it, arrays of them; sizes and offsets
   clang's */
struct E {};
struct E2 {};
struct B : E {};
struct D : E {};
struct C : B, D {};
struct Bi : E {
    int i;
};
struct C2 : Bi, D {};
struct M : E {
    E e;
};
struct N : E {
    int x;
    E e;
};
struct P {
    E e;
    int x;
};
struct Q : E {
    P p;
};
struct R : E {
    E a[3];
};
struct S : B {
    D d;
};
struct T : E, E2 {
    E2 e;
};
struct U : B, D, E2 {};

/* a class whose empty base was moved past its data (C2's D at 4, dsize
   4, sizeof 8): a class derived from it keeps all 8 bytes (review on
   #1514: sizeof(F) was 4), and reuses its tail padding from past the
   moved D (G's g at 5, as clang), as an ordinary non-POD's is reused
   (Reuse's e at 5) */
struct F : C2 {};
struct G : C2 {
    char g;
};
struct NonPod {
    int a;
    char b;
    NonPod() {}
};
struct Reuse : NonPod {
    char e;
};

/* 2^10 empty subobjects through a base (each checked: the base's are
   recorded, and E at 0 is one of them) and through a member (not
   recorded: a later member begins past its end); the layout stays
   linear in the classes, not in their subobjects */
struct N0 {};
struct N1 {
    N0 a, b;
};
struct N2 {
    N1 a, b;
};
struct N3 {
    N2 a, b;
};
struct N4 {
    N3 a, b;
};
struct N5 {
    N4 a, b;
};
struct N6 {
    N5 a, b;
};
struct N7 {
    N6 a, b;
};
struct N8 {
    N7 a, b;
};
struct N9 {
    N8 a, b;
};
struct N10 {
    N9 a, b;
};
struct X : N10, N0 {};
struct Y {
    N10 n;
    N0 e;
};

/* (two addresses equal: the offsets are told apart by sizes and these) */
static bool same(const void *a, const void *b)
{
    return a == b;
}

int main()
{
    int wrong = 0;
    wrong += sizeof(C) != 2;
    wrong += sizeof(C2) != 8;
    wrong += sizeof(M) != 2;
    wrong += sizeof(N) != 8;
    wrong += sizeof(Q) != 12;
    wrong += sizeof(R) != 4;
    wrong += sizeof(S) != 2;
    wrong += sizeof(T) != 2;
    wrong += sizeof(U) != 2;
    wrong += sizeof(P) != 8;
    wrong += sizeof(F) != 8;
    wrong += sizeof(F[3]) != 24;
    wrong += sizeof(G) != 8;
    wrong += sizeof(Reuse) != 8;
    wrong += sizeof(X) != 1025;
    wrong += sizeof(Y) != 1025;
    /* D at 1, past B's E at 0 */
    C c;
    D *in_c = &c;
    B *b_in_c = &c;
    wrong += same(in_c, &c) || !same(b_in_c, &c);
    /* D at 4, right after Bi's int */
    C2 c2;
    D *in_c2 = &c2;
    wrong += !same(in_c2, &c2.i + 1);
    /* the member past the base's E */
    M m;
    wrong += same(&m.e, &m);
    Q q;
    wrong += same(&q.p, &q);
    S s;
    wrong += same(&s.d, &s);
    /* E2 has no E2 at 0 yet: at 0 */
    U u;
    E2 *in_u = &u;
    wrong += !same(in_u, &u);
    G g;
    D *in_g = &g;
    wrong += !same(&g.g, in_g + 1);
    Reuse reuse;
    wrong += !same(&reuse.e, &reuse.b + 1);
    return wrong;
}
