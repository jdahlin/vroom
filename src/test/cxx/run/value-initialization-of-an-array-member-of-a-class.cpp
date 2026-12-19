/* cxx-run-flags: -std=c++20 */
// [class.base.init]/7, [dcl.init]/8: n() value-initializes each element of an array
// member: a user-provided default constructor is called for each, an implicit one
// runs after its object is zeroed (boost utility value_init<T[2]>).
struct N {
    int v;
    N() : v(5) {}
};
struct Z {
    int a;
    int b;
};
struct P {
    int a;
    int b = 7;
};
template <class T> struct W {
    T data_;
    W() : data_() {}
};
struct H {
    N n[2];
    Z z[2];
    P p[2];
    H() : n(), z(), p() {}
};
int main()
{
    W<N[2]> w;
    H h;
    W<P[3]> wp;
    if (w.data_[0].v == 5 && w.data_[1].v == 5 && h.n[0].v == 5 && h.n[1].v == 5 && h.z[0].a == 0 &&
        h.z[1].b == 0 && h.p[0].a == 0 && h.p[1].b == 7 && wp.data_[2].a == 0 && wp.data_[2].b == 7)
        return 0;
    return 1;
}
