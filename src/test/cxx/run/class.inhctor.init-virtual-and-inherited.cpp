/* [class.inhctor.init]/1, /2: a virtual base class that is a direct one too, its constructor inherited from
   it and through another base class: one constructor of the one subobject, in whichever order they are */
extern "C" int printf(const char*,...);
struct V{ int v; V(int x):v(x){printf("V(%d) ",x);} V():v(-1){printf("V() ");} };
struct W { W(){printf("W ");} };
struct A: virtual V {using V::V; W w; A():V(-2){printf("A() ");} };
struct D: A, virtual V {using A::A; using V::V;};
struct E: A, virtual V {using V::V; using A::A;};
struct F: virtual V, A {using V::V; using A::A;};
struct G: D {using D::D;};
struct H: D, E {using D::D; using E::E;};
struct I: A, virtual V {using V::V;};
int main(){ D d(1); printf("%d\n",d.v); E e(2); printf("%d\n",e.v); F f(3); printf("%d\n",f.v); G g(4); printf("%d\n",g.v); H h(5); printf("%d\n",h.v); I i(6);printf("%d\n",i.v);}
