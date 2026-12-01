// [dcl.init]/17.7: a GNU vector initialized from a class by its conversion
// function, in a copy initialization, a return and an aggregate's clause.
typedef long long V __attribute__((__vector_size__(16)));

struct base {
    V value;
    operator const V &() const { return value; }
    operator V &() { return value; }
};
struct wrapper : base {};
struct result {
    unsigned long n;
    V v;
};

V returned(wrapper s) { return s; }
result braced(wrapper s) { return {1, s}; }
result braced_const(const wrapper s) { return {2, s}; }
V cast(wrapper s) { return (V)(s); }
struct zeroed {
    V value;
    zeroed() : value{V()} {}
};

int main()
{
    wrapper w;
    w.value = V{3, 4};
    V a = returned(w);
    result b = braced(w), c = braced_const(w);
    return a[1] == 4 && cast(w)[0] == 3 && zeroed().value[1] == 0 && V()[0] == 0 && b.n == 1 && b.v[0] == 3 && c.v[1] == 4 ? 0 : 1;
}
