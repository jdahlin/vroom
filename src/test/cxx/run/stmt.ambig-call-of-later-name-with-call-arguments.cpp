/* [temp.dep]/1: a call of a name declared only after the template, its arguments being calls themselves, begins an expression-statement (QProperty's qGetBindingStorage(owner())->f();) */
struct S { int m() { return 1; } }; int cnt = 0;
template <class C> struct Q { C o() const { return C(); } int value() const { gst(o()); gst(o()).m(); gst(o(), 1); hst(o())->m(); hst(o())++; gst(o()).x[0] = 1; int n = 0; gst(n, o()); return cnt; } };
struct R { int x[2]; int m() { return cnt++; } }; R r; S s; R &gst(S, int = 0) { cnt++; return r; } R *hp = &r; R *&hst(S) { return hp; } void gst(int, S) { cnt++; }
int main() { Q<S> q; return q.value() - 7; }
