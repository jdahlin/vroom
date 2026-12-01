// [over.ics.scs]: no standard conversion makes a pointer of a vector, so the
// constructor taking a pointer is not viable for a vector argument.
typedef long long V __attribute__((__vector_size__(16), __may_alias__));

struct U {
    U(const V v) : value(v) {}
    U(const unsigned char *) : value() {}
    V value;
};

U make(V v) { return v; }

int main()
{
    return make(V{5, 6}).value[1] == 6 ? 0 : 1;
}
