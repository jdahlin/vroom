// [over.ics.scs]: no standard conversion makes a pointer of a vector or a
// vector of a pointer, so the other constructor is not viable.
typedef long long V __attribute__((__vector_size__(16), __may_alias__));

struct U {
    U(const V v) : value(v) {}
    U(const unsigned char *) : value() {}
    V value;
};

struct W {
    W(const V v) : value(v) {}
    template <class P> W(const P *p) : value{*p, 7} {}
    V value;
};

U make(V v) { return v; }
W load(const long long *p) { return W(p + 0); }

int main()
{
    long long n = 9;
    return make(V{5, 6}).value[1] == 6 && load(&n).value[0] == 9 ? 0 : 1;
}
