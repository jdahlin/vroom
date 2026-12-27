// [class.access.base]/6: the object is converted to the private base only
// when overload resolution chooses a non-static member.
struct A{static int f(int){return 0;} int f(char*){return 1;}};
struct B:private A{int g();}; struct P:B{int h(){return ::A::f(1);} };
int main(){P p;return p.h();}
