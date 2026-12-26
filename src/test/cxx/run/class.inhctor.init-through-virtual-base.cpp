/* [class.inhctor.init]/1: a constructor inherited through a class with a virtual base class initializes that
   base in the most derived object, and the classes between as a defaulted default constructor would, not by
   their own; /2: one inherited from the same virtual base class through two classes is one constructor */
extern "C" int printf(const char *, ...);
struct Text {
    const char *s;
    Text(const char *s) : s(s) {}
    Text(const Text &o) : s(o.s) { printf("copied "); }
    ~Text() { printf("~%s ", s); }
};
struct A {
    int a;
    A(int i) : a(i) { printf("A(%d) ", i); }
    A(Text t, int &r) : a(++r) { printf("A(%s) ", t.s); }
    template <class T> A(T *p) : a(*p) { printf("A(*%d) ", int(*p)); }
    A() : a(-1) { printf("A() "); }
};
struct B : A {
    using A::A;
    int z = 9;
    B() { printf("B() "); }
};
struct V1 : virtual B {
    using B::B;
    int x = 5;
    V1() { printf("V1() "); }
};
struct V2 : virtual B {
    using B::B;
    int w = 7;
    V2() { printf("V2() "); }
};
struct One : V1 {
    using V1::V1;
    int y = 6;
};
struct Two : V1, V2 {
    using V1::V1;
    using V2::V2;
};
struct Further : Two {
    using Two::Two;
    int v = 8;
};
struct Half : V1, V2 {
    using V1::V1;
};
struct VirtualTwice : virtual V1 {
    using V1::V1;
};
struct Last : VirtualTwice {
    using VirtualTwice::VirtualTwice;
};
int main()
{
    int n = 40;
    long l = 11;
    One one(3);
    printf("%d %d %d %d\n", one.a, one.z, one.x, one.y);
    Two two(4);
    printf("%d %d %d %d\n", two.a, two.z, two.x, two.w);
    Further further("text", n);
    printf("%d %d %d %d %d %d\n", further.a, further.z, further.x, further.w, further.v, n);
    Two templated(&l);
    printf("%d %d %d %d\n", templated.a, templated.z, templated.x, templated.w);
    Half half(2);
    printf("%d %d %d %d\n", half.a, half.z, half.x, half.w);
    /* (GCC's answer; clang 23 calls V1() here, against /1) */
    Last last(12);
    printf("%d %d %d\n", last.a, last.z, last.x);
    V1 v(13);
    printf("%d %d\n", v.a, v.x);
}
