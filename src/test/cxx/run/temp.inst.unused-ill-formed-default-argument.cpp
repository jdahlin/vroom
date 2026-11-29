/* [temp.inst]/12: a default argument that is ill-formed for the class's
   arguments (no default constructor) does not stop a call that another
   constructor wins */
struct no_default {
    no_default() = delete;
    explicit no_default(int v) : value(v) {}
    int value;
};
struct range {
    template <class T> range(const T &);
};
template <class A> struct vector {
    int seen = 0;
    explicit vector(const A &a) : seen(a.value) {}
    explicit vector(range, const A &a = A()) : seen(a.value + 100) {}
};
struct zone_vector : vector<no_default> {
    zone_vector(int z) : vector<no_default>(no_default(z)) {}
};

int main()
{
    zone_vector v(3);
    return v.seen != 3;
}
