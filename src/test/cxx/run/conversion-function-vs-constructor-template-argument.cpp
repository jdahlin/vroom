/* an argument of a class converting both by its conversion function and by
   the parameter's constructor template takes the function, as clang
   (harfbuzz hb_array_t<T> to hb_array_t<const T>) */
template <class T> struct arr {
    T *p;
    int how;
    arr(T *p_, int how_) : p(p_), how(how_) {}
    template <class U> arr(const arr<U> &o) : p(o.p), how(2) {}
    operator arr<const T>() { return arr<const T>(p, 1); }
};
struct L {
    template <class G> int s(G, arr<const unsigned> c) { return c.how; }
};
int main()
{
    L l;
    unsigned x = 0;
    arr<unsigned> m(&x, 0);
    arr<const unsigned> copied = m;
    /* direct-initialization takes the constructors alone */
    arr<const unsigned> direct(m);
    return l.s(0, m) != 1 || copied.how != 1 || direct.how != 2;
}
