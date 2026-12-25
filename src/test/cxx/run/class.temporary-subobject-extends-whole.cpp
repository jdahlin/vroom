/* cxx-run-flags: -std=c++20 -fno-sema2 */
// [class.temporary]/6: a reference bound to a subobject of a temporary (a
// base class, a member, an element of a member array, through casts) extends
// the whole temporary: to the end of the block, or as long as the static.
extern "C" int printf(const char*,...);
struct V0{int p; V0():p(1){} ~V0(){printf("~%d ",p);p=0;}}; struct V{int v; V():v(7){} ~V(){v=0;}}; struct W:V0,V{ int w=3; int ar[2]={4,5}; const V&ref; W(const V&r):ref(r){} W(const V&r,int q):ref(r){p=q;} };
struct Vb:virtual V{ int k=2; ~Vb(){k=0;} };
V g; const W&id(const W&w){return w;} W make(){return W(g,9);}
int main(){
 { const V&a=static_cast<W&&>(W(g,1)); const W&b=static_cast<W&&>(W(g,2)); const int&c=static_cast<W&&>(W(g,3)).w; const V&d=W(g,4).ref; const int&e=W(g,5).ar[1]; const V&f=make(); const int&h=make().w; const V&i=const_cast<W&&>(W(g,6)); const V&j=(W(g,7)); const V&k=Vb(); const V0&l=static_cast<const V0&>(static_cast<const W&>(W(g,8)));
  printf("[%d %d %d %d %d %d %d %d %d %d %d]\n", a.v,b.w,c,d.v,e,f.v,h,i.v,j.v,k.v,l.p); } printf("\n");
 { const W&a=id(W(g,1)); (void)a; printf("id\n"); }
 { static const V&a=static_cast<W&&>(W(g,11)); static const int&c=static_cast<W&&>(W(g,13)).w; static const V&d=W(g,14).ref; static const int&e=W(g,15).ar[1]; static const V&k=Vb(); static const V0&l=static_cast<const V0&>(static_cast<const W&>(W(g,18)));
  printf("[%d %d %d %d %d %d]\n", a.v,c,d.v,e,k.v,l.p); } }
